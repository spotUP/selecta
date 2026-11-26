/* bbmp shroom replayer (row I710aa): a RENDER-kind adapter over bbmp's csrc/retro shroom engine (third_party/bbmp_shroom, GPL-3.0-or-later),
 * which plays Mario Paint music editor songs (.sho, magic "shro"). The instrument sounds are Nintendo data and are never shipped or downloaded:
 * the user supplies Mariopants' notes.wav as the declared system file mariopants-notes.wav (RP_SYSFILE, I710ga, no URLs). Without it the host
 * does not call open (system_file_missing). The glue converts the wav to the engine's note table at load time. The song is rendered at
 * RP_START into one buffer that rp_render copies out. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int bbshroom_render(const uint8_t* data, size_t size, uint32_t rate, int check_only, int16_t** pcm, uint64_t* frames, long* duration_ms,
                    char* err, size_t errn, const char* notes_path);

typedef struct bbsh_state {
    const sel_host* host;
    uint8_t* data;
    size_t size;
    int tracks;
    int16_t* pcm;
    uint64_t frames;
    uint64_t pos;
    uint32_t rate;
    char disk[1024]; /* config_get sysfile path, "" when the host gave none */
    sel_tag meta[3];
} bbsh_state;

static int has_magic(const uint8_t* data, size_t size) {
    return size >= 7u && memcmp(data, "shro", 4) == 0;
}

static void rp_close(void* state) {
    bbsh_state* s = (bbsh_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        free(s->pcm);
        free(s->data);
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbsh_state* s;
    char err[256];
    const char* disk = host->config_get != NULL ? host->config_get(host, "sysfile.mariopants-notes.wav", NULL) : NULL;
    if (src->stream != NULL || src->data == NULL || !has_magic(src->data, src->size) ||
        !bbshroom_render(src->data, src->size, 44100u, 1, NULL, NULL, NULL, err, sizeof err, disk)) {
        return NULL;
    }
    s = (bbsh_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    if (disk != NULL && strlen(disk) < sizeof s->disk) {
        strcpy(s->disk, disk);
    }
    s->data = (uint8_t*)malloc(src->size);
    if (s->data == NULL) {
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->data, src->data, src->size);
    s->size = src->size;
    s->tracks = 1;
    info->voice_count = 0;
    info->subsong_count = (uint32_t)s->tracks;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbsh_state* s = (bbsh_state*)state;
    char err[256];
    long dur = 0;
    (void)voices;
    if (rate < 8000u || rate > 192000u || subsong >= (uint32_t)s->tracks) {
        return 0;
    }
    free(s->pcm);
    s->pcm = NULL;
    s->frames = s->pos = 0;
    s->rate = rate;
    if (!bbshroom_render(s->data, s->size, rate, 0, &s->pcm, &s->frames, &dur, err, sizeof err, s->disk[0] != '\0' ? s->disk : NULL) ||
        s->frames == 0u) {
        free(s->pcm);
        s->pcm = NULL;
        s->frames = 0;
        return 0;
    }
    return 1;
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbsh_state* s = (bbsh_state*)state;
    uint64_t left = s->pcm != NULL ? s->frames - s->pos : 0u;
    uint32_t n = left < frames ? (uint32_t)left : frames;
    if (n > 0u) {
        memcpy(out, s->pcm + s->pos * 2u, (size_t)n * 4u);
        s->pos += n;
    }
    return n;
}

static int rp_seek(void* state, uint32_t ms) {
    bbsh_state* s = (bbsh_state*)state;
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
    bbsh_state* s = (bbsh_state*)state;
    uint32_t n = 0;
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t) "Shroom (Mario Paint)";
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[16]; /* 9 static + 6 runtime hooks + END */
static sel_tag g_desc[5];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t k;
    if (host_api < 1u) {
        return NULL;
    }
    k = bbmp_shroom_static_hooks(g_hooks); /* shared with the Amiga manifest (probe.c) */
    bbmp_shroom_set_tag(&g_hooks[k++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    bbmp_shroom_set_tag(&g_hooks[k++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    bbmp_shroom_set_tag(&g_hooks[k++], SEL_RP_START, SEL_TAG_FN(rp_start));
    bbmp_shroom_set_tag(&g_hooks[k++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    bbmp_shroom_set_tag(&g_hooks[k++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    bbmp_shroom_set_tag(&g_hooks[k++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    bbmp_shroom_set_tag(&g_hooks[k], SEL_TAG_END, 0);

    bbmp_shroom_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_shroom_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_shroom");
    bbmp_shroom_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_shroom_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_shroom_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
