/* I678a: the Your Library item list (design 2026-10-29-desktop-library-architecture.md section 2), driven through the engine
 * entry sel_engine_library_items. library_items_calls in sel_engine_stats is the sentinel that the call reached the library.
 * Fixture: P playlists, A albums, R artists, C composers (with the Unknown group), S non-local sources. With no chip the list
 * holds 3 pinned rows + P + A + R + C + S; a kind mask keeps only its kinds; a window pages with the whole total. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include <selecta/registry.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#include "../../src/core/count.h"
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

static void sql(sel_library* lib, const char* text) {
    char* err = NULL;
    int rc;

    db_enter(lib);
    rc = sqlite3_exec(lib->db, text, NULL, NULL, &err);
    db_leave(lib);
    if (rc != SQLITE_OK) {
        printf("FAIL sql: %s (%s)\n", text, err != NULL ? err : "?");
        g_fail++;
    }
}

static int64_t scalar(sel_library* lib, const char* text) {
    sqlite3_stmt* st = NULL;
    int64_t v = -1;

    db_enter(lib);
    if (sqlite3_prepare_v2(lib->db, text, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    db_leave(lib);
    return v;
}

static const sel_engine_library_item* find(const sel_engine_library_item* rows, uint32_t n, uint32_t kind, const char* name) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (rows[i].kind == kind && strcmp(rows[i].name, name) == 0) return &rows[i];
    }
    return NULL;
}

static void quiet(void* ctx, const sel_message* evt) {
    (void)ctx;
    (void)evt;
}

static uint32_t calls(sel_engine* e) {
    sel_engine_stats s;

    sel_engine_stats_get(e, &s);
    return s.library_items_calls;
}

/* I787d: library_items_calls is bumped by the job thread and by UI-thread sync calls at once; a plain increment loses counts. */
enum { RACE_THREADS = 4, RACE_CALLS = 1500 };

/* The counter macro itself under maximal contention: 4 threads x 400000 bumps of one word. A plain `+=` loses counts
 * (the library call path above has a window of a few instructions, too narrow to show it reliably). */
enum { HAMMER_THREADS = 4, HAMMER_BUMPS = 400000 };
static uint32_t g_hammer;

static void* hammer(void* arg) {
    uint32_t i;
    (void)arg;
    for (i = 0; i < HAMMER_BUMPS; i++) {
        SEL_COUNT_ADD(&g_hammer, 1u);
    }
    return NULL;
}

static void* race_caller(void* arg) {
    sel_engine_library_item row[1];
    uint32_t i, total;

    for (i = 0; i < RACE_CALLS; i++) {
        (void)sel_engine_library_items((sel_engine*)arg, SEL_LIB_ITEM_ALL, 0, row, 1u, &total);
    }
    return NULL;
}

int main(void) {
    const sel_host* host = sel_host_default();
    char dir[] = "/tmp/selecta_libitems_XXXXXX";
    char db[256];
    static sel_engine_library_item all[64], part[8];
    sel_engine_config cfg;
    sel_engine* e;
    sel_library* lib;
    uint32_t n, total = 0, p, a, r, c, s, w, before, i;
    const sel_engine_library_item* it;

    if (mkdtemp(dir) == NULL) return 2;
    snprintf(db, sizeof db, "%s/lib.db", dir);
    CHECK(sel_registry_init(host) > 0);
    lib = sel_library_open(host, sel_machine_probe(host), 0, db);
    CHECK(lib != NULL);
    memset(&cfg, 0, sizeof cfg);
    cfg.library = lib;
    cfg.registry_count = sel_registry_count;
    cfg.registry_get = sel_registry_get;
    e = sel_engine_create(host, &cfg);
    CHECK(e != NULL);

    sql(lib,
        "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES"
        "('local:a.mod','local','a.mod','a','Ann','Alb1',100),('local:b.mod','local','b.mod','b','Ann','Alb1',200),"
        "('local:c.mod','local','c.mod','c','Bob','Alb2',300),('modland:d.mod','modland','d.mod','d','Bob',NULL,400);"
        "INSERT INTO albums(name, artist) VALUES('Alb3','Cy');" /* Alb1 and Alb2 come from the songs (I687) */
        "INSERT INTO song_composers(song_key, canon, display) VALUES('local:a.mod','x','X'),('local:b.mod','x','X'),"
        "('local:c.mod','y','Y');"
        "INSERT INTO playlists(name) VALUES('Mix'),('Chill');"
        "INSERT INTO playlist_entries(playlist_id, pos, key) VALUES(1,0,'local:a.mod'),(1,1,'local:b.mod');"
        "INSERT INTO ratings(key, rating, synced) VALUES('local:a.mod',5,1);"
        "INSERT INTO history(key, played_at) VALUES('local:a.mod',500),('local:c.mod',700),('local:a.mod',600);");

    /* Counts of each kind, measured from the tables that produce them. */
    p = (uint32_t)scalar(lib, "SELECT COUNT(*) FROM playlists");
    a = (uint32_t)scalar(lib, "SELECT COUNT(*) FROM albums");
    r = (uint32_t)scalar(lib, "SELECT COUNT(*) FROM (SELECT artist FROM songs WHERE artist<>'' UNION SELECT artist FROM albums WHERE artist<>'')");
    c = (uint32_t)scalar(lib, "SELECT COUNT(*) FROM composers") + (uint32_t)scalar(lib, "SELECT COUNT(*) FROM composer_unknown WHERE n>0");
    /* I678m: every registered source but local lists, a source with 0 songs too; the fixture's songs are all registered. */
    sel_source_register_builtin();
    s = 0;
    for (i = 0; i < sel_source_count(); i++) {
        const sel_source* rs = sel_source_get(i);
        /* I1058: hippo is a Playlists group, not a Sources row (SOURCES skips it, so does the item list) */
        if (rs != NULL && strcmp(rs->id, "local") != 0 && (rs->flags & SEL_SOURCE_PLAYLISTS_ONLY) == 0u) s++;
    }
    CHECK(p == 2u && a == 3u && r == 3u && c == 3u && s >= 1u); /* the fixture itself: modland at least */
    CHECK(scalar(lib, "SELECT COUNT(*) FROM source_songs WHERE source<>'local' AND n>0") == 1); /* only modland has songs */
    w = 3u + p + a + r + c + s;

    /* No chip: the whole list. */
    before = calls(e);
    n = sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, all, 64u, &total);
    CHECK(calls(e) == before + 1u); /* sentinel: the engine wrapper reached the library */
    CHECK(total == w);
    CHECK(n == total);
    CHECK(all[0].kind == SEL_LIB_ITEM_LIKED && all[1].kind == SEL_LIB_ITEM_RECENT && all[2].kind == SEL_LIB_ITEM_LOCAL);
    CHECK(all[0].pinned && all[1].pinned && all[2].pinned && !all[3].pinned);
    /* grouped by kind, pinned first; the bulk kinds (albums, artists, composers) after the fixed-size ones (items.c ccd8033fc) */
#define BULK(k) ((k) >= SEL_LIB_ITEM_ALBUM && (k) <= SEL_LIB_ITEM_COMPOSER)
#define ORD(k) ((k) == SEL_LIB_ITEM_COMPOSER ? SEL_LIB_ITEM_ARTIST : (k)) /* I1395: artists and composers sort as one block */
    for (i = 1; i < n; i++)
        CHECK(BULK(all[i - 1].kind) < BULK(all[i].kind) || (BULK(all[i - 1].kind) == BULK(all[i].kind) && ORD(all[i - 1].kind) <= ORD(all[i].kind)));
#undef ORD
#undef BULK

    it = find(all, n, SEL_LIB_ITEM_LIKED, "Top Rated");
    CHECK(it != NULL && it->songs == 1u && it->last_played == 0u);
    it = find(all, n, SEL_LIB_ITEM_RECENT, "Recently Played");
    CHECK(it != NULL && it->songs == 2u && it->last_played == 700u); /* distinct songs, newest play */
    it = find(all, n, SEL_LIB_ITEM_LOCAL, "Local Files");
    CHECK(it != NULL && it->songs == 3u);
    it = find(all, n, SEL_LIB_ITEM_PLAYLIST, "Mix");
    CHECK(it != NULL && it->id == 1u && it->songs == 2u && strcmp(it->sub, "You") == 0 && it->last_played == 600u);
    it = find(all, n, SEL_LIB_ITEM_PLAYLIST, "Chill");
    CHECK(it != NULL && it->songs == 0u); /* an empty playlist still lists */
    it = find(all, n, SEL_LIB_ITEM_ALBUM, "Alb1");
    CHECK(it != NULL && it->songs == 2u && strcmp(it->sub, "Ann") == 0 && it->added == 200u && it->last_played == 600u &&
          it->art_id == (uint32_t)scalar(lib, "SELECT id FROM albums WHERE name='Alb1'"));
    it = find(all, n, SEL_LIB_ITEM_ALBUM, "Alb3");
    CHECK(it != NULL && it->songs == 0u);
    it = find(all, n, SEL_LIB_ITEM_ARTIST, "Ann");
    CHECK(it != NULL && it->songs == 2u);
    it = find(all, n, SEL_LIB_ITEM_ARTIST, "Cy");
    CHECK(it != NULL && it->songs == 0u); /* an album artist without songs */
    it = find(all, n, SEL_LIB_ITEM_COMPOSER, "X");
    CHECK(it != NULL && it->songs == 2u && strcmp(it->key, "x") == 0);
    it = find(all, n, SEL_LIB_ITEM_COMPOSER, "Unknown composer");
    CHECK(it != NULL && it->songs == 1u);
    it = NULL;
    for (i = 0; i < n; i++) {
        if (all[i].kind == SEL_LIB_ITEM_SOURCE) it = &all[i];
    }
    CHECK(it != NULL && it->name[0] != '\0'); /* name = registry display name */
    it = NULL;
    for (i = 0; i < n; i++) {
        if (all[i].kind == SEL_LIB_ITEM_SOURCE && strcmp(all[i].key, "modland") == 0) it = &all[i];
    }
    CHECK(it != NULL && it->songs == 1u);
    CHECK(find(all, n, SEL_LIB_ITEM_SOURCE, "hippo") == NULL); /* I1058: a playlists-only source never lists as a Your Library source */
    CHECK(find(all, n, SEL_LIB_ITEM_SOURCE, "local") == NULL); /* Local Files is the pinned row */

    /* Kind masks. */
    n = sel_engine_library_items(e, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 0, all, 64u, &total);
    CHECK(n == a && total == a);
    for (i = 0; i < n; i++) CHECK(all[i].kind == SEL_LIB_ITEM_ALBUM);
    n = sel_engine_library_items(e, SEL_LIB_ITEM_PINNED_MASK, 0, all, 64u, &total);
    CHECK(n == 3u && total == 3u);
    n = sel_engine_library_items(e, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER), 0, all, 64u, &total);
    CHECK(n == p + c && total == p + c);
    CHECK(sel_engine_library_items(e, 0u, 0, all, 64u, &total) == 0u && total == 0u); /* an empty mask names nothing */

    /* Paging: a window of 4 rows from row w-3 returns the last 3 of the full list, with the whole total. */
    n = sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, all, 64u, &total);
    CHECK(n == w);
    n = sel_engine_library_items(e, SEL_LIB_ITEM_ALL, w - 3u, part, 4u, &total);
    CHECK(n == 3u && total == w);
    CHECK(strcmp(part[0].name, all[w - 3u].name) == 0 && part[0].kind == all[w - 3u].kind);
    CHECK(strcmp(part[2].name, all[w - 1u].name) == 0);
    n = sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, part, 5u, &total);
    CHECK(n == 5u && total == w); /* the window is capped, the total is not */

    /* I678c: LIBRARY_TOUCH through the protocol line writes the opened table; Recents data and Creator per kind come back with the rows. */
    {
        char pool[256], line[128];
        sel_engine_stats st;
        const sel_engine_library_item* alb;

        sel_engine_stats_get(e, &st);
        CHECK(st.lib_touch_calls == 0u);
        CHECK(sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, all, 64u, &total) == w);
        for (i = 0; i < w; i++) CHECK(all[i].opened == 0u); /* nothing opened yet */
        alb = find(all, w, SEL_LIB_ITEM_ALBUM, "Alb2");
        CHECK(alb != NULL && strcmp(alb->creator, "Bob") == 0); /* an album's creator is its artist */
        it = find(all, w, SEL_LIB_ITEM_ARTIST, "Cy");
        CHECK(it != NULL && strcmp(it->creator, "Cy") == 0); /* an artist is their own creator */
        it = find(all, w, SEL_LIB_ITEM_PLAYLIST, "Mix");
        CHECK(it != NULL && strcmp(it->creator, "You") == 0);
        snprintf(line, sizeof line, "LIBRARY_TOUCH %u \"%s\"", (unsigned)SEL_LIB_ITEM_ALBUM, alb->key);
        CHECK(sel_engine_send_line(e, line, pool, sizeof pool) == 0);
        /* LIBRARY_TOUCH is a queued write (I951): pump until the write queue reports it done, never read sqlite meanwhile. */
        {
            sel_engine_stats w0 = st;
            unsigned spins;
            for (spins = 0; spins < 2500u; spins++) {
                (void)sel_engine_pump(e, quiet, NULL);
                sel_engine_stats_get(e, &st);
                if (st.lib_writes_done > w0.lib_writes_done) break;
                usleep(2000);
            }
            CHECK(st.lib_writes_done == w0.lib_writes_done + 1u); /* the touch went through the write queue */
        }
        CHECK(st.lib_touch_calls == 1u); /* sentinel: the engine command ran and wrote */
        CHECK(sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, all, 64u, &total) == w);
        alb = find(all, w, SEL_LIB_ITEM_ALBUM, "Alb2");
        CHECK(alb != NULL && alb->opened > 1000000u); /* stamped with the clock */
        it = find(all, w, SEL_LIB_ITEM_ALBUM, "Alb1");
        CHECK(it != NULL && it->opened == 0u && it->last_played == 600u); /* only the touched item moved */
        /* An artist key is its name, a composer key its canon; replacing keeps one row. */
        CHECK(sel_library_touch(lib, SEL_LIB_ITEM_ARTIST, "Cy", 900) == 0);
        CHECK(sel_library_touch(lib, SEL_LIB_ITEM_ARTIST, "Cy", 950) == 0);
        CHECK(sel_library_touch(lib, SEL_LIB_ITEM_COMPOSER, "y", 40) == 0);
        CHECK(scalar(lib, "SELECT COUNT(*) FROM opened") == 3);
        CHECK(sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, all, 64u, &total) == w);
        it = find(all, w, SEL_LIB_ITEM_ARTIST, "Cy");
        CHECK(it != NULL && it->opened == 950u);
        it = find(all, w, SEL_LIB_ITEM_COMPOSER, "Y");
        CHECK(it != NULL && it->opened == 40u);
    }

    {
        pthread_t th[RACE_THREADS];
        uint32_t base = calls(e), k;

        for (k = 0; k < RACE_THREADS; k++) CHECK(pthread_create(&th[k], NULL, race_caller, e) == 0);
        for (k = 0; k < RACE_THREADS; k++) pthread_join(th[k], NULL);
        CHECK(calls(e) - base == (uint32_t)RACE_THREADS * RACE_CALLS); /* I787d: no increment lost */
        for (k = 0; k < HAMMER_THREADS; k++) CHECK(pthread_create(&th[k], NULL, hammer, NULL) == 0);
        for (k = 0; k < HAMMER_THREADS; k++) pthread_join(th[k], NULL);
        CHECK(SEL_COUNT_GET(&g_hammer) == (uint32_t)HAMMER_THREADS * HAMMER_BUMPS); /* I787d: the macro is atomic */
    }

    /* I1395: one Artists list. A composer that shares an artist's name (any case) lists once, as the artist; a composer-only name
     * stays; artists and composers asked apart still list both. */
    sql(lib, "INSERT INTO song_composers(song_key, canon, display) VALUES('local:c.mod','ann','ann')");
    {
        uint32_t arts = SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER), named = 0u;
        n = sel_engine_library_items(e, arts, 0, all, 64u, &total);
        CHECK(n == r + c && total == r + c); /* 3 artists + 4 composers - the shared Ann */
        for (i = 0; i < n; i++) named += strcmp(all[i].name, "Ann") == 0 || strcmp(all[i].name, "ann") == 0;
        CHECK(named == 1u && find(all, n, SEL_LIB_ITEM_ARTIST, "Ann") != NULL);
        CHECK(find(all, n, SEL_LIB_ITEM_COMPOSER, "X") != NULL); /* a composer-only name is in the Artists list */
        n = sel_engine_library_items(e, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER), 0, all, 64u, &total);
        CHECK(n == c + 1u && find(all, n, SEL_LIB_ITEM_COMPOSER, "ann") != NULL); /* the Composers kind alone is not merged */
    }

    sel_engine_destroy(e);
    sel_library_close(lib);
    if (g_fail != 0) {
        printf("library_items_test: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("library_items_ok\n");
    return 0;
}
