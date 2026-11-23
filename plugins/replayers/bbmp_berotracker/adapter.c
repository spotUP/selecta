/* bbmp berotracker replayer (row I710b): a RENDER-kind adapter over bbmp's csrc/berotracker (third_party/bbmp_berotracker,
 * GPL-3.0-or-later, a clean-room replayer). The engine renders at 44100 Hz (it resamples to the host rate itself), frame by
 * frame, with all state in one brt_song per open song: open() validates and measures, RP_RENDER renders on demand. The engine's loader
 * validates the file (BRTF signature, sizes), so a file that is not a BeRoTracker song fails there. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "brt_engine.h"

enum { kChunk = 4096 };

typedef struct bbbrt_state {
    const sel_host* host;
    brt_song* song;
    char title[256];
    long duration_ms;
    uint64_t pos;
    uint32_t rate;
    int started;
    /* I710bd: a seek fast-forwards on a worker so RP_SEEK returns at once; while it runs, RP_RENDER gives silence and the worker owns song/pos. */
    pthread_t worker;
    int worker_live;
    atomic_int seeking;
    atomic_int cancel;
    uint64_t target;
    sel_tag meta[5];
} bbbrt_state;

static int ext_is_brt(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 5u && name[nl - 4u] == '.' && (name[nl - 3u] | 0x20) == 'b' && (name[nl - 2u] | 0x20) == 'r' &&
           (name[nl - 1u] | 0x20) == 't';
}

static int rp_probe(const uint8_t* data, size_t size, const char* name) {
    if (size < 16u || memcmp(data, "BRTF", 4) != 0) {
        return SEL_PROBE_NO;
    }
    /* The signature is enough; the extension only raises confidence. The engine's loader validates the rest. */
    return ext_is_brt(name) ? SEL_PROBE_YES : SEL_PROBE_UNSURE;
}

/* Stops and joins a running seek worker (cancel is checked once per 4096-frame chunk, so the join takes a few ms). */
static void seek_stop(bbbrt_state* s) {
    if (s->worker_live) {
        atomic_store(&s->cancel, 1);
        pthread_join(s->worker, NULL);
        s->worker_live = 0;
        atomic_store(&s->seeking, 0);
    }
}

static void rp_close(void* state) {
    bbbrt_state* s = (bbbrt_state*)state;
    if (s != NULL) {
        seek_stop(s);
        const sel_host* host = s->host;
        brt_close(s->song);
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbbrt_state* s;
    brt_info* bi;
    if (src->stream != NULL || src->data == NULL || src->size < 16u) {
        return NULL;
    }
    s = (bbbrt_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    bi = (brt_info*)calloc(1, sizeof *bi);
    if (s == NULL || bi == NULL) {
        free(bi);
        if (s != NULL) {
            host->mem_free(host, s);
        }
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    /* The engine loads and validates the song (BRTF signature, sizes) and measures its length; it keeps its own parsed copy. */
    s->song = brt_open(src->data, src->size, bi);
    if (s->song == NULL) {
        free(bi);
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->title, bi->title, sizeof s->title);
    s->duration_ms = bi->duration_ms;
    free(bi);
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbbrt_state* s = (bbbrt_state*)state;
    (void)voices;
    if (rate < 8000u || rate > 192000u || subsong != 0u) {
        return 0;
    }
    seek_stop(s);
    s->started = 0;
    s->pos = 0;
    s->rate = rate;
    if (!brt_start(s->song, rate)) {
        return 0;
    }
    s->started = 1;
    return 1;
}

/* The engine renders frame by frame, so each call renders exactly what the host asks for: memory stays the engine's own state
 * (the old whole-song buffer cost 176 KB per second of song, 317 MB for a 30 minute song). */
static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbbrt_state* s = (bbbrt_state*)state;
    uint32_t n;
    if (!s->started) {
        return 0;
    }
    if (atomic_load(&s->seeking)) {
        memset(out, 0, (size_t)frames * 4u);
        return frames;
    }
    n = brt_render(s->song, out, frames);
    s->pos += n;
    return n;
}

static void* seek_run(void* arg) {
    bbbrt_state* s = (bbbrt_state*)arg;
    int16_t* buf = (int16_t*)malloc((size_t)kChunk * 4u);
    while (buf != NULL && s->pos < s->target && !atomic_load(&s->cancel)) {
        uint64_t want = s->target - s->pos;
        uint32_t got = brt_render(s->song, buf, want < kChunk ? (uint32_t)want : (uint32_t)kChunk);
        s->pos += got;
        if (got == 0u) {
            break;
        }
    }
    free(buf);
    atomic_store(&s->seeking, 0);
    return NULL;
}

/* The mixer state is not invertible, so a seek restarts from the top when it goes backwards and renders (and discards) up to the
 * target when it goes forwards. That takes seconds on a long song, so it runs on a worker (I710bd): this call only restarts
 * and returns, and RP_RENDER plays silence until the worker is done. */
static int rp_seek(void* state, uint32_t ms) {
    bbbrt_state* s = (bbbrt_state*)state;
    if (!s->started) {
        return 0;
    }
    seek_stop(s);
    s->target = (uint64_t)ms * s->rate / 1000u;
    if (s->target < s->pos) {
        if (!brt_start(s->song, s->rate)) {
            s->started = 0;
            return 0;
        }
        s->pos = 0;
    }
    atomic_store(&s->cancel, 0);
    atomic_store(&s->seeking, 1);
    if (pthread_create(&s->worker, NULL, seek_run, s) != 0) {
        seek_run(s); /* no thread: fast-forward in place */
        return 1;
    }
    s->worker_live = 1;
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    bbbrt_state* s = (bbbrt_state*)state;
    uint32_t n = 0;
    if (s->title[0] != '\0') {
        s->meta[n].tag = SEL_META_TITLE;
        s->meta[n++].value = (uintptr_t)s->title;
    }
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t) "BeRoTracker";
    s->meta[n].tag = SEL_META_DURATION_MS;
    s->meta[n++].value = (uintptr_t)s->duration_ms;
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[13];
static sel_tag g_desc[5];

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[0], SEL_RP_NAME, (uintptr_t) "bbmp_berotracker");
    set(&g_hooks[1], SEL_RP_VERSION, 0x00010000);
    set(&g_hooks[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    set(&g_hooks[3], SEL_RP_EXTENSIONS, (uintptr_t) "brt");
    set(&g_hooks[4], SEL_RP_PROBE, SEL_TAG_FN(rp_probe));
    set(&g_hooks[5], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    set(&g_hooks[6], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    set(&g_hooks[7], SEL_RP_START, SEL_TAG_FN(rp_start));
    set(&g_hooks[8], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    set(&g_hooks[9], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    set(&g_hooks[10], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    set(&g_hooks[11], SEL_RP_PRIORITY, 10);
    set(&g_hooks[12], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_berotracker");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
