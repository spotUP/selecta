/* Furnace replayer (design doc "Format coverage rule", row I430): a RENDER-kind adapter over the headless Furnace
 * engine (the engine bbmp uses for its furnace backend). Furnace modules (.fur), DefleMask (.dmf), FamiTracker (.ftm)
 * and TFM Music Maker (.tfm). The TFM-family .tfd/.tfc/.tfe files stay with zxtune, which already claims them.
 * Furnace/DefleMask files are zlib-compressed on disk, so the magic cannot be read from the raw bytes: the plugin
 * claims by extension (UNSURE), says YES only for an uncompressed image with a known magic, and the open decides. */
#include "probe.h"
#include "shim.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FU_TEXT 128u
#define FU_SKIP_FRAMES 4096u

typedef struct furnace_state {
    const sel_host* host;
    furnace_shim* shim;
    uint32_t rate, subsong;
    uint64_t played;
    char title[FU_TEXT], author[FU_TEXT], format[FU_TEXT];
    sel_tag meta[8];
} furnace_state;

static void copy_text(char* dst, const char* src) {
    strncpy(dst, src != NULL ? src : "", FU_TEXT - 1u);
    dst[FU_TEXT - 1u] = '\0';
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    furnace_state* s;
    if (src->stream != NULL || src->data == NULL || src->path == NULL) {
        return NULL;
    }
    s = (furnace_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->shim = furnace_shim_open(src->data, src->size, src->path);
    if (s->shim == NULL) {
        host->mem_free(host, s);
        return NULL;
    }
    copy_text(s->title, furnace_shim_info(s->shim, 0));
    copy_text(s->author, furnace_shim_info(s->shim, 1));
    copy_text(s->format, furnace_shim_info(s->shim, 2));
    info->voice_count = 0;
    info->subsong_count = furnace_shim_subsongs(s->shim);
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static void rp_close(void* state) {
    furnace_state* s = (furnace_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        furnace_shim_close(s->shim);
        host->mem_free(host, s);
    }
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    furnace_state* s = (furnace_state*)state;
    (void)voices;
    if (rate == 0u || !furnace_shim_start(s->shim, rate, subsong)) {
        return 0;
    }
    s->rate = rate;
    s->subsong = subsong;
    s->played = 0;
    return 1;
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    furnace_state* s = (furnace_state*)state;
    uint32_t n = furnace_shim_render(s->shim, out, frames);
    s->played += n;
    return n;
}

/* The chip emulators cannot be jumped, so a seek restarts when it goes back and renders away the gap. */
static int rp_seek(void* state, uint32_t ms) {
    furnace_state* s = (furnace_state*)state;
    int16_t scratch[2u * FU_SKIP_FRAMES];
    uint64_t target = (uint64_t)ms * s->rate / 1000u;
    if (target < s->played && !rp_start(s, s->subsong, s->rate, NULL)) {
        return 0;
    }
    while (s->played < target) {
        uint64_t left = target - s->played;
        uint32_t want = left < FU_SKIP_FRAMES ? (uint32_t)left : FU_SKIP_FRAMES;
        if (rp_render(s, scratch, want) == 0u) {
            break;
        }
    }
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    furnace_state* s = (furnace_state*)state;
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
    s->meta[n++].value = (uintptr_t)(s->format[0] != '\0' ? s->format : "Furnace");
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[16];
static sel_tag g_desc[5];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = furnace_static_hooks(g_hooks); /* probe.c: shared with the Amiga manifest (I427e) */
    furnace_set_tag(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    furnace_set_tag(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    furnace_set_tag(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(rp_start));
    furnace_set_tag(&g_hooks[n++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    furnace_set_tag(&g_hooks[n++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    furnace_set_tag(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    furnace_set_tag(&g_hooks[n], SEL_TAG_END, 0);

    furnace_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    furnace_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "furnace");
    furnace_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    furnace_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    furnace_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
