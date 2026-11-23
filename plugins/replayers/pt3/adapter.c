/* Pro Tracker 3 replayer (I421a1): a RENDER-kind replayer for .pt3 modules. pt3_player.c sequences the module on
 * Ayumi. The duration and the seek run the sequencer without sound. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"
#include "pt3_player.h"

#include <string.h>

typedef struct pt3_state {
    const sel_host* host;
    uint8_t* data; /* own copy: the source buffer may not outlive open */
    size_t size;
    uint32_t rate, duration_ms;
    char title[33], author[33];
    pt3_player player;
    sel_tag meta[8];
} pt3_state;

static void copy_field(char* dst, const uint8_t* src) {
    size_t n = 32u;
    memcpy(dst, src, n);
    while (n > 0u && (dst[n - 1u] == ' ' || dst[n - 1u] == '\0')) {
        n--;
    }
    dst[n] = '\0';
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    pt3_state* s;
    if (src->stream != NULL || src->data == NULL || !pt3_check(src->data, src->size)) {
        return NULL;
    }
    s = (pt3_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->data = (uint8_t*)host->mem_alloc(host, src->size, SEL_MEM_FAST);
    if (s->data == NULL) {
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->data, src->data, src->size);
    s->size = src->size;
    if (pt3_player_start(&s->player, s->data, s->size, 44100) != 0) {
        host->mem_free(host, s->data);
        host->mem_free(host, s);
        return NULL;
    }
    copy_field(s->title, s->data + 30);
    copy_field(s->author, s->data + 66);
    s->duration_ms = (uint32_t)((uint64_t)pt3_player_count_ticks(&s->player) * 20u);
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static void rp_close(void* state) {
    pt3_state* s = (pt3_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        host->mem_free(host, s->data);
        host->mem_free(host, s);
    }
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    pt3_state* s = (pt3_state*)state;
    (void)voices;
    if (subsong != 0u || rate == 0u || pt3_player_start(&s->player, s->data, s->size, (int)rate) != 0) {
        return 0;
    }
    s->rate = rate;
    return 1;
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    return pt3_player_render(&((pt3_state*)state)->player, out, frames);
}

static int rp_seek(void* state, uint32_t ms) {
    pt3_state* s = (pt3_state*)state;
    if (s->rate == 0u || pt3_player_start(&s->player, s->data, s->size, (int)s->rate) != 0) {
        return 0;
    }
    pt3_player_skip(&s->player, ms / 20u);
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    pt3_state* s = (pt3_state*)state;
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
    s->meta[n++].value = (uintptr_t) "Pro Tracker 3";
    s->meta[n].tag = SEL_META_CHANNELS;
    s->meta[n++].value = (uintptr_t)3u;
    s->meta[n].tag = SEL_META_DURATION_MS;
    s->meta[n++].value = (uintptr_t)s->duration_ms;
    s->meta[n].tag = SEL_META_SIZE;
    s->meta[n++].value = (uintptr_t)s->size;
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[14];
static sel_tag g_desc[5];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = pt3_static_hooks(g_hooks); /* NAME..NEEDS_FLOAT, shared with the Amiga manifest (probe.c) */
    pt3_set_tag(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    pt3_set_tag(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    pt3_set_tag(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(rp_start));
    pt3_set_tag(&g_hooks[n++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    pt3_set_tag(&g_hooks[n++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    pt3_set_tag(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    pt3_set_tag(&g_hooks[n], SEL_TAG_END, 0);
    pt3_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    pt3_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "pt3");
    pt3_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    pt3_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    pt3_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
