/* I1530d: the Raspberry Pi PCM path. The header the engine writes (sel_pi_decode_file in pi_helper.c) must parse in
 * the pipcm player (plugins/replayers/pipcm), and the player must render the big-endian samples it was fed: a file
 * stream read in odd pieces, mono duplicated, seek by time, duration from the size. A Pi that does not answer leaves
 * no file behind, so the engine falls back to its no_replayer path. */
#include "net/pi_helper.h"
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>
#include <selecta/tags.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            fails++;                                    \
        }                                               \
    } while (0)

const sel_tag* sel_plugin_entry(uint32_t host_api);

static void* h_alloc(const sel_host* h, size_t n, uint32_t kind) {
    (void)h;
    (void)kind;
    return malloc(n);
}

static void h_free(const sel_host* h, void* p) {
    (void)h;
    free(p);
}

typedef struct mem_stream {
    const uint8_t* d;
    size_t n, at;
} mem_stream;

static size_t ms_read(void* ctx, uint8_t* dst, size_t max) {
    mem_stream* m = (mem_stream*)ctx;
    size_t k = m->n - m->at;
    if (k > max) k = max;
    if (k > 5u) k = 5u; /* odd pieces: a sample split across two reads */
    memcpy(dst, m->d + m->at, k);
    m->at += k;
    return k;
}

static int ms_ended(void* ctx) {
    mem_stream* m = (mem_stream*)ctx;
    return m->at >= m->n;
}

static int ms_seek(void* ctx, uint64_t pos) {
    mem_stream* m = (mem_stream*)ctx;
    m->at = pos < m->n ? (size_t)pos : m->n;
    return 1;
}

static size_t build(uint8_t* out, uint32_t rate, uint32_t ch, const int16_t* s, size_t count) {
    size_t i;
    sel_pi_pcm_header(out, rate, ch);
    for (i = 0; i < count; i++) {
        out[SEL_PI_PCM_HEADER + 2u * i] = (uint8_t)((uint16_t)s[i] >> 8);
        out[SEL_PI_PCM_HEADER + 2u * i + 1u] = (uint8_t)s[i];
    }
    return SEL_PI_PCM_HEADER + 2u * count;
}

int main(void) {
    static sel_host host;
    const sel_tag* desc;
    const sel_tag* hooks;
    sel_rp_open_fn open_fn;
    sel_rp_start_fn start_fn;
    sel_rp_render_fn render_fn;
    sel_rp_seek_fn seek_fn;
    sel_rp_close_fn close_fn;
    sel_rp_metadata_fn meta_fn;
    uint8_t file[256];
    int16_t out[64];
    uint32_t r = 0, c = 0;
    const int16_t st[] = {0x1234, -2, 300, -300, 32767, -32768, 7, 8};
    const int16_t mono[] = {100, -100, 5};
    size_t n;

    host.mem_alloc = h_alloc;
    host.mem_free = h_free;
    desc = sel_plugin_entry(1);
    hooks = (const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0);
    CHECK(hooks != NULL);
    open_fn = (sel_rp_open_fn)sel_tag_find(hooks, SEL_RP_OPEN, 0);
    start_fn = (sel_rp_start_fn)sel_tag_find(hooks, SEL_RP_START, 0);
    render_fn = (sel_rp_render_fn)sel_tag_find(hooks, SEL_RP_RENDER, 0);
    seek_fn = (sel_rp_seek_fn)sel_tag_find(hooks, SEL_RP_SEEK, 0);
    close_fn = (sel_rp_close_fn)sel_tag_find(hooks, SEL_RP_CLOSE, 0);
    meta_fn = (sel_rp_metadata_fn)sel_tag_find(hooks, SEL_RP_METADATA, 0);
    CHECK(sel_tag_find(hooks, SEL_RP_STREAMING, 0) == 1);

    /* Header contract between the engine writer and the player parser. */
    n = build(file, 22050u, 2u, st, 8);
    CHECK(pipcm_parse(file, n, &r, &c) == 1 && r == 22050u && c == 2u);
    CHECK(pipcm_probe(file, n, "x.sid") == SEL_PROBE_YES);
    CHECK(pipcm_probe(file, 15, "x") == SEL_PROBE_NO);
    file[0] = 'X';
    CHECK(pipcm_probe(file, n, "x") == SEL_PROBE_NO);
    sel_pi_pcm_header(file, 22050u, 3u);
    CHECK(pipcm_probe(file, n, "x") == SEL_PROBE_NO);

    /* Stereo through a file stream in 5-byte pieces, same rate: the samples come out as written. */
    {
        mem_stream m;
        sel_byte_stream bs;
        sel_song_source src;
        sel_rp_info info;
        void* s;
        const sel_tag* meta;
        n = build(file, 1000u, 2u, st, 8);
        m.d = file;
        m.n = n;
        m.at = 0;
        memset(&bs, 0, sizeof bs);
        bs.ctx = &m;
        bs.read = ms_read;
        bs.read_wait = ms_read;
        bs.ended = ms_ended;
        bs.seek = ms_seek;
        bs.total = n;
        src.data = file;
        src.size = n;
        src.path = "song.xyz";
        src.stream = &bs;
        memset(&info, 0, sizeof info);
        s = open_fn(&src, &host, &info);
        CHECK(s != NULL && info.subsong_count == 1u);
        CHECK(start_fn(s, 0, 1000u, NULL) == 1);
        memset(out, 0, sizeof out);
        CHECK(render_fn(s, out, 16) == 4u);
        CHECK(memcmp(out, st, sizeof st) == 0);
        /* 2 ms at 1000 Hz is frame 2. */
        CHECK(seek_fn(s, 2) == 1);
        CHECK(render_fn(s, out, 16) == 2u);
        CHECK(out[0] == 32767 && out[1] == -32768 && out[2] == 7 && out[3] == 8);
        meta = meta_fn(s);
        CHECK(sel_tag_find(meta, SEL_META_DURATION_MS, 0) == 4u);
        CHECK(sel_tag_find(meta, SEL_META_CHANNELS, 0) == 2u);
        close_fn(s);
    }

    /* Mono, whole file in memory: each sample on both channels. */
    {
        sel_song_source src;
        sel_rp_info info;
        void* s;
        n = build(file, 1000u, 1u, mono, 3);
        src.data = file;
        src.size = n;
        src.path = NULL;
        src.stream = NULL;
        s = open_fn(&src, &host, &info);
        CHECK(s != NULL);
        CHECK(start_fn(s, 0, 1000u, NULL) == 1);
        CHECK(render_fn(s, out, 16) == 3u);
        CHECK(out[0] == 100 && out[1] == 100 && out[2] == -100 && out[3] == -100 && out[4] == 5 && out[5] == 5);
        close_fn(s);
    }

    /* Not a pipcm file: no open. */
    {
        sel_song_source src;
        sel_rp_info info;
        memset(file, 0, sizeof file);
        src.data = file;
        src.size = 64;
        src.path = NULL;
        src.stream = NULL;
        CHECK(open_fn(&src, &host, &info) == NULL);
    }

    /* A Pi that does not answer: 0 and no file left, so the engine keeps its no_replayer path. */
    {
        const char* tmp = "pipcm_test_out.tmp";
        FILE* f;
        CHECK(sel_pi_decode_file("127.0.0.1", 1u, "k", "song.xyz", 22050u, st, sizeof st, tmp) == 0);
        f = fopen(tmp, "rb");
        CHECK(f == NULL);
        if (f != NULL) fclose(f);
        CHECK(sel_pi_decode_file("127.0.0.1", 1u, "k", "song.xyz", 22050u, NULL, 0, tmp) == 0);
    }

    if (fails == 0) {
        printf("pipcm_ok\n");
    }
    return fails == 0 ? 0 : 1;
}
