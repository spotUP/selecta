/* I790 (design doc 2026-10-22-architecture-design.md section 9b "Source page drill"): the source page through the engine's real command path.
 * COLLECTION_OPEN of the modland-like source (60 000 songs) must build the drill's first level (Formats, Platforms, Artists, New, not songs),
 * and every deeper level (key with a drill path) stays under SEL_DRILL_WINDOW rows. sel_engine_stats.drill_rows is the sentinel that the
 * library drill emitted the rows; with coll_build_page back on the whole-source SONGS query the page holds 60 000 songs and this fails. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include <selecta/registry.h>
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

#define ROWS 60000

static int g_fail;

static int podcast_url(const sel_host* host, const char* path, char* out, size_t n) {
    (void)host;
    snprintf(out, n, "http://example.invalid/%s", path);
    return 1;
}

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static void quiet(void* ctx, const sel_message* evt) {
    (void)ctx;
    (void)evt;
}

static const sel_collection_page* open_page(sel_engine* e, const char* key) {
    static char pool[512];
    char line[400];

    snprintf(line, sizeof line, "COLLECTION_OPEN %u \"%s\"", (unsigned)SEL_LIB_ITEM_SOURCE, key);
    CHECK(sel_engine_send_line(e, line, pool, sizeof pool) == 0);
    (void)sel_engine_pump(e, quiet, NULL);
    { /* I910: the page is built by a posted read; pump until it lands (bounded, 5 s) */
        int i;
        for (i = 0; i < 5000 && sel_engine_reads_pending(e); i++) {
            usleep(1000);
            (void)sel_engine_pump(e, quiet, NULL);
        }
    }
    return sel_engine_state(e)->collection;
}

/* The first column of row i of a group page ("name\0count\0size\0" triples). */
static const char* group_name(const sel_collection_page* pg, uint32_t i) {
    const char* r = pg->rows;
    while (i-- > 0u) r += strlen(r) + 1u, r += strlen(r) + 1u, r += strlen(r) + 1u;
    return r;
}

/* The second column of row i of a group page. */
static const char* group_count(const sel_collection_page* pg, uint32_t i) {
    const char* r = group_name(pg, i);
    return r + strlen(r) + 1u;
}

int main(void) {
    const sel_host* host = sel_host_default();
    char dir[] = "/tmp/selecta_srcdrill_XXXXXX";
    char db[256], sql[900], key[200];
    sel_engine_config cfg;
    sel_engine* e;
    sel_library* lib;
    sel_engine_stats st;
    const sel_collection_page* pg;
    uint32_t before;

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
    db_enter(lib);
    sqlite3_exec(lib->db, "DROP TRIGGER songs_ai;", NULL, NULL, NULL);
    snprintf(sql, sizeof sql,
             "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < %d)"
             " INSERT INTO songs(key, source, path, name, artist, album, format, added)"
             " SELECT 'modland:' || i, 'modland', '/m/' || i || CASE i %% 3 WHEN 0 THEN '.mod' WHEN 1 THEN '.xm' ELSE '.it' END, 'Song ' || i, 'Artist ' || (i %% 5000), '',"
             " CASE i %% 3 WHEN 0 THEN 'Protracker' WHEN 1 THEN 'Fasttracker 2' ELSE 'Impulsetracker' END, 1 FROM n;",
             ROWS);
    CHECK(sqlite3_exec(lib->db, sql, NULL, NULL, NULL) == SQLITE_OK);
    CHECK(sqlite3_exec(lib->db, "INSERT INTO songs(key, source, path, name, artist, album, format, added) VALUES('noart:1', 'noart', '/n/1.mod', 'S', '', '', 'Protracker', 1);", NULL, NULL, NULL) == SQLITE_OK);
    CHECK(sqlite3_exec(lib->db, "INSERT INTO source_new(source, day, n) VALUES('modland', 20000, 12);", NULL, NULL, NULL) == SQLITE_OK);
    db_leave(lib);

    /* First level: the drill, not the songs. */
    pg = open_page(e, "modland");
    CHECK(pg != NULL && pg->kind == SEL_LIB_ITEM_SOURCE);
    CHECK(pg->drill == SEL_DRILL_PAGE_ROOT);
    CHECK(pg->songs == 5u); /* I1521a: Letters joins whenever the source has artists; no years, groups, albums or chips here */
    CHECK(pg != NULL && strcmp(group_name(pg, 0), "formats") == 0 && strcmp(group_name(pg, 1), "platforms") == 0 &&
          strcmp(group_name(pg, 2), "artists") == 0 && strcmp(group_name(pg, 3), "new") == 0 && strcmp(group_name(pg, 4), "letters") == 0);
    CHECK(strcmp(group_count(pg, 2), "5000") == 0); /* I1244: the Artists value is the distinct artist count, not blank */
    sel_engine_stats_get(e, &st);
    CHECK(st.drill_rows > 0u); /* sentinel: the library drill ran for this page */
    CHECK(pg->songs < ROWS && pg->drill_rows <= 3u * SEL_DRILL_WINDOW);

    { /* HVSCFILTER-D4F7: a source of one platform (noart: Protracker only, like HVSC's C64) has no Platforms row; modland has two */
        uint32_t r;
        pg = open_page(e, "noart");
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_ROOT && pg->songs >= 1u && strcmp(group_name(pg, 0), "formats") == 0);
        for (r = 0; pg != NULL && r < pg->songs; r++) CHECK(strcmp(group_name(pg, r), "platforms") != 0);
    }

    /* Deeper levels stay inside the window; each reads through the drill (sentinel moves). */
    snprintf(key, sizeof key, "modland\x1f" "format\x1f" "Protracker");
    sel_engine_stats_get(e, &st); /* the noart page above also read drill rows */
    before = st.drill_rows;
    pg = open_page(e, key);
    CHECK(pg->drill == SEL_DRILL_PAGE_GROUPS && pg->songs == SEL_DRILL_WINDOW); /* 1667 artists in the format, 200 in the window */
    sel_engine_stats_get(e, &st);
    CHECK(st.drill_rows == before + SEL_DRILL_WINDOW);

    snprintf(key, sizeof key, "modland\x1f" "artists");
    pg = open_page(e, key);
    CHECK(pg->drill == SEL_DRILL_PAGE_GROUPS && pg->songs == SEL_DRILL_WINDOW);
    /* 8C4F: the open Artists page follows library writes. A follow rebuild whose drill query fails (here: the songs table is gone, in the app
     * the library is busy mid-sync) keeps the published page; it must not publish 0 rows that empty the listing a few seconds after open. */
    {
        static char pool[512];
        uint32_t serial = pg->serial, songs = pg->songs;
        int i;
        db_enter(lib); /* the posted top composers read may be on the worker: SQLite is single-threaded */
        CHECK(sqlite3_exec(lib->db, "ALTER TABLE songs RENAME TO songs_8c4f;", NULL, NULL, NULL) == SQLITE_OK);
        db_leave(lib);
        CHECK(sel_engine_send_line(e, "PLAYLIST_CREATE \"Follow 8C4F\"", pool, sizeof pool) == 0);
        for (i = 0; i < 5000; i++) { /* the write lands, the follow read posts and runs (bounded, 5 s) */
            usleep(1000);
            (void)sel_engine_pump(e, quiet, NULL);
            if (i > 200 && !sel_engine_reads_pending(e)) break;
        }
        pg = sel_engine_state(e)->collection;
        CHECK(pg != NULL && pg->serial == serial && pg->songs == songs && pg->drill == SEL_DRILL_PAGE_GROUPS);
        db_enter(lib); /* the posted top composers read may be on the worker: SQLite is single-threaded */
        CHECK(sqlite3_exec(lib->db, "ALTER TABLE songs_8c4f RENAME TO songs;", NULL, NULL, NULL) == SQLITE_OK);
        db_leave(lib);
    }
    snprintf(key, sizeof key, "modland\x1f" "artists\x1e" "200");
    pg = open_page(e, key);
    CHECK(pg->songs == SEL_DRILL_WINDOW); /* the next window */

    snprintf(key, sizeof key, "modland\x1f" "artist\x1f" "Artist 7");
    pg = open_page(e, key);
    CHECK(pg->drill == SEL_DRILL_PAGE_SONGS && pg->songs == ROWS / 5000);

    snprintf(key, sizeof key, "modland\x1f" "platforms");
    pg = open_page(e, key);
    CHECK(pg->drill == SEL_DRILL_PAGE_GROUPS && pg->songs >= 1u && pg->songs <= SEL_DRILL_WINDOW);

    snprintf(key, sizeof key, "modland\x1f" "new");
    pg = open_page(e, key);
    CHECK(pg->drill == SEL_DRILL_PAGE_GROUPS && pg->songs == 1u && strcmp(group_name(pg, 0), "20000") == 0);

    /* I1380, I1381: a stream source (podcasts) has no formats, platforms or artists facets: its page is the plain song list. The rows carry
     * 617 distinct format strings (the podcast plugin stores the episode date there), which made the facet root run 617 sample queries. */
    {
        static const sel_source podcast = {.id = "podcast", .name = "Podcasts", .flags = SEL_SOURCE_STREAMS | SEL_SOURCE_SHOWS, .play_url = podcast_url};
        static const sel_source station = {.id = "station", .name = "Stations", .flags = SEL_SOURCE_STREAMS, .play_url = podcast_url};
        struct timespec t0, t1;
        (void)sel_source_register(&podcast); /* the built-in podcast plugin may hold the id already: either way it must list shows */
        CHECK(sel_source_find("podcast") != NULL && (sel_source_find("podcast")->flags & SEL_SOURCE_SHOWS) != 0u);
        db_enter(lib);
        CHECK(sqlite3_exec(lib->db,
                           "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 617)"
                           " INSERT INTO songs(key, source, path, name, artist, album, format, added)"
                           " SELECT 'podcast:' || i, 'podcast', 'ep' || i, 'Episode ' || i, 'Show ' || (i % 7), '', 'Podcast - day ' || i, 1 FROM n;",
                           NULL, NULL, NULL) == SQLITE_OK);
        db_leave(lib);
        clock_gettime(CLOCK_MONOTONIC, &t0);
        pg = open_page(e, "podcast");
        clock_gettime(CLOCK_MONOTONIC, &t1);
        printf("podcast page open: %.1f ms\n", (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6);
        CHECK(pg != NULL && pg->kind == SEL_LIB_ITEM_SOURCE);
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_GROUPS); /* no facet tiles: the list of shows */
        CHECK(pg != NULL && pg->songs == 7u);                    /* 7 shows (artist groups), not 617 episodes */
        pg = open_page(e, "podcast\x1f" "artist\x1f" "Show 3"); /* I1398: a clicked show lists its episodes, not the show list again */
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_SONGS && pg->songs > 0u);
        CHECK(sel_source_register(&station) == 1);
        db_enter(lib);
        CHECK(sqlite3_exec(lib->db,
                           "INSERT INTO songs(key, source, path, name, artist, album, format, added)"
                           " VALUES('station:a','station','a','Station A','DE - rock','','Radio - MP3',1),"
                           "('station:b','station','b','Station B','FR - pop','','Radio - MP3',1);",
                           NULL, NULL, NULL) == SQLITE_OK);
        db_leave(lib);
        pg = open_page(e, "station");
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_NONE && pg->songs == 2u); /* other stream sources: the plain song list */
        pg = open_page(e, "modland");
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_ROOT && pg->songs == 5u); /* a module archive keeps its categories */
    }

    /* RADIO-UNDER-SOURCE-8C4F (Johan 2026-12-05 "Both places"): Modules.pl > Radio lists the station of the shared I1397 table, keyed by the
     * same URL the Radios list holds; a source with no station (modland above: 5 rows) gets no Radio row. No network: nothing plays. */
    {
        uint32_t id = 0u, count = 0u, r, found = 0u;
        char keys[2048];
        db_enter(lib);
        CHECK(sqlite3_exec(lib->db,
                           "INSERT INTO songs(key, source, path, name, artist, album, format, added)"
                           " VALUES('modulespl:a.mod','modulespl','a.mod','A','Someone','','Protracker',1);",
                           NULL, NULL, NULL) == SQLITE_OK);
        db_leave(lib);
        pg = open_page(e, "modulespl");
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_ROOT);
        for (r = 0u; pg != NULL && r < pg->songs; r++) {
            if (strcmp(group_name(pg, r), "radio") == 0) found = r + 1u;
        }
        CHECK(found != 0u && strcmp(group_count(pg, found - 1u), "1") == 0);
        pg = open_page(e, "modulespl\x1f" "radio");
        CHECK(pg != NULL && pg->drill == SEL_DRILL_PAGE_SONGS && pg->songs == 1u);
        CHECK(sel_library_radios_seed(lib) == SEL_FOLDER_OK);
        CHECK(sel_library_playlist_named(lib, "Radios", &id) == 1);
        CHECK(sel_library_playlist_keys(lib, id, keys, sizeof keys, &count) == SEL_FOLDER_OK && count >= 1u);
        CHECK(pg != NULL && pg->rows != NULL && strstr(keys, pg->rows) != NULL && strncmp(pg->rows, "http://radio.modules.pl", 23) == 0);
    }

    /* Recents keeps the source id, not the drill path. */
    {
        sqlite3_stmt* q = NULL;
        int rows = -1, ok = 0;
        db_enter(lib);
        if (sqlite3_prepare_v2(lib->db, "SELECT count(*), sum(id = 'modland') FROM opened WHERE kind = 7 AND id LIKE 'modland%';", -1, &q, NULL) == SQLITE_OK &&
            sqlite3_step(q) == SQLITE_ROW) {
            rows = sqlite3_column_int(q, 0);
            ok = sqlite3_column_int(q, 1);
        }
        sqlite3_finalize(q);
        db_leave(lib);
        CHECK(rows == 1 && ok == 1);
    }
    {
        const sel_collection_page* none = open_page(e, "noart");
        CHECK(none != NULL && none->drill == SEL_DRILL_PAGE_ROOT && strcmp(group_count(none, 2), "0") == 0); /* no artist: "0", not blank */
    }

    /* 8C4F: an open taken while a follow read waits for the read slot is still an open: it publishes its page. As a follow it was dropped
     * when the page equals the published one (here an album with no songs, opened twice), and the UI waited for a page that never came.
     * Order: the playlist write commits unseen; one pump takes the slow source root open (read in flight) and then sees the write, so the
     * follow waits; the album open lands on top of that waiting follow. The root page is never published: it is no longer the open one. */
    {
        static char pool_a[512], pool_b[512], pool_c[512];
        char line[400];
        uint32_t serial;
        int i;
        snprintf(line, sizeof line, "COLLECTION_OPEN %u \"Follow Album 8C4F\" 1", (unsigned)SEL_LIB_ITEM_ALBUM);
        CHECK(sel_engine_send_line(e, line, pool_a, sizeof pool_a) == 0);
        for (i = 0; i < 5000; i++) { /* the page lands and earlier writes settle (bounded, 5 s) */
            usleep(1000);
            (void)sel_engine_pump(e, quiet, NULL);
            if (i > 200 && !sel_engine_reads_pending(e)) break;
        }
        pg = sel_engine_state(e)->collection;
        CHECK(pg != NULL && pg->kind == SEL_LIB_ITEM_ALBUM && strcmp(pg->key, "Follow Album 8C4F") == 0 && pg->songs == 0u);
        serial = pg != NULL ? pg->serial : 0u;
        CHECK(sel_engine_send_line(e, "PLAYLIST_CREATE \"Follow 8C4F b\"", pool_b, sizeof pool_b) == 0);
        (void)sel_engine_pump(e, quiet, NULL);
        usleep(300000); /* the write commits; no pump, so the engine has not followed it yet */
        snprintf(line, sizeof line, "COLLECTION_OPEN %u \"modland\" 1", (unsigned)SEL_LIB_ITEM_SOURCE);
        CHECK(sel_engine_send_line(e, line, pool_c, sizeof pool_c) == 0);
        (void)sel_engine_pump(e, quiet, NULL);
        snprintf(line, sizeof line, "COLLECTION_OPEN %u \"Follow Album 8C4F\" 1", (unsigned)SEL_LIB_ITEM_ALBUM);
        CHECK(sel_engine_send_line(e, line, pool_a, sizeof pool_a) == 0);
        for (i = 0; i < 5000; i++) {
            usleep(1000);
            (void)sel_engine_pump(e, quiet, NULL);
            if (i > 200 && !sel_engine_reads_pending(e)) break;
        }
        pg = sel_engine_state(e)->collection;
        CHECK(pg != NULL && pg->kind == SEL_LIB_ITEM_ALBUM && strcmp(pg->key, "Follow Album 8C4F") == 0);
        CHECK(pg != NULL && pg->serial > serial); /* the second open published; a dropped follow leaves the serial where it was */
    }

    /* I935: an open taken while the collection read is in flight waits for the next post; quit right after must still write its Recents
     * touch. The source root read over 60 000 songs is in flight when the album open is taken in the same pump. */
    {
        static char pool_a[512], pool_b[512];
        char line[400];
        snprintf(line, sizeof line, "COLLECTION_OPEN %u \"modland\"", (unsigned)SEL_LIB_ITEM_SOURCE);
        CHECK(sel_engine_send_line(e, line, pool_a, sizeof pool_a) == 0);
        snprintf(line, sizeof line, "COLLECTION_OPEN %u \"Quit Album\"", (unsigned)SEL_LIB_ITEM_ALBUM);
        CHECK(sel_engine_send_line(e, line, pool_b, sizeof pool_b) == 0);
        (void)sel_engine_pump(e, quiet, NULL);
    }
    sel_engine_destroy(e);
    {
        sqlite3_stmt* q = NULL;
        int rows = -1;
        db_enter(lib);
        if (sqlite3_prepare_v2(lib->db, "SELECT count(*) FROM opened WHERE kind = 4 AND id = 'Quit Album';", -1, &q, NULL) == SQLITE_OK &&
            sqlite3_step(q) == SQLITE_ROW) {
            rows = sqlite3_column_int(q, 0);
        }
        sqlite3_finalize(q);
        db_leave(lib);
        CHECK(rows == 1);
    }
    sel_library_close(lib);
    snprintf(sql, sizeof sql, "rm -rf %s", dir);
    if (system(sql) != 0) g_fail++;
    if (g_fail == 0) puts("source_drill_engine_ok");
    return g_fail != 0;
}
