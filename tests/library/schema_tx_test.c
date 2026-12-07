/* I625a8: a fresh library.db (user_version 0) is created in ONE transaction. Eighteen BEGIN/COMMIT pairs meant eighteen journal
 * create/sync/delete cycles, 7.7 s of the cold start on a 68020 (I625a5). An existing database still migrates one version per
 * transaction, so a half-applied upgrade rolls back alone. Driven through sel_schema_migrate (the call sel_library_open makes);
 * sentinel: user_version reaches SEL_LIB_SCHEMA_VERSION and "schema_tx_ok" prints. Counts BEGIN / COMMIT / ROLLBACK statements
 * through sqlite3_trace_v2 and commits through the commit hook. No timing. */
#include "db.h"
#include "schema.h"
#include <selecta/host.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

static int fails;
static int n_begin, n_commit, n_rollback, n_hook;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static int on_stmt(unsigned type, void* ctx, void* p, void* x) {
    const char* sql = (const char*)x;

    (void)ctx;
    (void)p;
    if (type == SQLITE_TRACE_STMT && sql != NULL) {
        n_begin += strncmp(sql, "BEGIN", 5) == 0;
        n_commit += strncmp(sql, "COMMIT", 6) == 0;
        n_rollback += strncmp(sql, "ROLLBACK", 8) == 0;
    }
    return 0;
}

static int on_commit(void* ctx) {
    (void)ctx;
    n_hook++;
    return 0;
}

/* v37 objects: a step back below v37 must remove them, or the replayed v37 migration fails on "duplicate column name: pk". */
#define UNDO_V37 \
    "DROP TRIGGER songs_items_ai; DROP TRIGGER songs_items_ad; DROP TRIGGER songs_items_au;" \
    "DROP TABLE format_items; DROP TABLE album_items; DROP TABLE artist_spellings; DROP TABLE artist_items;" \
    "DROP INDEX composers_pk; ALTER TABLE composers DROP COLUMN pk;"

static void reset(sqlite3* db) {
    n_begin = n_commit = n_rollback = n_hook = 0;
    sqlite3_trace_v2(db, SQLITE_TRACE_STMT, on_stmt, NULL);
    sqlite3_commit_hook(db, on_commit, NULL);
}

static int scalar(sqlite3* db, const char* sql) {
    sqlite3_stmt* st = NULL;
    int v = -1;

    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
        v = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return v;
}

int main(int argc, char** argv) {
    const sel_host* host = sel_host_default();
    char path[512];
    sqlite3* db = NULL;

    snprintf(path, sizeof path, "%s/schema_tx_test.db", argc > 1 ? argv[1] : ".");
    remove(path);
    check(sqlite3_open(path, &db) == SQLITE_OK, "open a new file");

    /* Fresh: one transaction. */
    reset(db);
    check(sel_schema_migrate(db, host) == 1, "fresh migrate succeeds");
    check(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION, "fresh: user_version is current");
    printf("fresh: begin=%d commit=%d rollback=%d hook=%d\n", n_begin, n_commit, n_rollback, n_hook);
    check(n_begin == 1, "fresh: exactly one BEGIN");
    check(n_commit == 1 && n_hook == 1, "fresh: exactly one COMMIT");
    check(n_rollback == 0, "fresh: no ROLLBACK");
    check(scalar(db, "SELECT count(*) FROM sqlite_master WHERE name IN ('songs_dup_of','dup_pick','source_state','songs_fts')") >= 3,
          "fresh: v1 to v19 objects exist");

    /* Existing v16: every version after v16 still runs as one transaction each (v19 search_cache is created IF NOT EXISTS). */
    check(sqlite3_exec(db,
                       "DROP TRIGGER source_songs_state_ad; DROP TABLE source_state;"
                       "DROP INDEX songs_dup_of; DROP TABLE dup_pick; ALTER TABLE songs DROP COLUMN dup_of;"
                       "DROP TABLE song_strings; ALTER TABLE songs DROP COLUMN uade_key; ALTER TABLE songs DROP COLUMN channels;"
                       "DROP INDEX IF EXISTS songs_source_year; DROP INDEX IF EXISTS songs_source_publisher; DROP INDEX IF EXISTS songs_source_album; ALTER TABLE songs DROP COLUMN publisher;" /* v24 + v25 objects: the final schema has them, an old file does not */
                       UNDO_V37 "ALTER TABLE songs DROP COLUMN dup_members; PRAGMA user_version=16;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "step back to v16");
    reset(db);
    check(sel_schema_migrate(db, host) == 1, "v16 migrate succeeds");
    check(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION, "v16: user_version is current");
    printf("v16: begin=%d commit=%d rollback=%d hook=%d\n", n_begin, n_commit, n_rollback, n_hook);
    check(n_begin == SEL_LIB_SCHEMA_VERSION - 16 && n_commit == n_begin && n_hook == n_begin, "v16: one transaction per missing version");
    check(n_rollback == 0, "v16: no ROLLBACK");

    /* I1465c: v27 purges the stills of albums holding a DeepSID answer (3 = SID with ds_csdb, 4 = old dz_more only) and nothing else (5 = other still, 6 = thumbnail). */
    check(sqlite3_exec(db,
                       "INSERT INTO artwork(album_id, kind, data) VALUES(3,'cover','x'),(3,'dz1','x'),(3,'dz_key','k'),(3,'dz_more2','1'),(3,'ds_csdb','{}'),"
                       "(4,'cover','x'),(4,'dz_more','1'),(5,'cover','x'),(5,'dz_key','k'),(6,'cover','x'),(6,'dz_key','csdb:1');"
                       UNDO_V37 "PRAGMA user_version=26;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "seed v26 stills");
    check(sel_schema_migrate(db, host) == 1, "v26 migrate succeeds");
    check(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION, "v26: user_version is current");
    check(scalar(db, "SELECT count(*) FROM artwork WHERE album_id IN (3,4) AND kind <> 'ds_csdb'") == 0, "v27: SID stills and markers purged");
    check(scalar(db, "SELECT count(*) FROM artwork WHERE album_id = 3 AND kind = 'ds_csdb'") == 1, "v27: the DeepSID answer stays");
    check(scalar(db, "SELECT count(*) FROM artwork WHERE album_id IN (5,6)") == 4, "v27: other stills stay");

    /* I1443: v31 forgets the HVSC sync time (the credits fill rides on the next sync) and keeps every other source's. */
    check(sqlite3_exec(db,
                       "INSERT OR REPLACE INTO meta(key, value) VALUES('sync.hvsc','1794316614'),('sync.modland','1794814573');"
                       UNDO_V37 "PRAGMA user_version=30;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "seed v30 sync times");
    check(sel_schema_migrate(db, host) == 1, "v30 migrate succeeds");
    check(scalar(db, "SELECT count(*) FROM meta WHERE key = 'sync.hvsc'") == 0, "v31: HVSC sync time forgotten");
    check(scalar(db, "SELECT count(*) FROM meta WHERE key = 'sync.modland'") == 1, "v31: other sync times stay");

    /* I1389-8C4F: playlist rows titled "ftp.modland.com" instead of song and author. v32 re-keys entries a pre-I1300 import left as
     * raw known-host URLs, so they join their songs rows again; other entries keep their key. */
    check(sqlite3_exec(db,
                       "INSERT INTO playlists(id, name) VALUES(77, 'Anathema - Hilargo');"
                       "INSERT INTO songs(key, source, path, name, artist) VALUES"
                       "('modland:pub/modules/Protracker/M-Litz/chakraverity.mod','modland','pub/modules/Protracker/M-Litz/chakraverity.mod','chakraverity','M-Litz');"
                       "INSERT INTO playlist_entries(playlist_id, pos, key) VALUES"
                       "(77,0,'http://ftp.modland.com/pub/modules/Protracker/M-Litz/chakraverity.mod'),"
                       "(77,1,'http://hvsc.c64.org/download/C64Music/MUSICIANS/L/LMan/Deep%20Kiss.sid'),"
                       "(77,2,'https://www.modules.pl/modules/xtd/XTD_-_Reassurance.zip'),"
                       "(77,3,'local:/music/a.mod');"
                       UNDO_V37 "PRAGMA user_version=31;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "seed v31 playlist with URL entries");
    check(sel_schema_migrate(db, host) == 1, "v31 migrate succeeds");
    check(scalar(db, "SELECT count(*) FROM playlist_entries pe JOIN songs s ON s.key = pe.key"
                     " WHERE pe.playlist_id = 77 AND pe.pos = 0 AND s.name = 'chakraverity' AND s.artist = 'M-Litz'") == 1,
          "v32: modland URL entry joins its song (title + author)");
    check(scalar(db, "SELECT count(*) FROM playlist_entries WHERE playlist_id = 77 AND pos = 1"
                     " AND key = 'hvsc:MUSICIANS/L/LMan/Deep Kiss.sid'") == 1, "v32: HVSC URL entry gets its hvsc key, percent decoded");
    check(scalar(db, "SELECT count(*) FROM playlist_entries WHERE playlist_id = 77 AND key IN"
                     " ('https://www.modules.pl/modules/xtd/XTD_-_Reassurance.zip','local:/music/a.mod')") == 2,
          "v32: unknown-host URL and local entries keep their key");

    /* I1392c-8C4F: v33 adds genre_prov (stored genres start at rank 2) and the partial songs_genre index the Genres group-by uses. */
    check(sqlite3_exec(db,
                       "DROP INDEX IF EXISTS songs_genre; ALTER TABLE songs DROP COLUMN genre_prov;"
                       "UPDATE songs SET genre = 'Ambient' WHERE name = 'chakraverity';"
                       UNDO_V37 "PRAGMA user_version=32;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "seed v32 without genre_prov");
    check(sel_schema_migrate(db, host) == 1, "v32 migrate succeeds");
    check(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION, "v32: user_version is current");
    check(scalar(db, "SELECT count(*) FROM sqlite_master WHERE type = 'index' AND name = 'songs_genre'") == 1, "v33: songs_genre exists");
    check(scalar(db, "SELECT genre_prov FROM songs WHERE name = 'chakraverity'") == 2, "v33: a stored genre starts at rank 2");
    {
        sqlite3_stmt* st = NULL;
        int uses = 0;

        if (sqlite3_prepare_v2(db,
                               "EXPLAIN QUERY PLAN SELECT genre, COUNT(*) FROM songs WHERE IFNULL(genre,'')<>'' AND genre<>''"
                               " GROUP BY genre COLLATE NOCASE",
                               -1, &st, NULL) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const char* d = (const char*)sqlite3_column_text(st, 3);
                if (d != NULL && strstr(d, "songs_genre") != NULL) uses = 1;
            }
        }
        sqlite3_finalize(st);
        check(uses, "v33: the genre group-by uses songs_genre");
    }

    /* PSID-PLAY-8C4F: Modland dropped pub/modules/PlaySID; v34 re-keys those entries to their HVSC twin by title + composer. */
    check(sqlite3_exec(db,
                       "INSERT INTO playlists(id, name) VALUES(78, '100 C64 Game Tunes');"
                       "INSERT INTO songs(key, source, path, name, artist) VALUES"
                       "('hvsc:MUSICIANS/H/Hubbard_Rob/Master_of_Magic.sid','hvsc','MUSICIANS/H/Hubbard_Rob/Master_of_Magic.sid','Master_of_Magic','Hubbard Rob'),"
                       "('hvsc:MUSICIANS/H/Hubbard_Rob/ACE_2.sid','hvsc','MUSICIANS/H/Hubbard_Rob/ACE_2.sid','ACE_2','Hubbard Rob'),"
                       "('hvsc:MUSICIANS/B/Biggs_Stephen/Blue_Max.sid','hvsc','MUSICIANS/B/Biggs_Stephen/Blue_Max.sid','Blue_Max','Biggs Stephen'),"
                       "('hvsc:MUSICIANS/D/Daglish_Ben/Last_Ninja.sid','hvsc','MUSICIANS/D/Daglish_Ben/Last_Ninja.sid','The Last Ninja','Daglish Ben'),"
                       "('hvsc:MUSICIANS/A/Art_of_Noise/Last_Ninja.sid','hvsc','MUSICIANS/A/Art_of_Noise/Last_Ninja.sid','The Last Ninja','Art of Noise');"
                       "INSERT INTO playlist_entries(playlist_id, pos, key) VALUES"
                       "(78,0,'modland:pub/modules/PlaySID/Rob Hubbard/the master of magic.psid'),"
                       "(78,1,'modland:pub/modules/PlaySID/Rob Hubbard/ace ii.psid'),"
                       "(78,2,'modland:pub/modules/PlaySID/Stephen C. Biggs/blue max.psid'),"
                       "(78,3,'modland:pub/modules/PlaySID/Ben Daglish/last ninja i.psid'),"
                       "(78,4,'modland:pub/modules/PlaySID/Rob Hubbard/formula one.psid');"
                       "INSERT INTO liked(key, at) VALUES('modland:pub/modules/PlaySID/Rob Hubbard/ace ii.psid', 1);"
                       UNDO_V37 "PRAGMA user_version=33;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "seed v33 PlaySID playlist");
    check(sel_schema_migrate(db, host) == 1, "v33 migrate succeeds");
    check(sel_schema_version(db) == SEL_LIB_SCHEMA_VERSION, "v34: user_version is current");
    check(scalar(db, "SELECT count(*) FROM playlist_entries WHERE playlist_id = 78 AND ("
                     "(pos = 0 AND key = 'hvsc:MUSICIANS/H/Hubbard_Rob/Master_of_Magic.sid') OR"
                     " (pos = 1 AND key = 'hvsc:MUSICIANS/H/Hubbard_Rob/ACE_2.sid') OR"
                     " (pos = 2 AND key = 'hvsc:MUSICIANS/B/Biggs_Stephen/Blue_Max.sid') OR"
                     " (pos = 3 AND key = 'hvsc:MUSICIANS/D/Daglish_Ben/Last_Ninja.sid'))") == 4,
          "v34: PlaySID entries get their HVSC twin (leading the, roman ii, extra initial, trailing i)");
    check(scalar(db, "SELECT count(*) FROM playlist_entries WHERE playlist_id = 78 AND pos = 4"
                     " AND key = 'modland:pub/modules/PlaySID/Rob Hubbard/formula one.psid'") == 1,
          "v34: an unmatched PlaySID entry keeps its key");
    check(scalar(db, "SELECT count(*) FROM liked WHERE key = 'hvsc:MUSICIANS/H/Hubbard_Rob/ACE_2.sid'") == 1, "v34: liked follows the rekey");

    sqlite3_close(db);
    remove(path);
    if (fails == 0) {
        puts("schema_tx_ok");
    }
    return fails != 0;
}
