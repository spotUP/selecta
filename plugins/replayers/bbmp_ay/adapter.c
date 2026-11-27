/* bbmp ay replayer (row I709a): a RENDER-kind adapter over the bbmp csrc/ay engines (third_party/bbmp_ay, GPL-3.0-or-later)
 * on the Ayumi chip emulator (third_party/ayumi, MIT) for four ZX Spectrum formats: Beepola (.bbsong, magic "BBSONG", I1223b; needs three data files, see setup_beepola_data), Flash Tracker (.fls, no magic),
 * Fuxoft AY Language (.fxm, no magic; .amad = AY file "ZXAYAMAD") and Sound Tracker compiled by Raxoft (AY file "ZXAYSTRC").
 * "ay" is claimed too, but the probe answers YES only for those two AY types, so ZXAYEMUL files stay with gme. The engines
 * need the rate at open time, so RP_OPEN opens once at 44100 Hz to learn the subsong count and metadata and RP_START
 * opens again at the real rate. A song plays until its engine reports the end; the safety stop is 20 minutes. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <stdlib.h>
#include <string.h>

struct bbay;
struct bbay* bbay_open(int kind, const uint8_t* data, uint32_t size, uint32_t track, uint32_t rate, uint32_t* tracks,
                       uint32_t* duration_ms, char* title, char* author, char* comment, uint32_t text_max);
uint32_t bbay_render(struct bbay* s, int16_t* out, uint32_t frames);
void bbay_close(struct bbay* s);
void bbay_set_data_dir(const char* dir);

#define BBAY_MAX_SECONDS 1200u
#define BBAY_TEXT 256u


typedef struct bbay_state {
    const sel_host* host;
    uint8_t* data;
    size_t size;
    int kind;
    struct bbay* engine;
    uint32_t rate;
    uint32_t subsong;
    uint32_t tracks;
    uint32_t duration_ms;
    uint64_t frames;
    int ended;
    char title[BBAY_TEXT];
    char author[BBAY_TEXT];
    char comment[BBAY_TEXT];
    sel_tag meta[7];
} bbay_state;

static void rp_close(void* state) {
    bbay_state* s = (bbay_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        bbay_close(s->engine);
        host->mem_free(host, s->data);
        host->mem_free(host, s);
    }
}

static struct bbay* open_engine(bbay_state* s, uint32_t track, uint32_t rate) {
    return bbay_open(s->kind, s->data, (uint32_t)s->size, track, rate, &s->tracks, &s->duration_ms, s->title, s->author,
                     s->comment, BBAY_TEXT);
}

/* Beepola's engine reads zx48.rom, p1d-samples.bin and svg-table-tail.bin from the folder in BBMP_BEEPOLA_DATA and checks size and
 * SHA-256 itself; a song that needs a missing one is refused (toast), the others play. Folder: the variable if set (engine side), else the host's
 * "support.dir" (<cache>/support, where the I751 downloader puts them, I751d), else config.dir. shortcut: one process-wide folder. */
static void setup_beepola_data(const sel_host* host) {
    const char* dir = host->config_get != NULL ? host->config_get(host, "support.dir", NULL) : NULL;
    if (dir == NULL || dir[0] == '\0') {
        dir = host->config_get != NULL ? host->config_get(host, "config.dir", NULL) : NULL;
    }
    if (dir != NULL && dir[0] != '\0') {
        bbay_set_data_dir(dir); /* libnix has no setenv; the variable still wins when set */
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbay_state* s;
    struct bbay* probe;
    if (src->stream != NULL || src->data == NULL || src->size < 64u || src->size > 0x100000u) {
        return NULL;
    }
    s = (bbay_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    setup_beepola_data(host);
    s->kind = bbay_kind_of(src->data, src->size, src->path);
    s->data = (uint8_t*)host->mem_alloc(host, src->size, SEL_MEM_FAST);
    if (s->kind == KIND_NONE || s->data == NULL) {
        host->mem_free(host, s->data);
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->data, src->data, src->size);
    s->size = src->size;
    probe = open_engine(s, 0u, 44100u);
    if (probe == NULL) { /* the engine refuses a file that is not really its format */
        rp_close(s);
        return NULL;
    }
    bbay_close(probe);
    info->voice_count = 0;
    info->subsong_count = s->tracks;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int restart(bbay_state* s, uint32_t subsong) {
    bbay_close(s->engine);
    s->engine = open_engine(s, subsong, s->rate);
    s->frames = 0;
    s->ended = 0;
    return s->engine != NULL;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbay_state* s = (bbay_state*)state;
    (void)voices;
    if (rate == 0u || subsong >= s->tracks) {
        return 0;
    }
    s->rate = rate;
    s->subsong = subsong;
    return restart(s, subsong);
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbay_state* s = (bbay_state*)state;
    uint32_t n;
    if (s->engine == NULL || s->ended) {
        return 0;
    }
    n = bbay_render(s->engine, out, frames);
    s->frames += n;
    if (n < frames || s->frames >= (uint64_t)s->rate * BBAY_MAX_SECONDS) {
        s->ended = 1;
    }
    return n;
}

static int rp_seek(void* state, uint32_t ms) {
    bbay_state* s = (bbay_state*)state;
    int16_t scratch[2048 * 2];
    uint64_t left = (uint64_t)ms * s->rate / 1000u;
    /* No random access in the engines: restart the subsong and run it forward, discarding the output. */
    if (s->engine == NULL || !restart(s, s->subsong)) {
        return 0;
    }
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
    bbay_state* s = (bbay_state*)state;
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
    s->meta[n++].value = (uintptr_t)(s->kind == KIND_BEEPOLA ? "Beepola" : s->kind == KIND_FLS ? "Flash Tracker" : s->kind == KIND_FXM ? "Fuxoft AY Language" : "Sound Tracker (Raxoft)");
    if (s->duration_ms != 0u) {
        s->meta[n].tag = SEL_META_DURATION_MS;
        s->meta[n++].value = (uintptr_t)s->duration_ms;
    }
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[14]; /* 7 static + 6 runtime hooks + END */
static sel_tag g_desc[5];

#define set bbay_set_tag

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = bbay_static_hooks(g_hooks); /* probe.c: shared with the Amiga manifest (I1223c) */
    set(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    set(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    set(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(rp_start));
    set(&g_hooks[n++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    set(&g_hooks[n++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    set(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    set(&g_hooks[n], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_ay");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
