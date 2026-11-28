/* I790: the source page drill (design doc 2026-10-22-architecture-design.md section 9b) on a 600k-song modland catalogue.
 * Drives sel_library_source_drill (the one entry the source page reads) for every level. Asserts: each level returns at most its
 * window (rows emitted, the sentinel), the first level is the format list (not songs), and every level query stays under 200 ms warm.
 * Sizes stay empty while songs.size is NULL (I801).
 * I1521a (design 2026-11-25-i1521-source-browse.md sections 3-5): the year, group, album, letter and chip levels, the facet
 * counts, an all-sources ("*a,b") level and sel_library_drill_random (the "play random from here" picks). */
#include "db.h"
#include "db_internal.h"
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ROWS 600000
#define BATCH 50000
#define WINDOW 100
#define MAX_MS 200.0

static int fails;
static uint32_t seen;
static char first[128];
static char first_size[32];
static const char* src = "modland";

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void sink(void* ctx, const char* const* f) {
    (void)ctx;
    if (seen++ == 0) {
        snprintf(first, sizeof first, "%s", f[0]);
        snprintf(first_size, sizeof first_size, "%s", f[2]);
    }
}

static double clock_ms(clockid_t id) {
    struct timespec t;

    clock_gettime(id, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

/* I1521a-DRILLCOL: field `field` (4 year, 5 group) of the song_briefs answer for drill song key `key`; "" when the read fails. */
static const char* brief_field(sel_library* lib, const char* key, int field, char* out, size_t cap) {
    char keys[160];
    size_t n = strlen(key);
    uint32_t done = 0;
    const char* p = out;
    int i;

    if (n + 2u > sizeof keys) return "";
    memcpy(keys, key, n + 1u);
    keys[n + 1u] = '\0';
    if (!sel_library_song_briefs(lib, keys, out, cap, &done) || done != 1u) return "";
    for (i = 0; i < field; i++) p += strlen(p) + 1u;
    return p;
}

/* Runs one level, asserts window and time; returns the rows emitted. */
static int level(sel_library* lib, const char* name, uint32_t lv, const char* a, const char* b, uint32_t skip) {
    double t0, c0, ms, cpu, cold;
    int n;
    char what[128];

    /* The budget is warm (design 2026-11-25-i1521-source-browse.md section 6: first page under 100 ms warm): a cold first read is
     * page-cache I/O (rb-browse4: formats 1359 ms cold, 91 ms warm; CLI on the same 600k rows 2.5 s real, 0.06 s user), so the
     * first call loads the pages and only the second is timed. A bad plan (a sort of every song) stays slow warm.
     * The budget is process CPU time (the query runs on the library thread): wall time under machine load swung 70 -> 239 ms
     * between two identical back-to-back calls of the same plan (rb-browse5, 3 fs-uae rigs + tsc busy) at ~55 ms of CPU. */
    t0 = clock_ms(CLOCK_MONOTONIC);
    sel_library_source_drill(lib, src, lv, a, b, skip, WINDOW, sink, NULL);
    cold = clock_ms(CLOCK_MONOTONIC) - t0;
    seen = 0;
    first[0] = '\0';
    t0 = clock_ms(CLOCK_MONOTONIC);
    c0 = clock_ms(CLOCK_PROCESS_CPUTIME_ID);
    n = sel_library_source_drill(lib, src, lv, a, b, skip, WINDOW, sink, NULL);
    cpu = clock_ms(CLOCK_PROCESS_CPUTIME_ID) - c0;
    ms = clock_ms(CLOCK_MONOTONIC) - t0;
    printf("level %-16s rows=%d  cpu %.1f ms, wall %.1f ms (cold %.1f)\n", name, n, cpu, ms, cold);
    snprintf(what, sizeof what, "%s: rows within the window (%d <= %d)", name, n, WINDOW);
    check(n >= 0 && n <= WINDOW && (uint32_t)n == seen, what);
    snprintf(what, sizeof what, "%s: under %.0f ms CPU (%.1f)", name, MAX_MS, cpu);
    check(cpu < MAX_MS, what);
    return n;
}

int main(int argc, char** argv) {
    const sel_host* host = sel_host_default();
    char path[512];
    sel_library* lib;
    char sql[900];
    int lo, n;
    char artist[64];
    char briefs[1024];
    static char indexes[16384], drops[4096];

    snprintf(path, sizeof path, "%s/library_source_drill.db", argc > 1 ? argv[1] : ".");
    remove(path);
    lib = sel_library_open(host, sel_machine_fake("a060"), 0, path);
    check(lib != NULL, "open the library");
    if (lib == NULL) return 1;
    sqlite3_exec(lib->db, "DROP TRIGGER songs_ai;", NULL, NULL, NULL);
    /* NIGHT-D4F7-DRILLHANG: the fill is a bulk load. 600k random-artist inserts into the songs indexes through the a060 tier's ~3 MB
     * page cache spilled and re-read index pages per row (still filling at 6 min, ctest timeout 600 s); with the indexes dropped the
     * inserts append, and CREATE INDEX afterwards sorts each index once (temp_store=FILE as schema.c's index builds: the default
     * in-memory sorter runs the 8 MB heap dry, SQLITE_NOMEM). The drill levels below run on the same indexes. */
    sqlite3_exec(lib->db, "PRAGMA synchronous=OFF;", NULL, NULL, NULL);
    {
        sqlite3_stmt* st = NULL;
        size_t used = 0, dused = 0;
        int w = 0, d = 0;

        sqlite3_prepare_v2(lib->db, "SELECT name, sql FROM sqlite_master WHERE type='index' AND tbl_name='songs' AND sql IS NOT NULL",
                           -1, &st, NULL);
        while (sqlite3_step(st) == SQLITE_ROW) {
            w = snprintf(indexes + used, sizeof indexes - used, "%s;", (const char*)sqlite3_column_text(st, 1));
            d = snprintf(drops + dused, sizeof drops - dused, "DROP INDEX \"%s\";", (const char*)sqlite3_column_text(st, 0));
            if (w <= 0 || (size_t)w >= sizeof indexes - used || d <= 0 || (size_t)d >= sizeof drops - dused) break;
            used += (size_t)w;
            dused += (size_t)d;
        }
        sqlite3_finalize(st);
        check(used > 0 && (size_t)w < sizeof indexes - used && (size_t)d < sizeof drops - dused, "the songs index SQL is saved whole");
        check(sqlite3_exec(lib->db, drops, NULL, NULL, NULL) == SQLITE_OK, "drop the songs indexes for the fill");
    }
    for (lo = 1; lo <= ROWS; lo += BATCH) {
        snprintf(sql, sizeof sql,
                 "WITH RECURSIVE n(i) AS (SELECT %d UNION ALL SELECT i + 1 FROM n WHERE i < %d)"
                 " INSERT INTO songs(key, source, path, name, artist, album, year, publisher, format, added)"
                 " SELECT 'modland:' || i, 'modland', '/m/' || i, 'Song ' || i, 'Artist ' || (i * 7919 %% 30011),"
                 " CASE WHEN i %% 13 = 0 THEN 'Album ' || (i %% 400) ELSE '' END, CASE WHEN i %% 3 = 0 THEN 1985 + (i / 3) %% 30 ELSE 0 END,"
                 " CASE WHEN i %% 5 = 0 THEN 'Group ' || (i %% 500) ELSE '' END,"
                 " CASE i %% 7 WHEN 0 THEN 'Protracker' WHEN 1 THEN 'Fasttracker 2' WHEN 2 THEN 'Impulsetracker'"
                 " ELSE 'format' || (i %% 60) END, 1 FROM n;",
                 lo, lo + BATCH - 1);
        check(sqlite3_exec(lib->db, sql, NULL, NULL, NULL) == SQLITE_OK, "fill");
    }
    {
        char* err = NULL;
        int rc;

        sqlite3_exec(lib->db, "PRAGMA temp_store=FILE", NULL, NULL, NULL);
        rc = sqlite3_exec(lib->db, indexes, NULL, NULL, &err);
        sqlite3_exec(lib->db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
        if (rc != SQLITE_OK) printf("recreate rc=%d: %s\n", rc, err ? err : "?");
        sqlite3_free(err);
        check(rc == SQLITE_OK, "recreate the songs indexes after the fill");
    }
    sqlite3_exec(lib->db, "INSERT INTO source_new(source, day, n) VALUES('modland', 20000, 12);", NULL, NULL, NULL);

    n = level(lib, "formats", SEL_DRILL_FORMATS, "", "", 0);
    check(n > 0 && n < WINDOW, "first level is the format list, a few dozen rows, not 600k songs");
    check(first_size[0] == '\0', "size stays empty while no song has a size");
    level(lib, "format artists", SEL_DRILL_FORMAT_ARTISTS, "Protracker", "", 0);
    snprintf(artist, sizeof artist, "%s", first);
    level(lib, "format artists 2", SEL_DRILL_FORMAT_ARTISTS, "Protracker", "", WINDOW);
    level(lib, "format songs", SEL_DRILL_FORMAT_SONGS, "Protracker", artist, 0);
    level(lib, "artists A-Z", SEL_DRILL_ARTISTS, "", "", 0);
    level(lib, "artists deep", SEL_DRILL_ARTISTS, "", "", 25000);
    level(lib, "artist songs", SEL_DRILL_ARTIST_SONGS, "Artist 1", "", 0);
    n = level(lib, "new", SEL_DRILL_NEW, "", "", 0);
    check(n == 1 && strcmp(first, "20000") == 0, "New reads source_new");

    n = level(lib, "facets", SEL_DRILL_FACETS, "", "", 0);
    check(n == 4 && strcmp(first, "years") == 0, "facets: years, groups, albums, chips");
    n = level(lib, "years", SEL_DRILL_YEARS, "", "", 0);
    check(n == 30 && strcmp(first, "2014") == 0, "years: 30 distinct years, newest first, 0 hidden");
    level(lib, "year artists", SEL_DRILL_YEAR_ARTISTS, "1990", "", 0);
    snprintf(artist, sizeof artist, "%s", first);
    n = level(lib, "year songs", SEL_DRILL_YEAR_SONGS, "1990", artist, 0);
    check(n > 0, "year songs: the year's artist has songs");
    check(strcmp(brief_field(lib, first, 4, briefs, sizeof briefs), "1990") == 0, "year songs: the drill song row's briefs carry its year");
    n = level(lib, "groups", SEL_DRILL_GROUPS, "", "", 0);
    check(n == WINDOW && strcmp(first, "Group 0") == 0, "groups: windowed, empty publisher hidden");
    n = level(lib, "group songs", SEL_DRILL_GROUP_SONGS, "Group 5", "", 0);
    check(n == WINDOW, "group songs");
    check(strcmp(brief_field(lib, first, 5, briefs, sizeof briefs), "Group 5") == 0, "group songs: the drill song row's briefs carry its group");
    n = level(lib, "albums", SEL_DRILL_ALBUMS, "", "", 0);
    check(n == WINDOW && strcmp(first, "Album 0") == 0, "albums: windowed, empty album hidden");
    n = level(lib, "album songs", SEL_DRILL_ALBUM_SONGS, "Album 13", "", 0);
    check(n == WINDOW, "album songs");
    n = level(lib, "letters", SEL_DRILL_LETTERS, "", "", 0);
    check(n >= 1 && n <= 27, "letters: at most # plus A-Z");
    n = level(lib, "letter artists", SEL_DRILL_LETTER_ARTISTS, "A", "", 0);
    check(n == WINDOW && strncmp(first, "Artist ", 7) == 0, "letter A lists the Artist names");
    sqlite3_exec(lib->db, "INSERT INTO stickers(key, name, value) SELECT key, CASE WHEN id % 11 = 1 THEN 'chip.MOS 6581' ELSE 'chip.AY-3-8910' END, '985248'"
                          " FROM songs WHERE source='modland' AND id % 11 IN (0, 1);", NULL, NULL, NULL);
    n = level(lib, "chips", SEL_DRILL_CHIPS, "", "", 0);
    check(n == 2 && strcmp(first, "MOS 6581") == 0, "chips: groups the chip.<Name> stickers, label without the prefix, biggest first");
    n = level(lib, "facets chips", SEL_DRILL_FACETS, "", "", 0); /* the chips count of the facet row runs the same join, now with stickers */
    check(n == 4, "facets: still 4 rows, in budget, once the source has chip stickers");
    level(lib, "chip artists", SEL_DRILL_CHIP_ARTISTS, "MOS 6581", "", 0);
    snprintf(artist, sizeof artist, "%s", first);
    n = level(lib, "chip songs", SEL_DRILL_CHIP_SONGS, "MOS 6581", artist, 0);
    check(n > 0, "chip songs: the chip's artist has songs");

    sqlite3_exec(lib->db, "INSERT INTO songs(key, source, path, name, artist, album, format, added)"
                          " VALUES('hvsc:1', 'hvsc', '/h/1', 'Sid 1', 'Hubbard', '', 'SID', 1);", NULL, NULL, NULL);
    src = "*modland,hvsc";
    n = level(lib, "all formats", SEL_DRILL_FORMATS, "", "", 0);
    src = "modland";
    check(n == level(lib, "formats again", SEL_DRILL_FORMATS, "", "", 0) + 1, "all sources: hvsc adds its SID format");

    {
        char keys[4096];
        const char* k;
        int got = sel_library_drill_random(lib, "modland", "year", "1990", "", 7u, 20u, keys, sizeof keys);
        int in = 0;

        check(got == 20, "random: 20 picks from the 1990 scope");
        for (k = keys; got > 0 && *k != '\0'; k += strlen(k) + 1u) {
            sqlite3_stmt* st = NULL;
            sqlite3_prepare_v2(lib->db, "SELECT year FROM songs WHERE key=?1", -1, &st, NULL);
            sqlite3_bind_text(st, 1, k, -1, SQLITE_STATIC);
            in += sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) == 1990;
            sqlite3_finalize(st);
        }
        check(in == 20, "random: every pick is a 1990 song");
        check(sel_library_drill_random(lib, "modland", "group", "No Such Group", "", 7u, 20u, keys, sizeof keys) == 0,
              "random: empty scope gives 0");
        check(sel_library_drill_random(lib, "*modland,hvsc", "artist", "Hubbard", "", 7u, 20u, keys, sizeof keys) == 1 &&
                  strcmp(keys, "hvsc:1") == 0,
              "random: all sources reach hvsc, one song scope gives one pick");
        check(sel_library_drill_random(lib, "modland", "bogus", "", "", 7u, 20u, keys, sizeof keys) == -1, "random: unknown facet is an error");
    }
    sel_library_close(lib);
    remove(path);
    if (fails == 0) puts("library_source_drill_ok");
    return fails != 0;
}
