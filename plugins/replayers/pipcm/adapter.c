/* pipcm: plays the PCM file the engine wrote from a Raspberry Pi /pcm reply (I1530d,
 * thoughts/shared/plans/2026-11-25-pi-offload.md section 2 A4). The engine asks the Pi only for a song this
 * machine has no player for, writes the reply behind a 16-byte header (probe.h) and opens that file as a normal
 * song. The file arrives as a file-backed sel_byte_stream (SEL_RP_STREAMING), read in 4 KB pieces, so a long song
 * never sits in RAM; a whole file in memory (no stream) plays too. Samples are signed 16-bit big-endian; mono is
 * duplicated to both channels and sel_stream_pcm resamples to the output rate. Integer code only. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"
#include "stream/stream_pcm.h"

#include <string.h>

#define PIPCM_BUF 4096u

typedef struct pipcm_state {
    const sel_host* host;
    const sel_byte_stream* in; /* NULL: the whole file is in data/size */
    const uint8_t* data;
    size_t size;
    uint64_t pos;    /* byte offset of the next sample byte in the file */
    uint64_t total;  /* file size in bytes, 0 when unknown */
    uint32_t hz, channels, rate;
    uint8_t buf[PIPCM_BUF];
    size_t buf_n, buf_at;
    sel_stream_pcm pcm;
    sel_tag meta[5];
} pipcm_state;

static uint32_t frame_bytes(const pipcm_state* s) {
    return s->channels * 2u;
}

static void go_to(pipcm_state* s, uint64_t off) {
    s->pos = off;
    s->buf_n = 0;
    s->buf_at = 0;
    if (s->in != NULL && s->in->seek != NULL) {
        s->in->seek(s->in->ctx, off);
    }
}

/* Next sample byte pair into *v; 0 at the end of the data. */
static int next_sample(pipcm_state* s, int16_t* v) {
    uint8_t b[2];
    if (s->in == NULL) {
        if (s->pos + 2u > s->size) {
            return 0;
        }
        b[0] = s->data[s->pos];
        b[1] = s->data[s->pos + 1u];
    } else {
        unsigned i;
        for (i = 0; i < 2u; i++) {
            if (s->buf_at >= s->buf_n) {
                s->buf_n = s->in->read(s->in->ctx, s->buf, sizeof s->buf);
                s->buf_at = 0;
                if (s->buf_n == 0u) {
                    return 0;
                }
            }
            b[i] = s->buf[s->buf_at++];
        }
    }
    s->pos += 2u;
    *v = (int16_t)(uint16_t)(((unsigned)b[0] << 8) | b[1]);
    return 1;
}

static uint32_t pull(void* ctx, int16_t* out, uint32_t frames) {
    pipcm_state* s = (pipcm_state*)ctx;
    uint32_t n = 0;
    while (n < frames) {
        int16_t l, r;
        if (!next_sample(s, &l)) {
            break;
        }
        r = l;
        if (s->channels == 2u && !next_sample(s, &r)) {
            break;
        }
        out[n * 2u] = l;
        out[n * 2u + 1u] = r;
        n++;
    }
    return n;
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    pipcm_state* s;
    uint32_t hz, ch;
    if (!pipcm_parse(src->data, src->size, &hz, &ch)) {
        return NULL;
    }
    s = (pipcm_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->in = src->stream;
    s->data = src->data;
    s->size = src->size;
    s->hz = hz;
    s->channels = ch;
    s->total = s->in != NULL ? s->in->total : (uint64_t)src->size;
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static void rp_close(void* state) {
    pipcm_state* s = (pipcm_state*)state;
    if (s != NULL) {
        s->host->mem_free(s->host, s);
    }
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    pipcm_state* s = (pipcm_state*)state;
    (void)subsong;
    (void)voices;
    if (rate == 0u) {
        return 0;
    }
    s->rate = rate;
    go_to(s, PIPCM_HEADER);
    sel_stream_pcm_reset(&s->pcm, pull, s, s->hz, rate);
    return 1;
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    pipcm_state* s = (pipcm_state*)state;
    return sel_stream_pcm_read(&s->pcm, out, frames);
}

/* Raw PCM: the byte offset follows from the time, no decode. */
static int rp_seek(void* state, uint32_t ms) {
    pipcm_state* s = (pipcm_state*)state;
    uint64_t off = PIPCM_HEADER + (uint64_t)ms * s->hz / 1000u * frame_bytes(s);
    if (s->in != NULL && s->in->seek == NULL) {
        return 0;
    }
    if (s->total > PIPCM_HEADER && off > s->total) {
        off = s->total;
    }
    go_to(s, off);
    sel_stream_pcm_reset(&s->pcm, pull, s, s->hz, s->rate);
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    pipcm_state* s = (pipcm_state*)state;
    uint32_t n = 0;
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t) "Raspberry Pi PCM";
    s->meta[n].tag = SEL_META_CHANNELS;
    s->meta[n++].value = (uintptr_t)s->channels;
    if (s->total > PIPCM_HEADER) {
        s->meta[n].tag = SEL_META_DURATION_MS;
        s->meta[n++].value = (uintptr_t)((s->total - PIPCM_HEADER) / frame_bytes(s) * 1000u / s->hz);
        s->meta[n].tag = SEL_META_SIZE;
        s->meta[n++].value = (uintptr_t)s->total;
    }
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

/* pipcm_static_hooks gives 8 tags (probe.c), this entry adds 6 hooks and the END tag: 15. The typedef fails the
 * build when the table is too small (I1319c). */
enum { PIPCM_HOOK_MAX = 16, PIPCM_HOOK_NEED = 8 + 6 + 1 };
typedef char pipcm_hooks_fit[PIPCM_HOOK_MAX >= PIPCM_HOOK_NEED ? 1 : -1];
static sel_tag g_hooks[PIPCM_HOOK_MAX];
static sel_tag g_desc[5];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = pipcm_static_hooks(g_hooks);
    pipcm_set_tag(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    pipcm_set_tag(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    pipcm_set_tag(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(rp_start));
    pipcm_set_tag(&g_hooks[n++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    pipcm_set_tag(&g_hooks[n++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    pipcm_set_tag(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    pipcm_set_tag(&g_hooks[n], SEL_TAG_END, 0);

    pipcm_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    pipcm_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "pipcm");
    pipcm_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    pipcm_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    pipcm_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
