/* bbmp axs replayer (row I710a): a RENDER-kind adapter over bbmp's csrc/axs engine (third_party/bbmp_axs, GPL-3.0-or-later, a
 * clean-room replayer). The whole song is rendered at RP_START by bbaxs_render (the helper's own measure + engine + resampler path)
 * into one buffer that rp_render copies out. The engine's load() validates the file, so a non-AXS file fails at open. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int bbaxs_render(const uint8_t* data, size_t size, uint32_t rate, int16_t** pcm, uint64_t* frames, long* duration_ms, char* err,
                 size_t errn);

int bbaxs_check(const uint8_t* data, size_t size);

typedef struct bbaxs_state {
    const sel_host* host;
    uint8_t* data;
    size_t size;
    long duration_ms;
    int16_t* pcm;
    uint64_t frames;
    uint64_t pos;
    uint32_t rate;
    sel_tag meta[3];
} bbaxs_state;

static void rp_close(void* state) {
    bbaxs_state* s = (bbaxs_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        free(s->pcm);
        free(s->data);
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbaxs_state* s;
    if (src->stream != NULL || src->data == NULL || src->size < 12u || bbmp_axs_probe(src->data, src->size, "x.axs") == SEL_PROBE_NO ||
        !bbaxs_check(src->data, src->size)) {
        return NULL;
    }
    s = (bbaxs_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->data = (uint8_t*)malloc(src->size);
    if (s->data == NULL) {
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->data, src->data, src->size);
    s->size = src->size;
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbaxs_state* s = (bbaxs_state*)state;
    char err[256];
    (void)voices;
    if (rate < 8000u || rate > 192000u || subsong != 0u) {
        return 0;
    }
    free(s->pcm);
    s->pcm = NULL;
    s->frames = s->pos = 0;
    s->rate = rate;
    if (!bbaxs_render(s->data, s->size, rate, &s->pcm, &s->frames, &s->duration_ms, err, sizeof err) || s->frames == 0u) {
        free(s->pcm);
        s->pcm = NULL;
        s->frames = 0;
        return 0;
    }
    return 1;
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbaxs_state* s = (bbaxs_state*)state;
    uint64_t left = s->pcm != NULL ? s->frames - s->pos : 0u;
    uint32_t n = left < frames ? (uint32_t)left : frames;
    if (n > 0u) {
        memcpy(out, s->pcm + s->pos * 2u, (size_t)n * 4u);
        s->pos += n;
    }
    return n;
}

static int rp_seek(void* state, uint32_t ms) {
    bbaxs_state* s = (bbaxs_state*)state;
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
    bbaxs_state* s = (bbaxs_state*)state;
    uint32_t n = 0;
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t) "AXS";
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
    k = bbmp_axs_static_hooks(g_hooks); /* shared with the Amiga manifest (probe.c) */
    bbmp_axs_set_tag(&g_hooks[k++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    bbmp_axs_set_tag(&g_hooks[k++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    bbmp_axs_set_tag(&g_hooks[k++], SEL_RP_START, SEL_TAG_FN(rp_start));
    bbmp_axs_set_tag(&g_hooks[k++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    bbmp_axs_set_tag(&g_hooks[k++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    bbmp_axs_set_tag(&g_hooks[k++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    bbmp_axs_set_tag(&g_hooks[k], SEL_TAG_END, 0);

    bbmp_axs_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_axs_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_axs");
    bbmp_axs_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_axs_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_axs_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
