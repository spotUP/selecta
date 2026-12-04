/* libxmp replayer (design doc "Format coverage rule", row I697): a RENDER-kind adapter over libxmp, the engine bbmp
 * uses for its xmp backend. Claims only the tracker formats that neither libopenmpt nor UADE/nuade play: Liquid Tracker,
 * Megatracker, Archimedes Tracker, Coconizer, Fuchs Tracker and the early Music Editor songs MED2, MED3 and MED4. The render stops when the order list ends; loops are
 * not followed. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <xmp.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define XMP_TEXT 128u
#define XMP_CHUNK_FRAMES 256u

typedef struct xmp_state {
    const sel_host* host;
    xmp_context ctx;
    int started;
    uint32_t rate;
    uint32_t chn;               /* module channels, the note lanes drawn (8c4f) */
    int viz_pos, viz_row;       /* row seen at the last RP_VIZ_NOTES call */
    uint32_t viz_pitch[XMP_MAX_CHANNELS];
    struct xmp_frame_info fi;   /* in the state, not on the audio task's stack (2 KB; small Amiga stacks) */
    char title[XMP_TEXT], format[XMP_TEXT];
    sel_tag meta[4];
} xmp_state;

/* True when the libxmp type ends in the given Music Editor loader name ("MED 2.10 MED4"). The later OctaMED MMD0-3 loaders
 * report other names ("MMD0" ...) and stay with their own replayers. */
static int type_ends_with(const char* type, const char* tail) {
    size_t n = strlen(type), t = strlen(tail);
    return n >= t && strcmp(type + n - t, tail) == 0;
}

/* The loaders this plugin stands for, named as libxmp reports them. */
static int claimed_type(const char* type) {
    return type_ends_with(type, " MED2") || type_ends_with(type, " MED3") || type_ends_with(type, " MED4") ||
           strstr(type, "Liquid") != NULL || strstr(type, "Megatracker") != NULL ||
           strstr(type, "Archimedes") != NULL || strstr(type, "Coconizer") != NULL || strstr(type, "Fuchs") != NULL;
}

static void copy_text(char* dst, const char* src) {
    strncpy(dst, src != NULL ? src : "", XMP_TEXT - 1u);
    dst[XMP_TEXT - 1u] = '\0';
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    xmp_state* s;
    struct xmp_module_info mi;
    if (src->stream != NULL || src->data == NULL || src->size > 0x7fffffffu) {
        return NULL;
    }
    s = (xmp_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->ctx = xmp_create_context();
    if (s->ctx == NULL) {
        host->mem_free(host, s);
        return NULL;
    }
    if (xmp_load_module_from_memory(s->ctx, src->data, (long)src->size) != 0) {
        xmp_free_context(s->ctx);
        host->mem_free(host, s);
        return NULL;
    }
    xmp_get_module_info(s->ctx, &mi);
    if (!claimed_type(mi.mod->type)) {
        xmp_release_module(s->ctx);
        xmp_free_context(s->ctx);
        host->mem_free(host, s);
        return NULL;
    }
    s->chn = mi.mod->chn > 0 ? (uint32_t)mi.mod->chn : 0u;
    copy_text(s->title, mi.mod->name);
    copy_text(s->format, mi.mod->type);
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static void rp_close(void* state) {
    xmp_state* s = (xmp_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        if (s->started) {
            xmp_end_player(s->ctx);
        }
        xmp_release_module(s->ctx);
        xmp_free_context(s->ctx);
        host->mem_free(host, s);
    }
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    xmp_state* s = (xmp_state*)state;
    (void)voices;
    if (rate == 0u || subsong != 0u) {
        return 0;
    }
    if (s->started) {
        xmp_end_player(s->ctx);
        s->started = 0;
    }
    if (xmp_start_player(s->ctx, (int)rate, 0) != 0) {
        return 0;
    }
    s->started = 1;
    s->rate = rate;
    s->viz_pos = -1;
    memset(s->viz_pitch, 0, sizeof s->viz_pitch);
    return 1;
}

/* Stereo 16-bit frames. The chunk the song ends inside is dropped: at most XMP_CHUNK_FRAMES frames. */
static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    xmp_state* s = (xmp_state*)state;
    uint32_t done = 0;
    while (done < frames) {
        uint32_t n = frames - done < XMP_CHUNK_FRAMES ? frames - done : XMP_CHUNK_FRAMES;
        if (xmp_play_buffer(s->ctx, out + 2u * done, (int)(n * 4u), 1) != 0) {
            break;
        }
        done += n;
    }
    return done;
}

static int rp_seek(void* state, uint32_t ms) {
    xmp_state* s = (xmp_state*)state;
    return xmp_seek_time(s->ctx, (int)ms) >= 0;
}

static const sel_tag* rp_metadata(void* state) {
    xmp_state* s = (xmp_state*)state;
    uint32_t n = 0;
    if (s->title[0] != '\0') {
        s->meta[n].tag = SEL_META_TITLE;
        s->meta[n++].value = (uintptr_t)s->title;
    }
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t)s->format;
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

/* Hz 24.8 of pattern note n (1..120, 1 = C-0); 0 for no note. Same table as the openmpt adapter. */
static uint32_t note_hz_q8(uint32_t note) {
    static const uint32_t c0_q8[12] = {4186, 4434, 4698, 4978, 5274, 5588, 5920, 6272, 6645, 7040, 7459, 7902};
    return note >= 1u && note <= 120u ? c0_q8[(note - 1u) % 12u] << ((note - 1u) / 12u) : 0u;
}

/* RP_VIZ_NOTES (8c4f): libxmp mixes itself, so the note lanes read its channel info, like the openmpt adapter: on a new
 * row a channel with a pattern note takes that note (key off, cut and fade clear it); it shows while libxmp's final
 * volume for the channel is above 0. */
static uint32_t rp_viz_notes(void* state, uint32_t* pitch_q8, uint8_t* note_on, uint32_t max_voices) {
    xmp_state* s = (xmp_state*)state;
    const struct xmp_frame_info* fi = &s->fi;
    uint32_t n = s->chn < max_voices ? s->chn : max_voices, ch;
    int fresh;
    if (!s->started) {
        return 0;
    }
    if (n > XMP_MAX_CHANNELS) n = XMP_MAX_CHANNELS;
    xmp_get_frame_info(s->ctx, &s->fi);
    fresh = fi->pos != s->viz_pos || fi->row != s->viz_row;
    s->viz_pos = fi->pos;
    s->viz_row = fi->row;
    for (ch = 0; ch < n; ch++) {
        const struct xmp_channel_info* ci = &fi->channel_info[ch];
        uint32_t note = ci->event.note;
        note_on[ch] = 0;
        if (fresh && note >= 1u && note <= 120u) {
            s->viz_pitch[ch] = note_hz_q8(note);
            note_on[ch] = 1;
        } else if (fresh && note >= XMP_KEY_OFF) {
            s->viz_pitch[ch] = 0;
        }
        pitch_q8[ch] = ci->volume > 0u ? s->viz_pitch[ch] : 0u;
    }
    return n;
}

static sel_tag g_hooks[17];
static sel_tag g_desc[5];

#define set xmp_set_tag

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t k;
    if (host_api < 1u) {
        return NULL;
    }
    k = xmp_static_hooks(g_hooks);
    set(&g_hooks[k++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    set(&g_hooks[k++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    set(&g_hooks[k++], SEL_RP_START, SEL_TAG_FN(rp_start));
    set(&g_hooks[k++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    set(&g_hooks[k++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    set(&g_hooks[k++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    set(&g_hooks[k++], SEL_RP_VIZ_NOTES, SEL_TAG_FN(rp_viz_notes));
    set(&g_hooks[k], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "xmp");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
