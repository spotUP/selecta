/* I1392d: the Genres list kind. A fixture with three genres (one spelled in two cases, plus untagged songs) lists one row per genre,
 * most songs first, with the counts the genre page then shows; the genre collection lists exactly that genre's songs; the group-by
 * reads the V33 partial index songs_genre; Genres stays out of the All chip. */
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include "db.h"
#include "db_internal.h"
#include "source.h"
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static int fails;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void sql(sqlite3* db, const char* text) {
    char* err = NULL;

    if (sqlite3_exec(db, text, NULL, NULL, &err) != SQLITE_OK) {
        printf("FAIL sql: %s (%s)\n", text, err != NULL ? err : "?");
        fails++;
    }
}

static void count_row(void* ctx, const char* const* f) {
    (void)f;
    (*(int*)ctx)++;
}

int main(void) {
    const sel_host* host = sel_host_default();
    char dir[] = "/tmp/selecta_items_XXXXXX";
    char path[256], fmt[32];
    static sel_library_item rows[32];
    uint32_t total = 0, n, i;
    sel_library* lib;
    sqlite3* db;
    int got;

    if (mkdtemp(dir) == NULL) return 2;
    snprintf(path, sizeof path, "%s/lib.db", dir);
    lib = sel_library_open(host, sel_machine_probe(host), 0, path);
    check(lib != NULL, "open");
    if (lib == NULL) return 1;
    db = lib->db;

    sql(db, "INSERT INTO songs(key, source, path, name, artist, genre, added) VALUES"
            "('local:c1','local','c1.mod','c1','A','Chiptune',1),('local:c2','local','c2.mod','c2','B','chiptune',2),"
            "('amp:c3','amp','c3.mod','c3','C','Chiptune',3),('local:d1','local','d1.xm','d1','A','Demo',4),"
            "('amp:d2','amp','d2.xm','d2','D','Demo',5),('local:j1','local','j1.mp3','j1','E','Jazz',6),"
            "('local:n1','local','n1.mod','n1','F','',7),('local:n2','local','n2.mod','n2','F',NULL,8),"
            "('radiobrowser:r1','radiobrowser','r1/Demo Radio','Demo Radio','Sweden - chiptune','chiptune',9)"); /* I1392p: a station under its tag */

    n = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_GENRE), 0, rows, 32u, &total);
    check(n == 3u && total == 3u, "three genre rows (case spellings fold, untagged songs make no row)");
    if (n == 3u) {
        check(strcasecmp(rows[0].name, "Chiptune") == 0 && rows[0].songs == 4u, "Chiptune first with 3 songs and 1 station");
        check(strcmp(rows[1].name, "Demo") == 0 && rows[1].songs == 2u, "Demo second with 2 songs");
        check(strcmp(rows[2].name, "Jazz") == 0 && rows[2].songs == 1u, "Jazz last with 1 song");
        for (i = 0; i < n; i++) check(rows[i].kind == (unsigned)SEL_LIB_ITEM_GENRE, "row kind is genre");
    }

    got = 0;
    check(sel_library_collection(lib, SEL_LIB_ITEM_GENRE, "chiptune", SEL_COLL_SONGS, count_row, &got) == 4 && got == 4,
          "genre collection lists the 3 Chiptune songs and the station");
    got = 0;
    check(sel_library_collection(lib, SEL_LIB_ITEM_GENRE, "Demo", SEL_COLL_SONGS, count_row, &got) == 2 && got == 2, "Demo lists 2 songs");
    got = 0;
    check(sel_library_collection(lib, SEL_LIB_ITEM_GENRE, "", SEL_COLL_SONGS, count_row, &got) == 0 && got == 0, "empty genre lists nothing");

    sel_db_majority_format_cached(db, SEL_LIB_ITEM_GENRE, "Demo", fmt, sizeof fmt);
    check(fmt[0] != '\0', "genre item has a majority format (format_sql + stamp_sql)");

    /* All leaves Genres out, as it leaves Formats out (I1394). */
    n = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_ALL, 0, rows, 32u, &total);
    for (i = 0; i < n; i++) check(rows[i].kind != (unsigned)SEL_LIB_ITEM_GENRE, "All lists no genre row");

    {   /* the inner group-by of PART_GENRE (items.c), verbatim: it must read songs_genre */
        sqlite3_stmt* st = NULL;
        int uses = 0;

        if (sqlite3_prepare_v2(db, "EXPLAIN QUERY PLAN SELECT genre,COUNT(*) AS n FROM songs WHERE genre<>'' AND +source IN"
                                   " (SELECT source FROM source_songs) GROUP BY genre COLLATE NOCASE",
                               -1, &st, NULL) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const char* d = (const char*)sqlite3_column_text(st, 3);

                if (d != NULL && strstr(d, "songs_genre") != NULL) uses = 1;
            }
        }
        sqlite3_finalize(st);
        check(uses, "genre group-by uses songs_genre");
    }

    sql(db, "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES('local:e1','local','e1.mod','e1','','Lonely Album',10)");
    got = 0; /* ALBUM-ID-NULL-ARTIST-8C4F: albums.artist is NULL for an empty artist; the drill and count must still find the song */
    n = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 0, rows, 32u, &total);
    for (i = 0; i < n; i++)
        if (strcmp(rows[i].name, "Lonely Album") == 0) {
            check(rows[i].songs == 1u, "empty-artist album counts its song");
            check(sel_library_collection(lib, SEL_LIB_ITEM_ALBUM, rows[i].key, SEL_COLL_SONGS, count_row, &got) == 1 && got == 1,
                  "empty-artist song appears in its album drill");
            break;
        }
    check(i < n, "empty-artist album listed");

    {   /* B39-REGRESSION-8C4F: with a full source registry the All statement (person dedupe + reg CTE) outgrew the 4096-byte
           sql buffer; build_sql failed, every sidebar chip read returned an error and the sidebar showed stale rows */
        static char ids[SEL_SOURCE_MAX][SEL_SOURCE_ID_MAX];
        static sel_source extra[SEL_SOURCE_MAX];
        int got_all;

        for (i = 0; sel_source_count() < SEL_SOURCE_MAX && i < SEL_SOURCE_MAX; i++) {
            snprintf(ids[i], sizeof ids[i], "longsourceid%03u", (unsigned)i);
            extra[i].id = ids[i];
            (void)sel_source_register(&extra[i]);
        }
        check(sel_source_count() == SEL_SOURCE_MAX, "registry full");
        got_all = sel_library_items(lib, SEL_LIB_ITEM_ALL, 0, rows, 32u, &total);
        check(got_all > 0, "All lists rows with a full source registry");
        got_all = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER), 0, rows, 32u,
                                    &total);
        check(got_all > 0, "Artists chip lists rows with a full source registry");
        for (i = 0; got_all > 0 && i < (uint32_t)got_all; i++)
            check(rows[i].kind == (unsigned)SEL_LIB_ITEM_ARTIST || rows[i].kind == (unsigned)SEL_LIB_ITEM_COMPOSER,
                  "Artists chip lists only artist and composer rows");
    }

    sel_library_close(lib);
    unlink(path);
    rmdir(dir);
    if (fails == 0) printf("library_items_ok\n");
    return fails != 0;
}
