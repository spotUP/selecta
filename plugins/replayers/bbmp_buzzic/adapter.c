/* bbmp buzzic replayer (row I710e): a RENDER-kind adapter over bbmp's csrc/synth Buzzic engine (third_party/bbmp_buzzic,
 * GPL-3.0-or-later, a clean-room replayer): Buzzic 1 (.buz) and Buzzic 2 (.buz2). Neither format has samples, so there is no
 * companion file. The engine renders stereo floats at 44100 Hz and keeps its state in one global, so a song is opened for its
 * info, closed, and opened again at RP_START where the whole song is rendered and (when the host rate differs) resampled
 * linearly. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct synth_info {
    int rate;
    int tracks;
    long duration_ms;
    char title[256];
    char author[256];
    char type[64];
    char comment[4096];
    char error[256];
    char names[256][68];
    int n_names;
} synth_info;

int synthw_buz_open(const char* path, const uint8_t* data, size_t size, int track, synth_info* info);
int synthw_buz_render(float* out, int frames);
void synthw_buz_close(void);

enum { kChunk = 4096, kBuzRate = 44100, kBuzMaxFrames = 3600 * kBuzRate };

typedef struct bbbuz_state {
    const sel_host* host;
    uint8_t* data;
    char path[1024];
    size_t size;
    int tracks;
    long duration_ms;
    char title[256];
    char author[256];
    char type[64];
    int16_t* pcm;
    uint64_t frames;
    uint64_t pos;
    uint32_t rate;
    sel_tag meta[5];
} bbbuz_state;

static void rp_close(void* state) {
    bbbuz_state* s = (bbbuz_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        free(s->pcm);
        free(s->data);
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbbuz_state* s;
    synth_info* si;
    int ok;
    if (src->stream != NULL || src->data == NULL || src->path == NULL || strlen(src->path) >= sizeof((bbbuz_state*)0)->path ||
        src->size < 156u) {
        return NULL;
    }
    s = (bbbuz_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    si = (synth_info*)calloc(1, sizeof *si);
    if (s == NULL || si == NULL) {
        free(si);
        if (s != NULL) {
            host->mem_free(host, s);
        }
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->data = (uint8_t*)malloc(src->size);
    if (s->data == NULL) {
        free(si);
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->data, src->data, src->size);
    s->size = src->size;
    strcpy(s->path, src->path);
    ok = synthw_buz_open(s->path, s->data, s->size, 0, si);
    if (!ok) {
        free(si);
        free(s->data);
        host->mem_free(host, s);
        return NULL;
    }
    synthw_buz_close();
    s->tracks = si->tracks > 0 ? si->tracks : 1;
    s->duration_ms = si->duration_ms;
    memcpy(s->title, si->title, sizeof s->title);
    memcpy(s->author, si->author, sizeof s->author);
    memcpy(s->type, si->type, sizeof s->type);
    free(si);
    info->voice_count = 0;
    info->subsong_count = (uint32_t)s->tracks;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbbuz_state* s = (bbbuz_state*)state;
    synth_info* si;
    float* buf;
    int16_t* native = NULL;
    uint64_t n = 0, cap = 0;
    int ok;
    (void)voices;
    if (rate < 8000u || rate > 192000u || subsong >= (uint32_t)s->tracks) {
        return 0;
    }
    free(s->pcm);
    s->pcm = NULL;
    s->frames = s->pos = 0;
    s->rate = rate;
    si = (synth_info*)calloc(1, sizeof *si);
    buf = (float*)malloc(sizeof(float) * 2u * kChunk);
    if (si == NULL || buf == NULL) {
        free(si);
        free(buf);
        return 0;
    }
    ok = synthw_buz_open(s->path, s->data, s->size, (int)subsong, si);
    free(si);
    if (!ok) {
        free(buf);
        return 0;
    }
    for (;;) {
        int got = synthw_buz_render(buf, kChunk), i;
        if (got > 0) {
            if (n + (uint64_t)got > cap) {
                int16_t* grown;
                cap = cap == 0u ? 1u << 20 : cap * 2u;
                grown = (int16_t*)realloc(native, (size_t)cap * 4u);
                if (grown == NULL) {
                    ok = 0;
                    break;
                }
                native = grown;
            }
            for (i = 0; i < got * 2; i++) {
                float v = buf[i] * 32767.0f;
                native[n * 2u + (uint64_t)i] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
            }
            n += (uint64_t)got;
        }
        if (got < kChunk || n >= (uint64_t)kBuzMaxFrames) {
            break;
        }
    }
    synthw_buz_close();
    free(buf);
    if (!ok || n == 0u) {
        free(native);
        return 0;
    }
    if (rate == (uint32_t)kBuzRate) {
        s->pcm = native;
        s->frames = n;
    } else {
        uint64_t out = n * rate / kBuzRate, k;
        int16_t* r = (int16_t*)malloc((size_t)out * 4u + 4u);
        if (r == NULL) {
            free(native);
            return 0;
        }
        for (k = 0; k < out; k++) {
            double p = (double)k * kBuzRate / rate;
            uint64_t i0 = (uint64_t)p, i1 = i0 + 1u < n ? i0 + 1u : i0;
            double f = p - (double)i0;
            int c;
            for (c = 0; c < 2; c++) {
                r[k * 2u + (uint64_t)c] =
                    (int16_t)((double)native[i0 * 2u + (uint64_t)c] * (1.0 - f) + (double)native[i1 * 2u + (uint64_t)c] * f);
            }
        }
        free(native);
        s->pcm = r;
        s->frames = out;
    }
    return 1;
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbbuz_state* s = (bbbuz_state*)state;
    uint64_t left = s->pcm != NULL ? s->frames - s->pos : 0u;
    uint32_t n = left < frames ? (uint32_t)left : frames;
    if (n > 0u) {
        memcpy(out, s->pcm + s->pos * 2u, (size_t)n * 4u);
        s->pos += n;
    }
    return n;
}

static int rp_seek(void* state, uint32_t ms) {
    bbbuz_state* s = (bbbuz_state*)state;
    if (s->pcm == NULL) {
        return 0;
    }
    s->pos = (uint64_t)ms * s->rate / 1000u;
    if (s->pos > s->frames) {
        s->pos = s->frames;
    }
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    bbbuz_state* s = (bbbuz_state*)state;
    uint32_t n = 0;
    if (s->title[0] != '\0') {
        s->meta[n].tag = SEL_META_TITLE;
        s->meta[n++].value = (uintptr_t)s->title;
    }
    if (s->author[0] != '\0') {
        s->meta[n].tag = SEL_META_AUTHOR;
        s->meta[n++].value = (uintptr_t)s->author;
    }
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t)(s->type[0] != '\0' ? s->type : "Buzzic");
    s->meta[n].tag = SEL_META_DURATION_MS;
    s->meta[n++].value = (uintptr_t)s->duration_ms;
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[15]; /* 8 static + 6 runtime hooks + END */
static sel_tag g_desc[5];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t k;
    if (host_api < 1u) {
        return NULL;
    }
    k = bbmp_buzzic_static_hooks(g_hooks); /* shared with the Amiga manifest (probe.c) */
    bbmp_buzzic_set_tag(&g_hooks[k++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    bbmp_buzzic_set_tag(&g_hooks[k++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    bbmp_buzzic_set_tag(&g_hooks[k++], SEL_RP_START, SEL_TAG_FN(rp_start));
    bbmp_buzzic_set_tag(&g_hooks[k++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    bbmp_buzzic_set_tag(&g_hooks[k++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    bbmp_buzzic_set_tag(&g_hooks[k++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    bbmp_buzzic_set_tag(&g_hooks[k], SEL_TAG_END, 0);

    bbmp_buzzic_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_buzzic_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_buzzic");
    bbmp_buzzic_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_buzzic_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_buzzic_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
