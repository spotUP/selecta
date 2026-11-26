/* SunVox 2.x replayer for the Amiga (row I1503A-TP-sunvox): a RENDER-kind adapter over the SunVox engine built from
 * source (third_party/sunvox2, Alexander Zolotov, MIT licence with the "Powered by SunVox" credit duty, see CREDITS.txt).
 * On the Amiga it is the LoadSeg module Players/sel_sunvox2 and takes only songs newer than the 2009 engine plugin
 * "sunvox" reads (probe.c). The engine is linked straight into this module (no dlopen) and runs in its offline mode
 * (no audio device): we pull samples with sv_audio_callback. It keeps global state: one song at a time. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SV_INIT_FLAG_NO_DEBUG_OUTPUT (1 << 0)
#define SV_INIT_FLAG_OFFLINE (1 << 1)
#define SV_INIT_FLAG_AUDIO_INT16 (1 << 2)
#define SV_INIT_FLAG_ONE_THREAD (1 << 4)
#define SVL_MAX_SECONDS 1200u

/* Engine entry points (third_party/sunvox2/sunvox_lib/main/sunvox_lib.cpp, extern "C"). */
extern int sv_init(const char*, int, int, uint32_t);
extern int sv_deinit(void);
extern int sv_open_slot(int);
extern int sv_close_slot(int);
extern int sv_load_from_memory(int, void*, uint32_t);
extern int sv_play_from_beginning(int);
extern int sv_set_autostop(int, int);
extern int sv_end_of_song(int);
extern int sv_audio_callback(void*, int, int, uint32_t);
extern uint32_t sv_get_song_length_frames(int);
extern uint32_t sv_get_ticks(void);
extern int sv_rewind(int, int);
extern const char* sv_get_song_name(int);

static int g_busy;

typedef struct svl_state {
    const sel_host* host;
    uint8_t* data;
    size_t size;
    uint32_t rate;
    uint64_t frames;
    uint64_t total;
    int live; /* the library holds this song */
    int ended;
    char title[40];
    sel_tag meta[3];
} svl_state;

static void release_engine(svl_state* s) {
    if (s->live) {
        sv_close_slot(0);
        sv_deinit();
        s->live = 0;
        g_busy = 0;
    }
}

static void rp_close(void* state) {
    svl_state* s = (svl_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        release_engine(s);
        host->mem_free(host, s->data);
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    svl_state* s;
    if (src->stream != NULL || src->data == NULL || src->size > 0x7FFFFFFFu || src->size < 16u ||
        memcmp(src->data, "SVOX", 4) != 0) {
        return NULL;
    }
    s = (svl_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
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
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int restart(svl_state* s) {
    const char* t;
    size_t i, n = 0;
    release_engine(s);
    s->frames = 0;
    s->ended = 0;
    s->title[0] = '\0';
    if (g_busy) {
        return 0;
    }
    if (sv_init(NULL, (int)s->rate, 2, SV_INIT_FLAG_NO_DEBUG_OUTPUT | SV_INIT_FLAG_OFFLINE | SV_INIT_FLAG_AUDIO_INT16 |
                                              SV_INIT_FLAG_ONE_THREAD) < 0) {
        return 0;
    }
    g_busy = 1;
    s->live = 1;
    if (sv_open_slot(0) < 0 || sv_load_from_memory(0, s->data, (uint32_t)s->size) < 0) {
        release_engine(s);
        return 0;
    }
    sv_set_autostop(0, 1);
    sv_play_from_beginning(0);
    s->total = sv_get_song_length_frames(0);
    t = sv_get_song_name(0);
    for (i = 0; t != NULL && t[i] != '\0' && n < sizeof s->title - 1u; i++) {
        if ((unsigned char)t[i] >= 0x20u && (unsigned char)t[i] <= 0x7Eu) {
            s->title[n++] = t[i];
        }
    }
    s->title[n] = '\0';
    return 1;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    svl_state* s = (svl_state*)state;
    (void)voices;
    if (rate == 0u || subsong != 0u) {
        return 0;
    }
    s->rate = rate;
    return restart(s);
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    svl_state* s = (svl_state*)state;
    uint64_t left;
    uint32_t n;
    if (!s->live || s->ended) {
        return 0;
    }
    left = s->total > s->frames ? s->total - s->frames : 0u;
    n = left < frames ? (uint32_t)left : frames;
    if (n > 0u) {
        sv_audio_callback(out, (int)n, 0, sv_get_ticks());
    }
    s->frames += n;
    if (n < frames || s->frames >= (uint64_t)s->rate * SVL_MAX_SECONDS || sv_end_of_song(0)) {
        s->ended = 1;
    }
    return n;
}

static int rp_seek(void* state, uint32_t ms) {
    svl_state* s = (svl_state*)state;
    int16_t scratch[2048 * 2];
    uint64_t left = (uint64_t)ms * s->rate / 1000u;
    if (!s->live || !restart(s)) {
        return 0;
    }
    /* Restart and mix forward, discarding the output: exact for every song, and a seek is rare. */
    while (left > 0u && !s->ended) {
        uint32_t want = left > 2048u ? 2048u : (uint32_t)left;
        uint32_t got = rp_render(s, scratch, want);
        if (got == 0u) {
            break;
        }
        left -= got;
    }
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    svl_state* s = (svl_state*)state;
    size_t k = 0;
    s->meta[k].tag = SEL_META_FORMAT;
    s->meta[k++].value = (uintptr_t) "SunVox";
    if (s->title[0] != '\0') {
        s->meta[k].tag = SEL_META_TITLE;
        s->meta[k++].value = (uintptr_t)s->title;
    }
    s->meta[k].tag = SEL_TAG_END;
    s->meta[k].value = 0;
    return s->meta;
}

static sel_tag g_hooks[15];
static sel_tag g_desc[5];

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    {
        size_t n = sv2_static_hooks(g_hooks); /* probe.c: shared with the Amiga manifest (I427e4) */
        set(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
        set(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
        set(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(rp_start));
        set(&g_hooks[n++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
        set(&g_hooks[n++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
        set(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
        set(&g_hooks[n], SEL_TAG_END, 0);
    }

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "sunvox2");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
