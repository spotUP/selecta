/* I285d: a many-hit fan-out must still list every source. search_reload_sources used to let the early sources' hit rows (40 long hits each)
 * fill the 16 KB Search view text, so the heading of a late source (YouTube) vanished. Through the real entry points (SOURCE_SEARCH * in,
 * pump, engine view out): 18 stand-in sources answer 40 long hits each (about 18 x 40 x 130 bytes, far over the text buffer). PASS: the
 * "From Fan Source 17 (40)" heading of the LAST source is a row, after the first source's heading and its hit rows.
 * With the per-source share (lim) removed in search_reload_sources the first sources fill the text and the last heading is missing.
 * Hermetic: SELECTA_NET_ALLOW=127.0.0.1 refuses every connect of the built-in network sources. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/machine.h>
#include <selecta/source.h>

#include "db/db.h"
#include "source.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NSRC 18

static char g_id[NSRC][16], g_name[NSRC][24];
static sel_source g_src[NSRC];

static void nap(long ms) {
    struct timespec ts;

    ts.tv_sec = 0;
    ts.tv_nsec = ms * 1000000L;
    nanosleep(&ts, NULL);
}

static int hook(const sel_host* host, const char* q, sel_search_sink* out) {
    char p[64], title[160];
    int i;

    (void)host;
    memset(title, 'T', sizeof title - 1u);
    title[sizeof title - 1u] = '\0';
    memcpy(title, "Long Hit ", 9u);
    for (i = 0; i < 40; i++) {
        snprintf(p, sizeof p, "%d/%s", i, q);
        if (!out->row(out->ctx, p, title, "Some Artist", "mod")) break;
    }
    return 40;
}

static void sink(void* ctx, const sel_message* evt) {
    (void)ctx;
    (void)evt;
}

static int send_line(sel_engine* e, const char* line) {
    static char pool[4][256];
    static unsigned next;

    return sel_engine_send_line(e, line, pool[next++ & 3u], sizeof pool[0]) == 0;
}

static uint32_t row_of(sel_engine* e, const char* prefix) {
    const sel_view_state* v = sel_engine_state(e)->view;
    uint32_t i;

    for (i = 0; i < v->row_n; i++) {
        if (strncmp(v->rows[i].text, prefix, strlen(prefix)) == 0) return i;
    }
    return UINT32_MAX;
}

int main(void) {
    const sel_host* host = sel_host_default();
    char path[] = "/tmp/sel-i285d-XXXXXX";
    char db[128];
    sel_engine_config cfg;
    sel_engine* e;
    sel_library* lib;
    uint32_t i, first, last;
    int fd = mkstemp(path);

    close(fd);
    snprintf(db, sizeof db, "%s.db", path);
    setenv("SELECTA_NET_ALLOW", "127.0.0.1", 1);
    lib = sel_library_open(host, sel_machine_probe(host), 0, db);
    memset(&cfg, 0, sizeof cfg);
    cfg.library = lib;
    cfg.queue_capacity = 32u;
    e = sel_engine_create(host, &cfg);
    if (lib == NULL || e == NULL) {
        puts("FAIL setup");
        return 1;
    }
    sel_source_register_builtin();
    for (i = 0; i < NSRC; i++) {
        snprintf(g_id[i], sizeof g_id[i], "fan%02u", (unsigned)i);
        snprintf(g_name[i], sizeof g_name[i], "Fan Source %02u", (unsigned)i);
        g_src[i].id = g_id[i];
        g_src[i].name = g_name[i];
        g_src[i].home = "";
        g_src[i].about = "I285d stand-in.";
        g_src[i].search = hook;
        if (!sel_source_register(&g_src[i])) {
            puts("FAIL register");
            return 1;
        }
    }
    /* rows[] is the visible window (20 by default); the Search page asks for the whole grouped result (I1030) */
    if (!send_line(e, "VIEW_SOURCE search") || !send_line(e, "VIEW_WINDOW 256") || !send_line(e, "SOURCE_SEARCH * \"abc\"")) {
        puts("FAIL send");
        return 1;
    }
    for (i = 0; i < 10000; i++) { /* until the last source has landed (its heading carries the true count) */
        sel_engine_pump(e, sink, NULL);
        if (row_of(e, "From Fan Source 17 (40)") != UINT32_MAX) break;
        nap(1);
    }
    first = row_of(e, "From Fan Source 00 (40)");
    last = row_of(e, "From Fan Source 17 (40)");
    if (first == UINT32_MAX) {
        puts("FAIL first source heading missing (sentinel: the fan-out ran)");
        return 1;
    }
    if (last == UINT32_MAX || last <= first + 1u) {
        printf("FAIL last source heading missing or no hit rows after the first: first=%u last=%u rows=%u\n", (unsigned)first, (unsigned)last,
               (unsigned)sel_engine_state(e)->view->row_n);
        return 1;
    }
    sel_engine_destroy(e);
    sel_library_close(lib);
    unlink(path);
    unlink(db);
    puts("search_fanout_share_ok");
    return 0;
}
