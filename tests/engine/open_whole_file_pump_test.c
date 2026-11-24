/* I285f: a replayer that needs the whole file (no SEL_RP_STREAMING) over http used to be drained by prepare_slot on the pump thread,
 * freezing the UI for as long as the download ran (YouTube webm, 36 KB/s). The drain now runs on the rd_play read thread.
 * A slow fake HTTP server sends 40 KB in 20 chunks (~2 s). PASS: every sel_engine_pump call returns in under 150 ms while the
 * download runs, and the song opens once the body is in. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/machine.h>
#include <selecta/plugin.h>
#include <selecta/protocol.h>
#include <selecta/replayer.h>
#include <selecta/tags.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "db/db.h"

#define BODY 40000
#define CHUNKS 20

static int g_fail;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static int g_state;
static uint32_t g_opened;

static int probe_mod(const uint8_t* d, size_t n, const char* name) {
    (void)d;
    (void)n;
    (void)name;
    return SEL_PROBE_YES;
}
static void* op(const sel_song_source* s, const sel_host* h, sel_rp_info* i) {
    (void)s;
    (void)h;
    i->subsong_count = 1;
    i->default_subsong = 0;
    return &g_state;
}
static void cl(void* st) { (void)st; }
static int st_(void* st, uint32_t sub, uint32_t rate, const sel_voices* v) {
    (void)st; (void)sub; (void)rate; (void)v;
    return 1;
}
static uint32_t rn(void* st, int16_t* out, uint32_t frames) {
    (void)st;
    memset(out, 0, (size_t)frames * 2u * sizeof *out);
    return frames;
}
/* no SEL_RP_STREAMING: the replayer needs the whole file */
static sel_tag hooks[] = {{SEL_RP_KIND, SEL_RP_KIND_RENDER}, {SEL_RP_NAME, (uintptr_t) "stubwhole"}, {SEL_RP_PROBE, SEL_TAG_FN(probe_mod)},
                          {SEL_RP_OPEN, SEL_TAG_FN(op)}, {SEL_RP_CLOSE, SEL_TAG_FN(cl)}, {SEL_RP_START, SEL_TAG_FN(st_)},
                          {SEL_RP_RENDER, SEL_TAG_FN(rn)}, {SEL_TAG_END, 0}};
static sel_tag desc[] = {{SEL_PLUGIN_ID, (uintptr_t) "stubwhole"}, {SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER},
                         {SEL_PLUGIN_TAGS, (uintptr_t)hooks}, {SEL_TAG_END, 0}};
static uint32_t reg_count(void) { return 1u; }
static const sel_tag* reg_get(uint32_t i) { return i == 0 ? desc : NULL; }

static void sink(void* ctx, const sel_message* m) {
    (void)ctx;
    if (m->id == SEL_EVT_SONG_OPENED) g_opened++;
}

static int g_lsock;

static void* server(void* arg) {
    char req[2048];
    char hdr[160];
    char chunk[BODY / CHUNKS];
    int c, i;
    struct timespec ts = {0, 100 * 1000000L};

    (void)arg;
    c = accept(g_lsock, NULL, NULL);
    if (c < 0) return NULL;
    (void)read(c, req, sizeof req);
    snprintf(hdr, sizeof hdr, "HTTP/1.0 200 OK\r\nContent-Length: %d\r\nContent-Type: application/octet-stream\r\n\r\n", BODY);
    (void)write(c, hdr, strlen(hdr));
    memset(chunk, 'x', sizeof chunk);
    for (i = 0; i < CHUNKS; i++) {
        if (write(c, chunk, sizeof chunk) < 0) break;
        nanosleep(&ts, NULL);
    }
    close(c);
    return NULL;
}

static long ms_since(const struct timespec* a) {
    struct timespec b;
    clock_gettime(CLOCK_MONOTONIC, &b);
    return (b.tv_sec - a->tv_sec) * 1000L + (b.tv_nsec - a->tv_nsec) / 1000000L;
}

int main(void) {
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    pthread_t th;
    sel_engine_config cfg;
    sel_engine* e;
    struct sel_library* lib;
    sel_message m;
    char pool[1536], line[200], db[] = "/tmp/sel-i285f-XXXXXX";
    long worst = 0;
    int t, fd;
    struct timespec t0, t1;

    setenv("SELECTA_NET_ALLOW", "127.0.0.1", 1);
    g_lsock = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(g_lsock, (struct sockaddr*)&a, sizeof a) == 0 && listen(g_lsock, 1) == 0);
    getsockname(g_lsock, (struct sockaddr*)&a, &al);
    pthread_create(&th, NULL, server, NULL);

    fd = mkstemp(db);
    close(fd);
    lib = sel_library_open(sel_host_default(), sel_machine_probe(sel_host_default()), 0, db);
    memset(&cfg, 0, sizeof cfg);
    cfg.registry_count = reg_count;
    cfg.registry_get = reg_get;
    cfg.library = lib;
    e = sel_engine_create(sel_host_default(), &cfg);
    CHECK(e != NULL);

    snprintf(line, sizeof line, "OPEN http://127.0.0.1:%d/slow.webm", (int)ntohs(a.sin_port));
    CHECK(sel_codec_decode(line, SEL_MSG_CMD, &m, pool, sizeof pool) == SEL_CODEC_OK);
    sel_engine_send(e, &m);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (t = 0; t < 400 && g_opened < 1; t++) {
        long d;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        sel_engine_pump(e, sink, NULL);
        d = ms_since(&t1);
        if (d > worst) worst = d;
        usleep(10000);
    }
    printf("worst pump %ld ms, open after %ld ms\n", worst, ms_since(&t0));
    CHECK(g_opened == 1);
    CHECK(ms_since(&t0) > 1000); /* the download really was slow, so a blocking drain would have shown */
    CHECK(worst < 150);
    pthread_join(th, NULL);
    sel_engine_destroy(e);
    sel_library_close(lib);
    unlink(db);
    if (g_fail == 0) puts("open_whole_file_pump_ok");
    return g_fail != 0;
}
