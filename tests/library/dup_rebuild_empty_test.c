/* I625a8b: sel_dup_rebuild cost 1657 ms on an EMPTY songs table at 68020 speed (I625a8 trace, v18 step). A table with no rows has no
 * group to compute, so the v18 step must not prepare or run the slice statements. Counts the statements the v18 step issues on an empty
 * table through sqlite3_trace_v2 (steps back from a full v18 database to v17 like schema_tx_test, then migrates), asserts the count is
 * at or below the number the fix leaves, that every v18 object still exists, and that a non-empty table still regroups.
 * Sentinel: sel_db_dup_rebuilds() moves during the v18 step (the rebuild ran) and "dup_rebuild_empty_ok" prints.
 * Design: thoughts/shared/plans/2026-11-06-I1094-hide-duplicates.md sections 2-3. */
#include "db/db_internal.h"
#include "db/schema.h"
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

/* Statements the whole stepped-back v18 migrate may issue on an empty table: the pragmas, BEGIN, the has-columns probe, 2 ALTERs and the
 * FTS config read they cause, the index and table, the MAX(id) probe of the rebuild, the user_version write and COMMIT. Before I625a8b the
 * rebuild also stepped its slice-edge SELECT (counted by g_slice, which must now be 0). */
/* I1231b: the step back to v17 now also runs v19 (search_cache) in its own transaction: BEGIN, the table, its index, the source_songs
 * trigger, the user_version write and COMMIT = 6 more statements, none of them on songs. */
/* I1400c: the step back also runs v20 in its own transaction: BEGIN, the songs(added) index, the user_version write and COMMIT = 4 more. */
/* I1417: v21 (4 more, already over the old bound) and v22 (BEGIN, index, search_cache delete, user_version write, COMMIT = 5). */
/* I1432: v23 (ratings from liked): BEGIN, the INSERT, the DELETE, the user_version write, COMMIT = 5 more. */
/* I774m: v24 (uade key, channels, publisher): BEGIN, 3 ALTERs, the user_version write, COMMIT = 6 more. */
/* I774p: v25 (song_strings): BEGIN, the table, the user_version write, COMMIT = 4, plus 9 statements SQLite runs inside CREATE VIRTUAL TABLE fts5 (shadow tables _data _idx _content _docsize _config and their initial rows; measured 57 total). */
/* I1465a: v26 (song_meta_key): BEGIN, the table, the user_version write, COMMIT = 4 more. */
/* I1465c: v27 (SID stills purge): BEGIN, the DELETE, the user_version write, COMMIT = 4 more. */
/* I1521: v28 (chip column, 4 browse indexes): BEGIN, the ALTER, 4 indexes, the user_version write, COMMIT = 8 more. */
/* I285n2a: v29 (stickers_origin): BEGIN, the index, the user_version write, COMMIT = 4 more. */
/* I1521a: v30 (chip column out): BEGIN, the DROP INDEX, the ALTER, stickers_name, the user_version write, COMMIT = 6, plus 2 fts5
 * config reads (SELECT k, v FROM song_fts_config) SQLite runs when DROP COLUMN reloads the schema (measured 89 total) = 8 more. */
/* I1443: v31 (forget the HVSC sync time): BEGIN, the DELETE, the user_version write, COMMIT = 4 more. */
/* I1389: v32 (playlist_entries check): BEGIN, the SELECT on playlist_entries, the user_version write, COMMIT = 4 more. */
/* I1392-8C4F: v33 (genre_prov, never counted here, so the bound was already short before v34): BEGIN, the has_genre_prov probe (the
 * step back keeps genre_prov, so no ALTER), the UPDATE songs SET genre_prov, CREATE INDEX IF NOT EXISTS songs_genre, the user_version
 * write, COMMIT = 6, plus 2 fts5 config reads (SELECT k, v FROM song_fts_config): the UPDATE arms the songs_au trigger, which writes
 * song_fts, so fts5 loads its config as for v30 = 8 more. */
/* PSID-PLAY-8C4F: v34 (PlaySID rekey): BEGIN, the one UNION SELECT over the user tables (no row on an empty db, so no UPDATE runs and an
 * EXISTS guard would save nothing: it is one statement too), the user_version write, COMMIT = 4 more. Measured total 105. */
/* CHIP-SNAPPY-8C4F: v35 (albums_name index): BEGIN, the CREATE INDEX IF NOT EXISTS, the user_version write, COMMIT = 4 more.
 * v36 (genre stickers into songs.genre): BEGIN, the UPDATE, the data_version read the UPDATE arms, the user_version write, COMMIT = 5.
 * v37 (summary tables, composers.pk): BEGIN, the ALTER, 4 tables, 5 indexes, 6 back-fill statements, 5 triggers, the user_version
 * write, COMMIT = 24; the measured total is 139, one over the sum, so v37 counts 25 here. */
#define MAX_STMTS_EMPTY (14 + 6 + 4 + 4 + 5 + 5 + 6 + 4 + 9 + 4 + 4 + 8 + 4 + 8 + 4 + 4 + 8 + 4 + 4 + 5 + 25)

static int g_fail;
static int g_stmts;
static int g_print;
static int g_alter_dup;
static int g_slice;

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static int on_trace(unsigned type, void* ctx, void* p, void* x) {
    (void)ctx;
    if (type == SQLITE_TRACE_STMT) {
        const char* sql = (const char*)x;

        g_stmts++;
        if (sql != NULL && strncmp(sql, "SELECT COALESCE((SELECT md5", 27) == 0) g_slice++;
        if (sql != NULL && strncmp(sql, "ALTER TABLE songs ADD COLUMN dup_", 33) == 0) g_alter_dup++;
        if (g_print) printf("stmt %d: %.110s\n", g_stmts, sql != NULL ? sql : "?");
    } else if (type == SQLITE_TRACE_PROFILE && g_print) {
        printf("   profile %lld ns (%s)\n", (long long)*(sqlite3_int64*)x, sqlite3_sql((sqlite3_stmt*)p) != NULL ? "stmt" : "?");
    }
    return 0;
}

static void run(sqlite3* db, const char* sql) {
    char* err = NULL;

    if (sqlite3_exec(db, sql, NULL, NULL, &err) != SQLITE_OK) {
        printf("FAIL sql: %s -> %s\n", sql, err != NULL ? err : "?");
        g_fail++;
        sqlite3_free(err);
    }
}

static int scalar(sqlite3* db, const char* sql) {
    sqlite3_stmt* st = NULL;
    int v = -1;

    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return v;
}

int main(int argc, char** argv) {
    (void)argv;
    sqlite3* db = NULL;
    unsigned long rb0;

    g_print = argc > 1;
    CHECK(sqlite3_open(":memory:", &db) == SQLITE_OK);
    /* A fresh database creates the dup columns with songs: each ALTER TABLE ADD COLUMN reloads the whole schema (721 ms apiece on a
     * 68020, I625a8b rig trace), and the rebuild itself is 10 ms. */
    sqlite3_trace_v2(db, SQLITE_TRACE_STMT, on_trace, NULL);
    CHECK(sel_schema_migrate(db, NULL) != 0);
    sqlite3_trace_v2(db, 0, NULL, NULL);
    CHECK(g_alter_dup == 0);
    CHECK(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION);
    run(db,
        /* v37 (summary tables, composers.pk) is undone too, or its replay adds pk a second time. */
        "DROP TRIGGER songs_items_ai; DROP TRIGGER songs_items_ad; DROP TRIGGER songs_items_au; DROP TABLE format_items; DROP TABLE album_items; DROP TABLE artist_spellings; DROP TABLE artist_items; DROP INDEX composers_pk; ALTER TABLE composers DROP COLUMN pk;"
        "DROP TRIGGER IF EXISTS source_songs_state_ad; DROP TABLE source_state; DROP INDEX songs_dup_of; DROP TABLE dup_pick;"
        "ALTER TABLE songs DROP COLUMN dup_of; ALTER TABLE songs DROP COLUMN dup_members;"
        "ALTER TABLE songs DROP COLUMN uade_key; ALTER TABLE songs DROP COLUMN channels; DROP INDEX songs_source_publisher; ALTER TABLE songs DROP COLUMN publisher; DROP TABLE song_strings; PRAGMA user_version=17;");
    CHECK(sel_schema_version(db) == 17);

    /* v18 on an empty table. */
    sqlite3_trace_v2(db, SQLITE_TRACE_STMT | (g_print ? SQLITE_TRACE_PROFILE : 0), on_trace, NULL);
    rb0 = sel_db_dup_rebuilds();
    g_stmts = 0;
    CHECK(sel_schema_migrate(db, NULL) != 0);
    CHECK(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION);
    printf("v18 on an empty table: %d statements\n", g_stmts);
    CHECK(sel_db_dup_rebuilds() == rb0 + 1); /* the rebuild ran (sentinel) */
    CHECK(g_stmts <= MAX_STMTS_EMPTY);
    CHECK(g_slice == 0); /* no slice statement ran on an empty table */
    sqlite3_trace_v2(db, 0, NULL, NULL);
    CHECK(scalar(db, "SELECT count(*) FROM sqlite_master WHERE name IN ('songs_dup_of', 'dup_pick')") == 2);
    CHECK(scalar(db, "SELECT count(*) FROM pragma_table_info('songs') WHERE name IN ('dup_of', 'dup_members')") == 2);

    /* A non-empty table still regroups: two equal md5 form a group. */
    run(db, "INSERT INTO songs(id, key, source, path, md5, size) VALUES(1, 'k1', 'local', 'p1', 'a', 50)");
    run(db, "INSERT INTO songs(id, key, source, path, md5, size) VALUES(2, 'k2', 'modland', 'p2', 'a', 50)");
    run(db, "INSERT INTO songs(id, key, source, path, md5, size) VALUES(3, 'k3', 'local', 'p3', 'b', 1)");
    CHECK(sel_dup_rebuild(db) == SQLITE_OK);
    CHECK(scalar(db, "SELECT dup_members FROM songs WHERE id = 1") == 2);
    CHECK(scalar(db, "SELECT dup_members FROM songs WHERE id = 2") == 2);
    CHECK(scalar(db, "SELECT dup_members FROM songs WHERE id = 3") == 1);
    CHECK(scalar(db, "SELECT dup_of IS NULL FROM songs WHERE id = 1") == 1);
    CHECK(scalar(db, "SELECT dup_of = 'k1' FROM songs WHERE id = 2") == 1);

    sqlite3_close(db);
    if (g_fail == 0) puts("dup_rebuild_empty_ok");
    return g_fail != 0;
}
