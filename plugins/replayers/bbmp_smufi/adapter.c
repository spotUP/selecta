/* bbmp smufi replayer (row I710t): a RENDER-kind adapter over bbmp's csrc/retro/smufi_engine.cpp (third_party/bbmp_smufi, GPL-3.0-or-later),
 * Picatune 1 songs (.smufi, BeRo's small synthesizer tracker of 2006): an XML text of operators and patterns, synthesized by the engine to
 * 44.1 kHz and resampled to the output rate. The probe looks for "<track" and "rowhighliohtingminor=" in the first 4096 bytes (the engine's
 * own check); the engine's other checks decide at open. The file has no companion. The song is rendered whole at RP_START. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <stdlib.h>
#include <string.h>

struct smufi;
struct smufi* smufi_open(const uint8_t* data, uint32_t size, uint32_t rate);
uint32_t smufi_duration_ms(const struct smufi* o);
const char* smufi_title(const struct smufi* o);
const char* smufi_type(const struct smufi* o);
int smufi_render(struct smufi* o, int16_t** pcm, uint64_t* frames);
void smufi_close(struct smufi* o);

#define BBSMUFI_SMALLEST 64u

typedef struct bbsmufi_state {
    const sel_host* host;
    const uint8_t* data;
    size_t size;
    struct smufi* song;
    int16_t* pcm;
    uint64_t frames;
    uint64_t pos;
    uint32_t rate;
    sel_tag meta[4];
} bbsmufi_state;

static void rp_close(void* state) {
    bbsmufi_state* s = (bbsmufi_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        free(s->pcm);
        if (s->song != NULL) {
            smufi_close(s->song);
        }
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbsmufi_state* s;
    if (src->stream != NULL || src->data == NULL || src->size < BBSMUFI_SMALLEST) {
        return NULL;
    }
    s = (bbsmufi_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->data = src->data;
    s->size = src->size;
    s->rate = 44100u;
    s->song = smufi_open(src->data, (uint32_t)src->size, s->rate);
    if (s->song == NULL) {
        host->mem_free(host, s);
        return NULL;
    }
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbsmufi_state* s = (bbsmufi_state*)state;
    (void)voices;
    if (rate < 8000u || rate > 192000u || subsong != 0u) {
        return 0;
    }
    free(s->pcm);
    s->pcm = NULL;
    s->pos = 0;
    s->rate = rate;
    if (s->song != NULL) {
        smufi_close(s->song);
    }
    s->song = smufi_open(s->data, (uint32_t)s->size, rate);
    if (s->song == NULL) {
        return 0;
    }
    return smufi_render(s->song, &s->pcm, &s->frames);
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbsmufi_state* s = (bbsmufi_state*)state;
    uint64_t left = s->pcm != NULL ? s->frames - s->pos : 0u;
    uint32_t n = left < frames ? (uint32_t)left : frames;
    if (n > 0u) {
        memcpy(out, s->pcm + s->pos * 2u, (size_t)n * 4u);
        s->pos += n;
    }
    return n;
}

static int rp_seek(void* state, uint32_t ms) {
    bbsmufi_state* s = (bbsmufi_state*)state;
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
    bbsmufi_state* s = (bbsmufi_state*)state;
    uint32_t n = 0;
    const char* title = smufi_title(s->song);
    if (title[0] != '\0') {
        s->meta[n].tag = SEL_META_TITLE;
        s->meta[n++].value = (uintptr_t)title;
    }
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t)smufi_type(s->song);
    s->meta[n].tag = SEL_META_DURATION_MS;
    s->meta[n++].value = (uintptr_t)smufi_duration_ms(s->song);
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
    k = bbmp_smufi_static_hooks(g_hooks); /* shared with the Amiga manifest (probe.c) */
    bbmp_smufi_set_tag(&g_hooks[k++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    bbmp_smufi_set_tag(&g_hooks[k++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    bbmp_smufi_set_tag(&g_hooks[k++], SEL_RP_START, SEL_TAG_FN(rp_start));
    bbmp_smufi_set_tag(&g_hooks[k++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    bbmp_smufi_set_tag(&g_hooks[k++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    bbmp_smufi_set_tag(&g_hooks[k++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    bbmp_smufi_set_tag(&g_hooks[k], SEL_TAG_END, 0);

    bbmp_smufi_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_smufi_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_smufi");
    bbmp_smufi_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_smufi_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_smufi_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
