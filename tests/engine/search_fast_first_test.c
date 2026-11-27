/* I1400f: in an All-sources search a fast source's hits land while a slow network source is still out (Johan 2026-11-15:
 * modules.pl took 8 s and held the whole search page on one spinner). Through messages and the pump: a slow REMOTE source
 * (registered first, so registry order alone would run it first in the serial build) answers after 1.5 s; a fast local source
 * answers at once. PASS: the fast source's hit and its search_done event arrive while the slow source has not returned and the
 * search is still busy; the slow hit lands afterwards. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/machine.h>
#include <selecta/source.h>

#include "db/db.h"
#include "source.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static atomic_int g_slow_done;

static void nap(long ms) {
    struct timespec ts;

    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static int slow_search(const sel_host* host, const char* q, sel_search_sink* out) {
    (void)host;
    (void)q;
    nap(1500);
    out->row(out->ctx, "s1", "Slow Tune", "slow", "mod");
    atomic_store(&g_slow_done, 1);
    return 1;
}

static int fast_search(const sel_host* host, const char* q, sel_search_sink* out) {
    (void)host;
    (void)q;
    out->row(out->ctx, "f1", "Fast Tune", "fast", "mod");
    return 1;
}

static const sel_source g_slow = {
    "i1400fslow", "I1400f slow", "", "Answers late.", NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, SEL_SOURCE_REMOTE, NULL, NULL, slow_search, NULL, NULL, NULL, NULL,
};

static const sel_source g_fast = {
    "i1400ffast", "I1400f fast", "", "Answers at once.", NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, NULL, NULL, fast_search, NULL, NULL, NULL, NULL,
};

static unsigned g_fast_hits, g_fast_done, g_slow_hits, g_fast_hit_before_slow, g_fast_done_before_slow;

static void sink(void* ctx, const sel_message* evt) {
    (void)ctx;
    if (evt->id == SEL_EVT_LIBRARY_RESULT && evt->argc > 0) {
        const sel_tag* t = evt->args[0].v.t;
        const char* kind = (const char*)sel_tag_find(t, SEL_SRC_KIND, (uintptr_t)"");
        const char* key = (const char*)sel_tag_find(t, SEL_SRC_KEY, (uintptr_t)"");
        int done = strcmp(kind, "search_done") == 0;

        if (strcmp(key, "i1400ffast") == 0) {
            if (done) {
                g_fast_done++;
                g_fast_done_before_slow += atomic_load(&g_slow_done) == 0;
            } else {
                g_fast_hits++;
                g_fast_hit_before_slow += atomic_load(&g_slow_done) == 0;
            }
        } else if (strcmp(key, "i1400fslow") == 0 && !done) {
            g_slow_hits++;
        }
    }
}

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            return 1;                                   \
        }                                               \
    } while (0)

int main(void) {
    const sel_host* host = sel_host_default();
    char path[] = "/tmp/sel-i1400f-XXXXXX";
    char db[128], buf[256];
    sel_engine_config cfg;
    sel_engine* e;
    sel_library* lib;
    unsigned i;
    int fd = mkstemp(path);

    CHECK(fd >= 0);
    close(fd);
    snprintf(db, sizeof db, "%s.db", path);
    lib = sel_library_open(host, sel_machine_probe(host), 0, db);
    CHECK(lib != NULL);
    memset(&cfg, 0, sizeof cfg);
    cfg.library = lib;
    e = sel_engine_create(host, &cfg);
    CHECK(e != NULL);
    CHECK(sel_source_register(&g_slow)); /* first in registry order on purpose */
    CHECK(sel_source_register(&g_fast));
    sel_engine_set_search_timeout_ms(e, 5000); /* the slow source answers well inside its cap */
    CHECK(sel_engine_send_line(e, "SOURCE_SEARCH * \"enigma\"", buf, sizeof buf) == 0);
    for (i = 0; i < 100 && g_fast_done == 0u && !atomic_load(&g_slow_done); i++) { /* 1 s at most, inside the slow 1.5 s */
        sel_engine_pump(e, sink, NULL);
        nap(10);
    }
    CHECK(g_fast_hit_before_slow == 1u);  /* the fast hit is out while the slow source still searches */
    CHECK(g_fast_done_before_slow == 1u); /* and the fast section has finished (its loading mark goes) */
    CHECK(sel_engine_scan_busy(e));       /* the slow section is still pending */
    for (i = 0; i < 400 && sel_engine_scan_busy(e); i++) { /* the slow source lands, 4 s at most */
        sel_engine_pump(e, sink, NULL);
        nap(10);
    }
    CHECK(!sel_engine_scan_busy(e));
    CHECK(atomic_load(&g_slow_done) == 1);
    CHECK(g_slow_hits == 1u); /* the late source adds its hit when it lands */
    CHECK(g_fast_hits == 1u);
    sel_engine_destroy(e);
    sel_library_close(lib);
    unlink(path);
    unlink(db);
    puts("search_fast_first_ok");
    return 0;
}
