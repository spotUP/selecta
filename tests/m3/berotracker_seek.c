/* I710bd: a BeRoTracker seek must return at once (it fast-forwards on a worker and RP_RENDER plays silence meanwhile), then the song
 * plays on from the target. Includes the adapter so its hooks can be called directly. Seeks deep into the song forwards, then
 * backwards (a restart), requires each call under 100 ms, waits for the worker, and requires non-silent audio afterwards.
 * usage: berotracker_seek <long song.brt>    prints berotracker_seek_ok */
#include "../../plugins/replayers/bbmp_berotracker/adapter.c"

#include <stdio.h>
#include <time.h>

static void* t_alloc(const sel_host* h, size_t n, uint32_t k) {
    (void)h;
    (void)k;
    return malloc(n);
}
static void t_free(const sel_host* h, void* p) {
    (void)h;
    free(p);
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static int seek_fast(void* st, uint32_t ms) {
    double t0 = now_ms(), dt;
    int ok = rp_seek(st, ms);
    dt = now_ms() - t0;
    printf("seek %u ms: ok=%d took %.1f ms\n", ms, ok, dt);
    return ok && dt < 100.0;
}

/* Renders until a non-silent block appears (the worker is done), within 120 s of wall time. */
static int plays_after_seek(void* st) {
    static int16_t buf[4096 * 2];
    double t0 = now_ms();
    while (now_ms() - t0 < 120000.0) {
        uint32_t i, n = rp_render(st, buf, 4096);
        for (i = 0; i < n * 2u; i++) {
            if (buf[i] != 0) {
                return 1;
            }
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    sel_host host;
    sel_song_source src;
    sel_rp_info info;
    FILE* f;
    uint8_t* data;
    long n;
    void* st;
    if (argc < 2 || (f = fopen(argv[1], "rb")) == NULL) {
        fprintf(stderr, "FAIL: need a song\n");
        return 1;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (uint8_t*)malloc((size_t)n);
    if (data == NULL || fread(data, 1, (size_t)n, f) != (size_t)n) {
        return 1;
    }
    fclose(f);
    memset(&host, 0, sizeof host);
    host.mem_alloc = t_alloc;
    host.mem_free = t_free;
    memset(&src, 0, sizeof src);
    src.data = data;
    src.size = (size_t)n;
    st = rp_open(&src, &host, &info);
    if (st == NULL || !rp_start(st, 0, 44100u, NULL)) {
        fprintf(stderr, "FAIL: open/start\n");
        return 1;
    }
    if (!seek_fast(st, 300000u) || !plays_after_seek(st)) {
        fprintf(stderr, "FAIL: forward seek slow or silent\n");
        return 1;
    }
    if (!seek_fast(st, 200000u) || !plays_after_seek(st)) {
        fprintf(stderr, "FAIL: backward seek slow or silent\n");
        return 1;
    }
    if (!seek_fast(st, 380000u) || !seek_fast(st, 10000u)) { /* a second seek cancels the first */
        fprintf(stderr, "FAIL: seek during seek\n");
        return 1;
    }
    rp_close(st);
    puts("berotracker_seek_ok");
    return 0;
}
