/* I1058e: opening an unfetched HippoPlayer list through the engine's posted read (sel_engine_playlist_keys_post / _take).
 * The cmake script (tests/net/hippo_lazy_open.cmake) has already synced the lists into argv[1] with the CLI against the net fixture,
 * so the list is known but empty, and SELECTA_CACHE_DIR holds hippo_base.txt.
 *   1. The posted read fetches the list's prg on the worker: exactly 1 prg request, keys non-empty.
 *   2. The pump's take posts a folders reload: lib_reads_applied advances by one (the tree count is not stale).
 *   3. Opening the same list again: no new request and no reload.
 * argv[1] = library db, argv[2] = the fixture request log (requests.jsonl). */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/machine.h>
#include <selecta/protocol.h>
#include <selecta/registry.h>
#include <selecta/source.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "db/db.h"
#include "db/db_internal.h"
#include "engine_test_db_lock.h"
#include "source.h"

static int g_fail;

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static void sink(void* ctx, const sel_message* evt) {
    (void)ctx;
    if (evt->id == SEL_EVT_ERROR) printf("engine error: %s %s\n", evt->argc > 0 ? evt->args[0].v.s : "", evt->argc > 1 ? evt->args[1].v.s : "");
}

/* Lines of the fixture request log that contain `needle`. */
static unsigned log_count(const char* path, const char* needle) {
    char line[4096];
    unsigned n = 0;
    FILE* f = fopen(path, "r");

    if (f == NULL) return 0;
    while (fgets(line, sizeof line, f) != NULL) {
        if (strstr(line, needle) != NULL) n++;
    }
    fclose(f);
    return n;
}

/* I1082e: with SELECTA_TEST_SNAP set the engine runs in snapshot mode: the UI side (this thread) acquires after each pump and the
 * take defers its folder reload to the pump. */
static int g_snap;
static void pump1(sel_engine* e) {
    sel_engine_pump(e, sink, NULL);
    (void)sel_engine_ui_acquire(e);
}

static long ms_since(const struct timespec* t0) {
    struct timespec t1;

    clock_gettime(CLOCK_MONOTONIC, &t1);
    return (long)((t1.tv_sec - t0->tv_sec) * 1000L + (t1.tv_nsec - t0->tv_nsec) / 1000000L);
}

/* Pumps until the engine applied `want` posted reads since `base` (or 15 s). */
static uint32_t pump_reads(sel_engine* e, uint32_t base, uint32_t want) {
    struct timespec t0;
    sel_engine_stats s;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        pump1(e);
        sel_engine_stats_get(e, &s);
        if (s.lib_reads_applied >= base + want || ms_since(&t0) > 15000) return s.lib_reads_applied - base;
        usleep(2000);
    }
}

static uint32_t reads_now(sel_engine* e) {
    sel_engine_stats s;

    sel_engine_stats_get(e, &s);
    return s.lib_reads_applied;
}

/* Pumps until no posted read is pending (or 15 s): the reload the take posted (I1058e) can still be in flight, and its answer
 * must not count as a read caused by the next, already filled, request. */
static void settle(sel_engine* e) {
    struct timespec t0;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    do {
        pump1(e);
        if (!sel_engine_reads_pending(e)) {
            pump1(e);
            if (!sel_engine_reads_pending(e)) return;
        }
        usleep(2000);
    } while (ms_since(&t0) < 15000);
}

int main(int argc, char** argv) {
    const sel_host* host;
    char *db, *logp, pool[1024], keys[4096];
    sel_engine_config cfg;
    sel_engine* e;
    sel_library* lib;
    sqlite3_stmt* st;
    uint32_t id = 0, got_id = 0, n = 0, base, taken = 0, prg0;
    int ok = 0;
    struct timespec t0;

    if (argc < 3) return 2;
    db = argv[1];
    logp = argv[2];
    (void)pool;
    host = sel_host_default();
    CHECK(sel_registry_init(host) > 0);
    lib = sel_library_open(host, sel_machine_probe(host), 0, db);
    CHECK(lib != NULL);
    memset(&cfg, 0, sizeof cfg);
    cfg.library = lib;
    cfg.registry_count = sel_registry_count;
    cfg.registry_get = sel_registry_get;
    e = sel_engine_create(host, &cfg);
    CHECK(e != NULL);
    g_snap = getenv("SELECTA_TEST_SNAP") != NULL;
    if (g_snap) CHECK(sel_engine_publish_enable(e, 1u) == 1);

    prg0 = log_count(logp, ".prg");
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (ms_since(&t0) < 300) { /* settle: reads the engine posts on its own at start are not this test's */
        pump1(e);
        usleep(2000);
    }
    db_enter(lib);
    CHECK(sqlite3_prepare_v2(lib->db, "SELECT id FROM playlists WHERE name='LMan - SID Chip Club'", -1, &st, NULL) == SQLITE_OK);
    if (sqlite3_step(st) == SQLITE_ROW) id = (uint32_t)sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    db_leave(lib);
    CHECK(id != 0u);
    CHECK(sel_library_playlist_keys(lib, id, keys, sizeof keys, &n) == SEL_FOLDER_OK && n == 0u); /* listed, not filled */

    if (argc > 3 && strcmp(argv[3], "row") == 0) {
        /* I1389: the hippo source row (key hippo:<file>.prg, what search and source lists show) opens as its playlist: OPEN fetches
         * the prg once and queues its songs; QUEUE_ADD of the same row queues them again (no fetch). Never a .prg in the queue. */
        static const char* const cmds[2] = {"OPEN \"hippo:LMan_SID_Chip_Club.prg\"", "QUEUE_ADD \"hippo:LMan_SID_Chip_Club.prg\""};
        int step;

        for (step = 0; step < 2; step++) {
            sel_message m;
            const sel_state* es;
            uint32_t want = 2u * (uint32_t)(step + 1), i, playable = 0;

            CHECK(sel_codec_decode(cmds[step], SEL_MSG_CMD, &m, pool, sizeof pool) == SEL_CODEC_OK);
            sel_engine_send(e, &m);
            clock_gettime(CLOCK_MONOTONIC, &t0);
            do {
                pump1(e);
                sel_engine_pump_reads(e, sink, NULL, 100u);
                es = sel_engine_state(e);
                if (es->queue_count >= want) break;
                usleep(2000);
            } while (ms_since(&t0) < 15000);
            es = sel_engine_state(e);
            CHECK(es->queue_count == want); /* the fixture prg holds two visible songs */
            for (i = 0; i < es->queue_count; i++) {
                const char* k = es->queue_text + es->queue[i].path_offset;
                char src[32];
                const char* c = strchr(k, ':');

                CHECK(strncmp(k, "hippo:", 6) != 0 && strstr(k, ".prg") == NULL);
                if (c != NULL && (size_t)(c - k) < sizeof src) {
                    memcpy(src, k, (size_t)(c - k));
                    src[c - k] = '\0';
                    /* a source key of a song source (hvsc:...) or a plain URL (http:...): both open through a replayer */
                    playable += (sel_source_find(src) != NULL && (sel_source_find(src)->flags & SEL_SOURCE_PLAYLISTS_ONLY) == 0u) ||
                                strncmp(c, "://", 3) == 0;
                }
                printf("hippo_row: queue %u %s\n", (unsigned)i, k);
            }
            CHECK(playable == es->queue_count);
            CHECK(log_count(logp, ".prg") == prg0 + 1u); /* fetched once, by the OPEN */
        }
        sel_engine_destroy(e);
        sel_library_close(lib);
        if (g_fail != 0) return 1;
        printf("hippo_lazy_open_ok\n");
        return 0;
    }

    if (argc > 3 && strcmp(argv[3], "page") == 0) {
        /* I1266: the middle-column page (COLLECTION_OPEN, kind playlist) fills an unfetched list itself and lists every song. */
        sel_message m;
        char line[96];
        const sel_collection_page* pg;
        uint32_t reloads;

        snprintf(line, sizeof line, "COLLECTION_OPEN %u \"%u\"", (unsigned)SEL_LIB_ITEM_PLAYLIST, (unsigned)id);
        CHECK(sel_codec_decode(line, SEL_MSG_CMD, &m, pool, sizeof pool) == SEL_CODEC_OK);
        base = reads_now(e);
        sel_engine_send(e, &m);
        sel_engine_pump_reads(e, sink, NULL, 60000u);
        settle(e);
        pg = sel_engine_state(e)->collection;
        CHECK(pg != NULL && pg->kind == (uint32_t)SEL_LIB_ITEM_PLAYLIST && pg->songs > 0u);
        CHECK(log_count(logp, ".prg") == prg0 + 1u);
        CHECK(sel_library_playlist_keys(lib, id, keys, sizeof keys, &n) == SEL_FOLDER_OK && n == (pg != NULL ? pg->songs : 0u));
        CHECK(n == 2u); /* I1266e: the fixture prg holds two visible songs, each its own entry */
        reloads = reads_now(e);
        CHECK(reloads >= base + 2u); /* the page read and the folder reload it posted */
        printf("hippo_lazy_open: page songs %u keys %u\n", (unsigned)(pg != NULL ? pg->songs : 0u), (unsigned)n);
        sel_engine_destroy(e);
        sel_library_close(lib);
        if (g_fail != 0) return 1;
        printf("hippo_lazy_open_ok\n");
        return 0;
    }

    /* 1+2. The posted read fills the list on its worker thread: one prg request, then the pump reloads the folder rows. */
    base = reads_now(e);
    CHECK(sel_engine_playlist_keys_post(e, id, sizeof keys) == 1);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (!taken && ms_since(&t0) < 15000) {
        pump1(e);
        taken = (uint32_t)sel_engine_playlist_keys_take(e, &got_id, keys, sizeof keys, &n, &ok);
        if (!taken) usleep(2000);
    }
    CHECK(taken == 1u && got_id == id && ok == 1 && n == 2u); /* I1266e: one entry per song, not the whole prg as one key */
    CHECK(log_count(logp, ".prg") == prg0 + 1u);
    CHECK(pump_reads(e, base, 1) >= 1u); /* I1058e: the take posted a folders reload */
    if (g_snap) {
        sel_engine_stats es;
        sel_engine_stats_get(e, &es);
        CHECK(es.playlist_reloads == 1u); /* I1082e sentinel: the reload was posted by the pump, not by the taking thread */
    }

    /* 3. Already filled: no new request, no reload. */
    settle(e);
    base = reads_now(e);
    CHECK(sel_engine_playlist_keys_post(e, id, sizeof keys) == 1);
    taken = 0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (!taken && ms_since(&t0) < 15000) {
        pump1(e);
        taken = (uint32_t)sel_engine_playlist_keys_take(e, &got_id, keys, sizeof keys, &n, &ok);
        if (!taken) usleep(2000);
    }
    CHECK(taken == 1u && ok == 1 && n > 0u);
    CHECK(log_count(logp, ".prg") == prg0 + 1u);
    pump1(e);
    CHECK(reads_now(e) == base);

    printf("hippo_lazy_open: playlist %u keys %u prg requests %u\n", (unsigned)id, (unsigned)n, log_count(logp, ".prg") - prg0);
    sel_engine_destroy(e);
    sel_library_close(lib);
    if (g_fail != 0) return 1;
    printf("hippo_lazy_open_ok\n");
    return 0;
}
