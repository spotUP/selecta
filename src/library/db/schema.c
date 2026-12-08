/* Schema v1 and user_version migrations (plan Phase 1, I146; design doc 9.2).
 * Each migration is one script that takes the DB from version N-1 to N; the
 * runner applies the missing ones inside one transaction each and sets
 * PRAGMA user_version. Add a version by appending to g_migrations AND mirroring the change in SCHEMA_FINAL: a fresh database
 * (user_version 0) is created from SCHEMA_FINAL alone (I625a8c), and the ctest library-schema-final fails when the two differ. */
#include "schema.h"
#include "db_internal.h"
#include "../song_key.h"

#include <sqlite3.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char SCHEMA_V1[] =
    "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID;"
    "CREATE TABLE files(source TEXT NOT NULL, path TEXT NOT NULL, format TEXT, artist TEXT, album TEXT,"
    " name TEXT, hidden INTEGER NOT NULL DEFAULT 0, md5 TEXT, size INTEGER, PRIMARY KEY(source, path)) WITHOUT ROWID;"
    "CREATE TABLE songs(id INTEGER PRIMARY KEY, key TEXT NOT NULL UNIQUE, source TEXT NOT NULL, path TEXT NOT NULL,"
    " name TEXT, artist TEXT, album TEXT, format TEXT, year INTEGER, genre TEXT, duration_ms INTEGER,"
    " loudness_gain INTEGER, md5 TEXT, size INTEGER, added INTEGER NOT NULL DEFAULT 0,"
    " dup_of TEXT, dup_members INTEGER NOT NULL DEFAULT 1);" /* I625a8b: the v18 columns, created here so a fresh db needs no ALTER */
    "CREATE TABLE albums(id INTEGER PRIMARY KEY, name TEXT NOT NULL, artist TEXT, year INTEGER, source TEXT);"
    "CREATE TABLE artwork(album_id INTEGER NOT NULL, kind TEXT NOT NULL, data BLOB, PRIMARY KEY(album_id, kind));"
    "CREATE TABLE history(id INTEGER PRIMARY KEY, key TEXT NOT NULL, played_at INTEGER NOT NULL,"
    " duration_ms INTEGER, skipped INTEGER NOT NULL DEFAULT 0);"
    "CREATE INDEX history_key ON history(key);"
    "CREATE TABLE liked(key TEXT PRIMARY KEY, at INTEGER NOT NULL) WITHOUT ROWID;"
    "CREATE TABLE kept(key TEXT PRIMARY KEY, at INTEGER NOT NULL) WITHOUT ROWID;"
    "CREATE TABLE ratings(key TEXT PRIMARY KEY, rating INTEGER NOT NULL, synced INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;"
    "CREATE TABLE cues(key TEXT NOT NULL, idx INTEGER NOT NULL, pos_ms INTEGER NOT NULL, label TEXT,"
    " PRIMARY KEY(key, idx)) WITHOUT ROWID;"
    "CREATE TABLE notes(key TEXT PRIMARY KEY, note TEXT NOT NULL) WITHOUT ROWID;"
    "CREATE TABLE flags(key TEXT PRIMARY KEY, wrong INTEGER NOT NULL DEFAULT 0, skip INTEGER NOT NULL DEFAULT 0,"
    " note TEXT) WITHOUT ROWID;"
    "CREATE TABLE stickers(key TEXT NOT NULL, name TEXT NOT NULL, value TEXT, PRIMARY KEY(key, name)) WITHOUT ROWID;"
    "CREATE TABLE genre_cache(key TEXT PRIMARY KEY, genre TEXT, fetched INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;"
    "CREATE TABLE pending_push(id INTEGER PRIMARY KEY, kind TEXT NOT NULL, key TEXT, payload TEXT,"
    " created INTEGER NOT NULL DEFAULT 0);"
    "CREATE TABLE folders(id INTEGER PRIMARY KEY, name TEXT NOT NULL, parent_id INTEGER REFERENCES folders(id));"
    "CREATE TABLE playlists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, folder_id INTEGER REFERENCES folders(id));"
    "CREATE TABLE playlist_entries(playlist_id INTEGER NOT NULL, pos INTEGER NOT NULL, key TEXT NOT NULL,"
    " PRIMARY KEY(playlist_id, pos)) WITHOUT ROWID;"
    "CREATE TABLE views(name TEXT PRIMARY KEY, query TEXT NOT NULL) WITHOUT ROWID;"
    /* FTS5 prefix search over name, artist, format, path; external content = songs. */
    "CREATE VIRTUAL TABLE song_fts USING fts5(name, artist, format, path, content='songs', content_rowid='id',"
    " prefix='2 3');"
    "CREATE TRIGGER songs_ai AFTER INSERT ON songs BEGIN"
    " INSERT INTO song_fts(rowid, name, artist, format, path) VALUES(new.id, new.name, new.artist, new.format, new.path);"
    "END;"
    "CREATE TRIGGER songs_ad AFTER DELETE ON songs BEGIN"
    " INSERT INTO song_fts(song_fts, rowid, name, artist, format, path)"
    " VALUES('delete', old.id, old.name, old.artist, old.format, old.path);"
    "END;"
    "CREATE TRIGGER songs_au AFTER UPDATE ON songs BEGIN"
    " INSERT INTO song_fts(song_fts, rowid, name, artist, format, path)"
    " VALUES('delete', old.id, old.name, old.artist, old.format, old.path);"
    " INSERT INTO song_fts(rowid, name, artist, format, path) VALUES(new.id, new.name, new.artist, new.format, new.path);"
    "END;";

/* v2 (I182): DEViLBOX songdb answers by UADE key (authors one per line, NULL = not in songdb) and the composer
 * rows derived from them per song key (canon from library/composer.h, display for the composer page). */
static const char SCHEMA_V2[] =
    "CREATE TABLE songdb_cache(key TEXT PRIMARY KEY, authors TEXT, fetched INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;"
    "CREATE TABLE song_composers(song_key TEXT NOT NULL, canon TEXT NOT NULL, display TEXT NOT NULL,"
    " PRIMARY KEY(song_key, canon)) WITHOUT ROWID;"
    "CREATE INDEX song_composers_canon ON song_composers(canon);";

/* v3 (I190): 1 marks songs.loudness_gain as the adaptive leveler's provisional estimate; a real gain clears it. */
static const char SCHEMA_V3[] = "ALTER TABLE songs ADD COLUMN loudness_prov INTEGER NOT NULL DEFAULT 0;";

/* v4 (I192, F24): the statistics views. The stats screen reads only these views; no number is computed in C.
 * A play is a history row that was not skipped; its period is the calendar year (UTC) of played_at. Songs the
 * catalogue lacks count as format and artist "Unknown". Rank 1 is the most played, ties broken by name. */
static const char SCHEMA_V4[] =
    "CREATE VIEW stats_plays AS SELECT h.key AS key, strftime('%Y', h.played_at, 'unixepoch') AS period,"
    " COALESCE(h.duration_ms, 0) AS duration_ms, COALESCE(NULLIF(s.format, ''), 'Unknown') AS format,"
    " COALESCE(NULLIF(s.artist, ''), 'Unknown') AS artist"
    " FROM history h LEFT JOIN songs s ON s.key = h.key WHERE h.skipped = 0;"
    "CREATE VIEW stats_totals AS SELECT (SELECT COUNT(*) FROM songs) AS songs,"
    " (SELECT COUNT(*) FROM stats_plays) AS plays,"
    " (SELECT COALESCE(SUM(duration_ms), 0) FROM stats_plays) AS play_ms;"
    "CREATE VIEW stats_periods AS SELECT period, COUNT(*) AS plays, SUM(duration_ms) AS play_ms"
    " FROM stats_plays GROUP BY period;"
    "CREATE VIEW stats_format_counts AS SELECT period, format AS name, COUNT(*) AS plays"
    " FROM stats_plays GROUP BY period, format;"
    "CREATE VIEW stats_artist_counts AS SELECT period, artist AS name, COUNT(*) AS plays"
    " FROM stats_plays GROUP BY period, artist;"
    "CREATE VIEW stats_top_formats AS SELECT a.period AS period, a.name AS name, a.plays AS plays,"
    " (SELECT COUNT(*) FROM stats_format_counts b WHERE b.period = a.period"
    "  AND (b.plays > a.plays OR (b.plays = a.plays AND b.name < a.name))) + 1 AS rank FROM stats_format_counts a;"
    "CREATE VIEW stats_top_artists AS SELECT a.period AS period, a.name AS name, a.plays AS plays,"
    " (SELECT COUNT(*) FROM stats_artist_counts b WHERE b.period = a.period"
    "  AND (b.plays > a.plays OR (b.plays = a.plays AND b.name < a.name))) + 1 AS rank FROM stats_artist_counts a;";

/* v5 (I211): one song key everywhere. The canonical key is the source-prefixed key of design doc 9 (`local:<path>`,
 * the key the songs table, loudness and the stats and home views join on). History, liked, kept, ratings, cues,
 * notes, flags, stickers, pending pushes and playlist entries written by earlier builds under the plain local path
 * are rewritten to `local:<path>`. A URL (`scheme://`, a stream, I195) is its own identity and stays. A key that already starts with a built-in source id is left alone, so the script
 * is idempotent; where a prefixed row already exists the plain-path duplicate is dropped. The id list is the
 * built-in sources (source.c) frozen at this version. */
#define V5_RAW_KEY "instr(key, '://') = 0 AND (instr(key, ':') = 0 OR substr(key, 1, instr(key, ':') - 1) NOT IN ('local', 'modland', 'hvsc', 'hippo'))"
static const char SCHEMA_V5[] =
    "UPDATE history SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE liked SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM liked WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE kept SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM kept WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE ratings SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM ratings WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE cues SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM cues WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE notes SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM notes WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE flags SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM flags WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE stickers SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM stickers WHERE " V5_RAW_KEY ";"
    "UPDATE pending_push SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "UPDATE OR IGNORE playlist_entries SET key = 'local:' || key WHERE " V5_RAW_KEY ";"
    "DELETE FROM playlist_entries WHERE " V5_RAW_KEY ";";

/* v6 (I296): 1 marks a song_composers row written from the scanned file's author tag; the songdb sync replaces it. */
static const char SCHEMA_V6[] = "ALTER TABLE song_composers ADD COLUMN tag INTEGER NOT NULL DEFAULT 0;";

/* v7 (I528): the composer list as a maintained table. composers holds one row per canonical spelling: display is the MIN(display)
 * of its song_composers rows, songs the row count (song_composers is keyed by (song_key, canon), so a row is a distinct song).
 * composer_spellings counts the rows per (canon, display), so the MIN(display) after a delete is a seek among the few spellings
 * of one canon, not a scan of its song rows (and no new index on the 500 000-row song_composers, whose build does not fit the
 * SQLite heap). composer_unknown counts the songs rows without any song_composers row (the "Unknown composer" group).
 * Triggers keep all three current from every write path (scan, songdb sync, song remove, Clear Library), so the list is a plain
 * read. No path updates song_composers.song_key; the only songs.key update (the scan.c rename) is covered by the songs trigger. */
#define V7_ADD(r) \
    "INSERT INTO composer_spellings(canon, display, n) VALUES(" r ".canon, " r ".display, 1)" \
    " ON CONFLICT(canon, display) DO UPDATE SET n = n + 1;" \
    "INSERT INTO composers(canon, display, songs) VALUES(" r ".canon, " r ".display, 1)" \
    " ON CONFLICT(canon) DO UPDATE SET songs = songs + 1, display = MIN(display, excluded.display);"
#define V7_DROP(r) \
    "UPDATE composer_spellings SET n = n - 1 WHERE canon = " r ".canon AND display = " r ".display;" \
    "DELETE FROM composer_spellings WHERE canon = " r ".canon AND display = " r ".display AND n <= 0;" \
    "UPDATE composers SET songs = songs - 1,"  \
    " display = COALESCE((SELECT MIN(display) FROM composer_spellings WHERE canon = " r ".canon), display)" \
    " WHERE canon = " r ".canon;" \
    "DELETE FROM composers WHERE canon = " r ".canon AND songs <= 0;"
static const char SCHEMA_V7[] =
    "CREATE TABLE composers(canon TEXT PRIMARY KEY, display TEXT NOT NULL, songs INTEGER NOT NULL) WITHOUT ROWID;"
    "CREATE INDEX composers_by_name ON composers(display, canon, songs);"
    "CREATE TABLE composer_spellings(canon TEXT NOT NULL, display TEXT NOT NULL, n INTEGER NOT NULL,"
    " PRIMARY KEY(canon, display)) WITHOUT ROWID;"
    "CREATE TABLE composer_unknown(n INTEGER NOT NULL);"
    "INSERT INTO composer_spellings(canon, display, n) SELECT canon, display, 1 FROM song_composers WHERE 1"
    " ON CONFLICT(canon, display) DO UPDATE SET n = n + 1;"
    "INSERT INTO composers(canon, display, songs) SELECT canon, MIN(display), SUM(n) FROM composer_spellings GROUP BY canon;"
    "INSERT INTO composer_unknown(n) SELECT COUNT(*) FROM songs WHERE NOT EXISTS"
    " (SELECT 1 FROM song_composers c WHERE c.song_key = songs.key);"
    "CREATE TRIGGER song_composers_ai AFTER INSERT ON song_composers BEGIN "
    V7_ADD("new")
    "UPDATE composer_unknown SET n = n - 1 WHERE EXISTS (SELECT 1 FROM songs WHERE key = new.song_key)"
    " AND (SELECT COUNT(*) FROM song_composers WHERE song_key = new.song_key) = 1;"
    "END;"
    "CREATE TRIGGER song_composers_ad AFTER DELETE ON song_composers BEGIN "
    V7_DROP("old")
    "UPDATE composer_unknown SET n = n + 1 WHERE EXISTS (SELECT 1 FROM songs WHERE key = old.song_key)"
    " AND NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = old.song_key);"
    "END;"
    "CREATE TRIGGER song_composers_au AFTER UPDATE OF canon, display ON song_composers BEGIN "
    V7_DROP("old")
    V7_ADD("new")
    "END;"
    "CREATE TRIGGER songs_composers_ai AFTER INSERT ON songs BEGIN "
    "UPDATE composer_unknown SET n = n + 1 WHERE NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = new.key);"
    "END;"
    "CREATE TRIGGER songs_composers_ad AFTER DELETE ON songs BEGIN "
    "UPDATE composer_unknown SET n = n - 1 WHERE NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = old.key);"
    "END;"
    "CREATE TRIGGER songs_composers_au AFTER UPDATE OF key ON songs WHEN new.key <> old.key BEGIN "
    "UPDATE composer_unknown SET n = n - (NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = old.key))"
    " + (NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = new.key));"
    "END;";

/* v8 (I535): the songs count per source as a maintained table. The Sources page asks for every source's count on the UI
 * thread; COUNT(*) FROM songs WHERE source = ? has no index and scans the whole table per source (2.2 s for 8 sources on a
 * 520 000-song library). An index on songs(source) would fix the read, but its build has the same heap cost on the Amiga as
 * the v7 note above, so the count is kept by triggers like the v7 composer tables: the read is one primary key seek. */
#define V8_ADD(r) \
    "INSERT INTO source_songs(source, n) VALUES(" r ".source, 1) ON CONFLICT(source) DO UPDATE SET n = n + 1;"
#define V8_DROP(r) \
    "UPDATE source_songs SET n = n - 1 WHERE source = " r ".source;" \
    "DELETE FROM source_songs WHERE source = " r ".source AND n <= 0;"
static const char SCHEMA_V8[] =
    "CREATE TABLE source_songs(source TEXT PRIMARY KEY, n INTEGER NOT NULL) WITHOUT ROWID;"
    "INSERT INTO source_songs(source, n) SELECT source, 1 FROM songs WHERE 1 ON CONFLICT(source) DO UPDATE SET n = n + 1;"
    "CREATE TRIGGER songs_source_ai AFTER INSERT ON songs BEGIN " V8_ADD("new") "END;"
    "CREATE TRIGGER songs_source_ad AFTER DELETE ON songs BEGIN " V8_DROP("old") "END;"
    "CREATE TRIGGER songs_source_au AFTER UPDATE OF source ON songs WHEN new.source <> old.source BEGIN "
    V8_DROP("old") V8_ADD("new") "END;";

/* I678c: when a Your Library item (kind, id as in the item list) was last opened; Recents orders by the newer of this and the last play. */
static const char SCHEMA_V9[] =
    "CREATE TABLE opened(kind INTEGER NOT NULL, id TEXT NOT NULL, at INTEGER NOT NULL, PRIMARY KEY(kind, id)) WITHOUT ROWID;";

/* I687: every distinct (album, artist, source) of songs with a non-empty album has one albums row. Before this the only writer was
 * art_store (an embedded cover found by the scan), so an album without a cover never reached the Library Albums list (PART_ALBUM
 * lists FROM albums). Keys are the ones art_store looks up: name, artist IS (empty = NULL), source NULL or the song's source, so a
 * later cover store finds this row instead of adding a second. The last song of an album takes the albums row and its artwork with it (the
 * delete trigger; the update trigger only adds; a retag's orphan is dropped by scan.c, since any UPDATE trigger beyond this one breaks the 512 KB heap, I577), like
 * the row folders.c removes with a single song. */
#define V10_ADD(r) \
    "INSERT INTO albums(name, artist, source) SELECT " r ".album, NULLIF(" r ".artist,''), " r ".source WHERE " r ".album IS NOT NULL" \
    " AND " r ".album <> '' AND NOT EXISTS (SELECT 1 FROM albums a WHERE a.name = " r ".album AND a.artist IS NULLIF(" r ".artist,'')" \
    " AND (a.source IS NULL OR a.source = " r ".source));"
#define V10_GONE_OF(alb, art) \
    "(SELECT a.id FROM albums a WHERE a.name = " alb " AND a.artist IS NULLIF(" art ",'')" \
    " AND NOT EXISTS (SELECT 1 FROM songs o WHERE o.album = " alb " AND NULLIF(o.artist,'') IS NULLIF(" art ",'')))"
#define V10_DROP_OF(alb, art) \
    "DELETE FROM artwork WHERE " alb " IS NOT NULL AND album_id IN " V10_GONE_OF(alb, art) ";" \
    "DELETE FROM albums WHERE " alb " IS NOT NULL AND id IN " V10_GONE_OF(alb, art) ";"
#define V10_DROP V10_DROP_OF("old.album", "old.artist")
/* The same drop for a retag, bound as ?1 = old album, ?2 = old artist; the scan upsert runs it (scan.c) after it moves a song off its album. */
const char SEL_SQL_ALBUM_DROP[] = V10_DROP_OF("?1", "?2");
static const char SCHEMA_V10[] =
    "INSERT INTO albums(name, artist, source) SELECT s.album, NULLIF(s.artist,''), s.source FROM songs s WHERE s.album IS NOT NULL"
    " AND s.album <> '' AND NOT EXISTS (SELECT 1 FROM albums a WHERE a.name = s.album AND a.artist IS NULLIF(s.artist,'')"
    " AND (a.source IS NULL OR a.source = s.source)) GROUP BY s.album, NULLIF(s.artist,''), s.source;"
    "CREATE TRIGGER songs_album_ai AFTER INSERT ON songs BEGIN " V10_ADD("new") "END;"
    "CREATE TRIGGER songs_album_au AFTER UPDATE OF album, artist ON songs BEGIN " V10_ADD("new") "END;"
    "CREATE TRIGGER songs_album_ad AFTER DELETE ON songs BEGIN " V10_DROP "END;";

/* I687c: the V10 delete trigger and the scan.c retag drop ask "does another song have this album" per deleted or retagged
 * row; without an index each is a scan of songs. The 2 MB tier heap grew by 32 KiB for this index's page (db.c). */
static const char SCHEMA_V11[] = "CREATE INDEX songs_album ON songs(album);";

/* I678j: the format of a play, so a Modland or stream play (no songs row) still files under a Home format chip. A library play takes
 * songs.format; any other play takes the lower-case extension of its key (at most 5 characters). Earlier rows are filled the same way. */
#define V12_EXT "lower(substr(key, length(rtrim(key, replace(key, '.', ''))) + 1))"
static const char SCHEMA_V12[] =
    "ALTER TABLE history ADD COLUMN format TEXT;"
    "UPDATE history SET format = (SELECT s.format FROM songs s WHERE s.key = history.key);"
    "UPDATE history SET format = " V12_EXT " WHERE format IS NULL AND instr(key, '.') > 0"
    " AND length(" V12_EXT ") BETWEEN 1 AND 5 AND " V12_EXT " NOT GLOB '*[^a-z0-9]*';";

/* I787: the Library Albums and Artists lists aggregate over every song (COUNT, MAX(added) per album and per artist). On 594 520 songs
 * the table scan took 9 to 11 s. Covering indexes turn each into one index scan (about 90 ms warm): songs_album gains artist and added
 * (same name and same leading column, so the v10 delete trigger and the scan's album lookups still use it) and songs_artist_added
 * serves the artist list. No trigger or maintained table: the Amiga heap budget (I577) allows no more triggers on songs. */
static const char SCHEMA_V13[] =
    "DROP INDEX songs_album;"
    "CREATE INDEX songs_album ON songs(album, artist, added);"
    "CREATE INDEX songs_artist_added ON songs(artist, added);";

/* I790: the source page drill (design doc 9b "Source page drill"). songs_source_format serves the Formats level and the artists of one
 * format, songs_source_artist the A-Z artist level (without it a temp B-tree, 250 ms on 516k songs). source_new(source, day, n) is written
 * by the sync itself after the first sync of a source (day = epoch day, n = songs inserted); the New level reads it, so New needs no index
 * on songs and no trigger (I577 heap budget). The two indexes grew the 2 MB tier heap by 32 KiB (db.c, D-M3-2). */
static const char SCHEMA_V14[] =
    "CREATE INDEX IF NOT EXISTS songs_source_format ON songs(source, format, artist, size);"
    "CREATE INDEX IF NOT EXISTS songs_source_artist ON songs(source, artist, format, size);"
    "CREATE TABLE IF NOT EXISTS source_new(source TEXT NOT NULL, day INTEGER NOT NULL, n INTEGER NOT NULL, PRIMARY KEY(source, day)) WITHOUT ROWID;";

/* I838: the majority format of a list item (items.c sel_db_majority_format_cached) with the change key it was computed at. Before this the
 * answer lived in a 128-slot memory cache stamped with sqlite3_total_changes64, so any write (a play, a pin, the browse cache) emptied
 * it and the next Sources reply rescanned all 516 000 Modland paths on the library worker (seconds). No trigger (I577 heap budget). */
static const char SCHEMA_V15[] =
    "CREATE TABLE IF NOT EXISTS item_formats(kind INTEGER NOT NULL, key TEXT NOT NULL, stamp INTEGER NOT NULL, fmt TEXT NOT NULL,"
    " PRIMARY KEY(kind, key)) WITHOUT ROWID;";

/* I848a: double-clicking a song froze the UI for 5.9 s on 644k songs. OPEN asks SEL_BEST_SOURCE (duplicates.c op_best) for the twin sources
 * of the song: "songs with this md5" had no index (full scan of songs) and hash_for_open's "key = ? OR (source = 'local' AND path = ?)"
 * had no path index (the OR branch scanned every local row). songs_md5 is partial (md5 <> ''): most rows have no md5 yet, so it stays small,
 * and the queries repeat `md5 <> ''` so the planner may use it. songs_source_path serves the path branch. */
static const char SCHEMA_V16[] =
    "CREATE INDEX IF NOT EXISTS songs_md5 ON songs(md5) WHERE md5 <> '';"
    "CREATE INDEX IF NOT EXISTS songs_source_path ON songs(source, path);";

/* I894a6: per-source sync state (a source's own delta bookkeeping, e.g. the DLNA SystemUpdateID and walked container list).
 * It describes the rows of the source, so it lives and dies with them: when the last songs row of a source goes, source_songs
 * drops that source's row and this trigger drops its state. A db reset or another db therefore never carries a state that
 * claims rows which are not there. */
static const char SCHEMA_V17[] =
    "CREATE TABLE IF NOT EXISTS source_state(source TEXT NOT NULL, key TEXT NOT NULL, value BLOB NOT NULL,"
    " PRIMARY KEY(source, key)) WITHOUT ROWID;"
    "CREATE TRIGGER IF NOT EXISTS source_songs_state_ad AFTER DELETE ON source_songs BEGIN "
    "DELETE FROM source_state WHERE source = old.source;"
    "END;";

/* I1094a: maintained duplicate groups. dup_of: NULL on a unique song and on the best copy, else the best copy's key; dup_members: group size.
 * dup_pick holds the user's "Use This Copy" per md5. migrate_steps ends v18 with sel_dup_rebuild (bounded slices, I1094b) so an existing
 * library comes up resolved on every heap tier. */
static const char SCHEMA_V18_COLUMNS[] =
    "ALTER TABLE songs ADD COLUMN dup_of TEXT;"
    "ALTER TABLE songs ADD COLUMN dup_members INTEGER NOT NULL DEFAULT 1;";
static const char SCHEMA_V18[] =
    "CREATE INDEX IF NOT EXISTS songs_dup_of ON songs(dup_of) WHERE dup_of IS NOT NULL;"
    "CREATE TABLE IF NOT EXISTS dup_pick(md5 TEXT PRIMARY KEY, key TEXT NOT NULL) WITHOUT ROWID;";

/* I1231b: the live search result cache, one row per (source, normalised query); `at` is the unix time of the answer, `used` a
 * use counter (least recently used goes first past the cap). A source's rows drop with its last source_songs row, like source_state. */
static const char SCHEMA_V19[] =
    "CREATE TABLE IF NOT EXISTS search_cache(source TEXT NOT NULL, query TEXT NOT NULL, at INTEGER NOT NULL, used INTEGER NOT NULL,"
    " hits BLOB NOT NULL, PRIMARY KEY(source, query)) WITHOUT ROWID;"
    "CREATE INDEX IF NOT EXISTS search_cache_used ON search_cache(used);"
    "CREATE TRIGGER IF NOT EXISTS source_songs_search_cache_ad AFTER DELETE ON source_songs BEGIN "
    "DELETE FROM search_cache WHERE source = old.source;"
    "END;";

/* I1400c: Home's Recently Played / New This Week / From your library lists filter and order songs on `added` alone; without an index
 * each scanned all 672k rows on the single library worker (0.8 s warm per list), and a search typed in the first seconds waited behind
 * them. One plain index: range scan in 30 ms, built once in 3.7 s on 672k songs, about 10 MB. */
static const char SCHEMA_V20[] = "CREATE INDEX IF NOT EXISTS songs_added ON songs(added);";

/* I1267: Demozoo stills cached before the platform filter may show another platform's production. Drop every song-keyed Demozoo row (they hang
 * off the id of a 'dz_key' row, no albums row) so the songs resolve again, now with the platform asked. Data only: SCHEMA_FINAL is unchanged. */
static const char SCHEMA_V21[] =
    "DELETE FROM artwork WHERE album_id IN (SELECT album_id FROM artwork WHERE kind = 'dz_key');";

/* I1417: the artist page matches s.artist = ?1 COLLATE NOCASE (search dedupes artists case-folded, so "Mortimer Twang" and "mortimer twang"
 * are one page); this index serves that lookup. I1418: AMP hits cached with an empty title are dropped so they refetch with the module name. */
static const char SCHEMA_V22[] =
    "CREATE INDEX IF NOT EXISTS songs_artist_nocase ON songs(artist COLLATE NOCASE, added);"
    "DELETE FROM search_cache WHERE source = 'amp';";

/* I1432: ratings replace likes. Every liked song without a rating becomes 5 stars (synced 1: a migrated rating is not pushed to
 * DEViLBOX), a rated one keeps its rating; the liked rows go. Data only: the empty `liked` table stays, SCHEMA_FINAL is unchanged. */
static const char SCHEMA_V23[] =
    "INSERT OR IGNORE INTO ratings(key, rating, synced) SELECT key, 5, 1 FROM liked;"
    "DELETE FROM liked;";

/* I774m: UADE key (xxh32 of the file, filled by the idle duplicates pass), channel count and publisher, filled from the bake files (D2). */
static const char SCHEMA_V24[] =
    "ALTER TABLE songs ADD COLUMN uade_key TEXT;"
    "ALTER TABLE songs ADD COLUMN channels INTEGER NOT NULL DEFAULT 0;"
    "ALTER TABLE songs ADD COLUMN publisher TEXT;";

/* I774p: sample/instrument names and song message for the `text:` term, filled by the idle pass. One row per scanned song
 * (empty text when the player supplies none), so the pass can tell done from not yet looked at. */
static const char SCHEMA_V25[] =
    "CREATE VIRTUAL TABLE song_strings USING fts5(key UNINDEXED, text);";

/* I1465a: the meta key of a song (user.c sel_meta_key), cached so the title twin query runs once per song. */
static const char SCHEMA_V26[] =
    "CREATE TABLE IF NOT EXISTS song_meta_key(key TEXT PRIMARY KEY, meta_key TEXT NOT NULL, route INTEGER NOT NULL) WITHOUT ROWID;";

/* I1465c (design D7a): SID stills scraped before I1468a may show other productions. Drop the stills and their bookkeeping of every album that holds a
 * DeepSID answer (ds_file, ds_csdb) or the SID rotation marker (dz_more, dz_more2); dz_step finds no cover next play and fetches the own-release stills.
 * The ds_* answers stay (no refetch), and so do CSDb thumbnail covers and dz_video. Data only: SCHEMA_FINAL is unchanged. */
static const char SCHEMA_V27[] =
    "DELETE FROM artwork WHERE (kind IN ('cover', 'dz1', 'dz2', 'dz3', 'dz4', 'dz5', 'dz6', 'dz7', 'dz_key', 'dz_more', 'dz_more2', 'dz_miss'))"
    " AND album_id IN (SELECT album_id FROM artwork WHERE kind IN ('ds_file', 'ds_csdb', 'dz_more', 'dz_more2'));";

/* I1521a (design 2026-11-25-i1521-source-browse sections 3-4): browse by year, group (publisher), album and sound chip. chip holds the SID
 * model (6581, 8580) or the VGM chips, written at sync. The partial indexes keep the levels windowed; every drill query repeats the WHERE
 * condition so the planner can pick them. */
static const char SCHEMA_V28[] =
    "ALTER TABLE songs ADD COLUMN chip TEXT;"
    "CREATE INDEX IF NOT EXISTS songs_source_year ON songs(source, year, artist, size) WHERE year>0;"
    "CREATE INDEX IF NOT EXISTS songs_source_publisher ON songs(source, publisher, artist, size) WHERE publisher<>'';"
    "CREATE INDEX IF NOT EXISTS songs_source_album ON songs(source, album, artist, size) WHERE album<>'';"
    "CREATE INDEX IF NOT EXISTS songs_source_chip ON songs(source, chip, artist, size) WHERE chip<>'';";

/* I285n2a (design 2026-11-25-i285n2-merge-saved-row section 1): sticker `origin` on a saved file key holds the online song key; this partial index
 * answers the reverse lookup (online key to file key). No column, no ALTER. */
static const char SCHEMA_V29[] = "CREATE INDEX IF NOT EXISTS stickers_origin ON stickers(value) WHERE name='origin';";

/* I1521a-CHIPCOL (design 2026-11-25-i1521-source-browse section 6): the chip level reads chip.<Name> stickers, so songs.chip (V28) is
 * dead; its index goes first (DROP COLUMN refuses an indexed column). stickers_name answers the chip drill's name GLOB/= lookups. */
static const char SCHEMA_V30[] = "DROP INDEX IF EXISTS songs_source_chip;"
                                 "ALTER TABLE songs DROP COLUMN chip;"
                                 "CREATE INDEX IF NOT EXISTS stickers_name ON stickers(name);";

/* I1443: the HVSC sync writes C64 artist, group and year from the server credits file (I1443b) only when it runs, and a library synced before
 * that waits library.sync_stale_days (30) for the next offer, so its DEMOS songs stay Unknown. Forget the last HVSC sync time once so the
 * sync is offered on the next launch. Data only: SCHEMA_FINAL is unchanged. */
static const char SCHEMA_V31[] = "DELETE FROM meta WHERE key = 'sync.hvsc';";

/* I1389-8C4F: playlist entries written before I1300 (fa0f01639, 2026-11-10: Hippo .prg sync, lazy open, PLAYLIST_IMPORT) kept the raw
 * URL (`http://ftp.modland.com/pub/modules/...`, `http://hvsc.c64.org/download/C64Music/...`). Such a key joins no songs row, so every
 * UI titled the row with the URL host ("ftp.modland.com", sel_radio_stream_title) instead of song and author, and a filled Hippo
 * playlist is never refilled. The step is C (rekey_url_entries, run by migration_apply): the URL is mapped by the one mapper,
 * sel_song_key_of_url, percent decoding included. Data only: SCHEMA_FINAL is unchanged. */
static const char SCHEMA_V32[] = "";

/* I1392a/c/o-8C4F: the Genres page groups songs by songs.genre. genre_prov says which writer set it, so a weaker guess never
 * replaces a stronger answer: 0 none, 1 format-family fallback ("Amiga", "C64", "Chip"), 2 DEViLBOX lookup, 3 source or file tag.
 * A user edit (sticker tag.genre) outranks all of them through SEL_SONG_TAG_KEEP_AT. Genres already stored came from the lookup or a
 * user edit, so they start at 2. songs_genre is partial: the group-by and the genre collection read only tagged rows. */
static const char SCHEMA_V33_COLUMN[] = "ALTER TABLE songs ADD COLUMN genre_prov INTEGER NOT NULL DEFAULT 0;";
static const char SCHEMA_V33[] = "UPDATE songs SET genre_prov = 2 WHERE IFNULL(genre, '') <> '';"
                                 "CREATE INDEX IF NOT EXISTS songs_genre ON songs(genre COLLATE NOCASE, source, artist) WHERE genre<>'';";

/* PSID-PLAY-8C4F (Johan 2026-12-05, "Rekey to HVSC once"): Modland removed pub/modules/PlaySID (HTTP 404), so every entry keyed
 * `modland:pub/modules/PlaySID/...` fails to open. The step is C (rekey_playsid, run by migration_apply): each such key in the user tables
 * becomes its HVSC twin (sel_playsid_hvsc_key, title + composer); an unmatched key stays and shows as unplayable. Data only: SCHEMA_FINAL
 * is unchanged. */
static const char SCHEMA_V34[] = "";

/* GRID-SLOW-8C4F: every album lookup (search meta albums.id, art finds, the album triggers) matches albums by name and artist; with no
 * index each was a scan of the albums table, so the Grid's library search on 794k songs and 58k albums took about 2.5 minutes. */
static const char SCHEMA_V35[] = "CREATE INDEX IF NOT EXISTS albums_name ON albums(name, artist);";

/* GENRE-CHIP-8C4F (Johan 2026-12-07, "genre lists only amiga and c64"): the Hippo and UHC syncs stored a source genre as the sticker
 * "genre" before I1392a mapped it into songs.genre, and an unchanged listing never re-syncs, so those genres (9150 songs; 2 genres became 64 in
 * Johan's library) never reached the Genres chip. Back-fill them at rank 3 under the same rule as the sync (scan.c sel_library_annotate):
 * not over a user edit (tag.genre), not over a stronger rank. Data only: SCHEMA_FINAL is unchanged. 0.8 s on a 800k-song copy. */
static const char SCHEMA_V36[] = "UPDATE songs SET genre = (SELECT value FROM stickers k WHERE k.key = songs.key AND k.name = 'genre'), genre_prov = 3"
                                 " WHERE genre_prov <= 3 AND key IN (SELECT key FROM stickers WHERE name = 'genre' AND IFNULL(value, '') <> '')"
                                 " AND NOT EXISTS(SELECT 1 FROM stickers u WHERE u.key = songs.key AND u.name = 'tag.genre');";

/* v37 SNAPPY-SUMMARY-SCHEMA (design thoughts/spot/designs/chip-snappy-8c4f.md): the Artists, Albums and Formats chips as maintained
 * tables, the v7 composers / v8 source_songs pattern, so a chip read is a walk of a small table instead of a GROUP BY over every song.
 *   format_items(format, n)                           one row per songs.format <> ''.
 *   album_items(name, artist_key, n, added_max, fmt)  one row per albums key: songs.album <> '', artist_key = IFNULL(artist,''),
 *                                                     the albums row is artist IS NULLIF(artist,''), so the two map 1:1 (no IS join).
 *   artist_spellings(name, n, added_max, pk)          one row per songs.artist <> '' spelling.
 *   artist_items(pk, name, n, added_max, fmt)         one row per person: the spellings with one sel_person key, named by the best
 *                                                     spelling (proper case first, then most songs, then name, like items.c PART_ARTIST).
 * No trigger calls sel_person: it is an app function, and the sqlite3 CLI (69 ctest scripts, users' own tools) writes songs without it.
 * A new spelling or composer gets pk NULL; SEL_SQL_SETTLE_PERSONS (run by the migration and before a person read) fills it, and the
 * artist_spellings triggers fold the spelling into its artist_items row. fmt NULL = majority format not known yet (the reader fills it).
 * One insert, one delete and one update trigger on songs for all three tables: every UPDATE trigger program on songs costs heap on the
 * 512 KB tier (I577). The update adds the new row before it drops the old, so an unchanged artist never empties its spelling (which would
 * lose its pk). The backfill is one GROUP BY per table on an existing covering index (songs_artist_added, songs_album) and the v8 per-row
 * upsert for formats: no sorter, no new index on songs. */
#define V37_PROPER(x) "(" x " GLOB '*[A-Z]*' AND " x " NOT GLOB '*[_,]*')"
#define V37_ADD(r) \
    "INSERT INTO format_items(format, n) SELECT " r ".format, 1 WHERE " r ".format <> '' ON CONFLICT(format) DO UPDATE SET n = n + 1;" \
    "INSERT INTO album_items(name, artist_key, n, added_max) SELECT " r ".album, IFNULL(" r ".artist,''), 1, IFNULL(" r ".added,0)" \
    " WHERE " r ".album <> '' ON CONFLICT(name, artist_key) DO UPDATE SET n = n + 1, added_max = MAX(added_max, excluded.added_max)," \
    " fmt = NULL;" \
    "INSERT INTO artist_spellings(name, n, added_max) SELECT " r ".artist, 1, IFNULL(" r ".added,0) WHERE " r ".artist <> ''" \
    " ON CONFLICT(name) DO UPDATE SET n = n + 1, added_max = MAX(added_max, excluded.added_max);"
#define V37_DROP(r) \
    "UPDATE format_items SET n = n - 1 WHERE format = " r ".format;" \
    "DELETE FROM format_items WHERE format = " r ".format AND n <= 0;" \
    "UPDATE album_items SET n = n - 1, fmt = NULL, added_max = IFNULL((SELECT MAX(added) FROM songs WHERE album = " r ".album" \
    " AND IFNULL(artist,'') = IFNULL(" r ".artist,'')),0) WHERE name = " r ".album AND artist_key = IFNULL(" r ".artist,'');" \
    "DELETE FROM album_items WHERE name = " r ".album AND artist_key = IFNULL(" r ".artist,'') AND n <= 0;" \
    "UPDATE artist_spellings SET n = n - 1, added_max = IFNULL((SELECT MAX(added) FROM songs WHERE artist = " r ".artist),0)" \
    " WHERE name = " r ".artist;" \
    "DELETE FROM artist_spellings WHERE name = " r ".artist AND n <= 0;"
/* Recomputes the artist_items row of person key k from its spellings (a few rows, on artist_spellings_pk).
 * BUDGET-ARTISTS-COLD-8C4F: likelihood() pins the artist_spellings_pk seek. An ANALYZE taken while the spellings still had pk NULL
 * (a fresh import, testgen, the items budget test) records one pk value for every row, so the planner priced pk = k at all rows and
 * scanned artist_spellings twice per settled spelling: 25 000 new spellings x 2 scans of 25 000 rows held the first Artists read
 * for 86 s instead of 0.5 s. INDEXED BY is not allowed in a trigger; the hint is. */
#define V37_PERSON(k) \
    "DELETE FROM artist_items WHERE pk = " k " AND NOT EXISTS (SELECT 1 FROM artist_spellings WHERE pk = " k ");" \
    "INSERT INTO artist_items(pk, name, n, added_max) SELECT pk, (SELECT b.name FROM artist_spellings b WHERE likelihood(b.pk = " k \
    ", 0.001) ORDER BY " V37_PROPER("b.name") " DESC, b.n DESC, b.name LIMIT 1), SUM(n), MAX(added_max) FROM artist_spellings" \
    " WHERE likelihood(pk = " k ", 0.001) GROUP BY pk ON CONFLICT(pk) DO UPDATE SET name = excluded.name, n = excluded.n," \
    " added_max = excluded.added_max, fmt = NULL;"
#define V37_TABLES \
    "CREATE TABLE format_items(format TEXT PRIMARY KEY, n INTEGER NOT NULL) WITHOUT ROWID;" \
    "CREATE INDEX format_items_by_n ON format_items(n DESC, format);" \
    "CREATE TABLE album_items(name TEXT NOT NULL, artist_key TEXT NOT NULL, n INTEGER NOT NULL, added_max INTEGER NOT NULL, fmt TEXT," \
    " PRIMARY KEY(name, artist_key)) WITHOUT ROWID;" \
    "CREATE INDEX album_items_sort ON album_items(name COLLATE NOCASE, artist_key);" \
    "CREATE TABLE artist_spellings(name TEXT PRIMARY KEY, n INTEGER NOT NULL, added_max INTEGER NOT NULL, pk TEXT) WITHOUT ROWID;" \
    "CREATE INDEX artist_spellings_pk ON artist_spellings(pk);" \
    "CREATE TABLE artist_items(pk TEXT PRIMARY KEY, name TEXT NOT NULL, n INTEGER NOT NULL, added_max INTEGER NOT NULL, fmt TEXT)" \
    " WITHOUT ROWID;" \
    "CREATE INDEX artist_items_sort ON artist_items(name COLLATE NOCASE, pk);" \
    "CREATE INDEX composers_pk ON composers(pk);"
/* Three trigger strings: each SQL literal must stay under C99's 4095 characters (-Woverlength-strings). */
#define V37_SONGS_TRIGGERS \
    "CREATE TRIGGER songs_items_ai AFTER INSERT ON songs BEGIN " V37_ADD("new") "END;" \
    "CREATE TRIGGER songs_items_ad AFTER DELETE ON songs BEGIN " V37_DROP("old") "END;"
#define V37_UPDATE_TRIGGER \
    "CREATE TRIGGER songs_items_au AFTER UPDATE OF album, artist, added, format ON songs WHEN new.album IS NOT old.album" \
    " OR new.artist IS NOT old.artist OR new.added IS NOT old.added OR new.format IS NOT old.format BEGIN " \
    V37_ADD("new") V37_DROP("old") "END;"
#define V37_PERSON_TRIGGERS \
    "CREATE TRIGGER artist_spellings_au AFTER UPDATE ON artist_spellings WHEN new.pk IS NOT NULL BEGIN " V37_PERSON("new.pk") "END;" \
    "CREATE TRIGGER artist_spellings_ad AFTER DELETE ON artist_spellings WHEN old.pk IS NOT NULL BEGIN " V37_PERSON("old.pk") "END;"
#define V37_PERSON_PK(x) "IFNULL(NULLIF(sel_person(" x "),'')," x ")"
const char SEL_SQL_SETTLE_PERSONS[] = "UPDATE artist_spellings SET pk = " V37_PERSON_PK("name") " WHERE pk IS NULL;"
                                      "UPDATE composers SET pk = " V37_PERSON_PK("canon") " WHERE pk IS NULL;";
static const char SCHEMA_V37_BACKFILL[] =
    "ALTER TABLE composers ADD COLUMN pk TEXT;" V37_TABLES
    "INSERT INTO format_items(format, n) SELECT format, 1 FROM songs WHERE format <> '' ON CONFLICT(format) DO UPDATE SET n = n + 1;"
    "INSERT INTO album_items(name, artist_key, n, added_max) SELECT album, IFNULL(artist,''), COUNT(*), MAX(added) FROM songs"
    " WHERE album <> '' GROUP BY album, artist ON CONFLICT(name, artist_key) DO UPDATE SET n = n + excluded.n,"
    " added_max = MAX(added_max, excluded.added_max);"
    "INSERT INTO artist_spellings(name, n, added_max) SELECT artist, COUNT(*), MAX(added) FROM songs WHERE artist <> '' GROUP BY artist;"
    "UPDATE artist_spellings SET pk = " V37_PERSON_PK("name") ";"
    "UPDATE composers SET pk = " V37_PERSON_PK("canon") ";"
    "INSERT INTO artist_items(pk, name, n, added_max) SELECT pk, (SELECT b.name FROM artist_spellings b WHERE b.pk = s.pk ORDER BY "
    V37_PROPER("b.name") " DESC, b.n DESC, b.name LIMIT 1), SUM(n), MAX(added_max) FROM artist_spellings s GROUP BY pk;" V37_PERSON_TRIGGERS;
static const char SCHEMA_V37_UPDATE[] = V37_UPDATE_TRIGGER;
static const char SCHEMA_V37[] = V37_SONGS_TRIGGERS;
/* v38 BUDGET-ARTISTS-COLD-8C4F: the person triggers again, with the planner hint in V37_PERSON (a stored trigger keeps its old text). */
static const char SCHEMA_V38[] = "DROP TRIGGER artist_spellings_au;DROP TRIGGER artist_spellings_ad;" V37_PERSON_TRIGGERS;
/* v39 RADIO-CHIP-STATIONS-8C4F: stations synced before stored "country - tags" as artist; its link ate double-clicks.
 * A re-sync keeps an old artist when the new one is empty (scan.c), so the rows are cleared here once. */
static const char SCHEMA_V39[] = "UPDATE songs SET artist = '' WHERE source = 'radiobrowser' AND artist <> '';";

/* DRIFT GUARD: every entry added here must be mirrored in SCHEMA_FINAL (below); ctest library-schema-final fails otherwise. */
static const char* const g_migrations[] = {SCHEMA_V1, SCHEMA_V2, SCHEMA_V3, SCHEMA_V4, SCHEMA_V5, SCHEMA_V6,
                                           SCHEMA_V7, SCHEMA_V8, SCHEMA_V9, SCHEMA_V10, SCHEMA_V11,
                                           SCHEMA_V12, SCHEMA_V13, SCHEMA_V14, SCHEMA_V15, SCHEMA_V16, SCHEMA_V17, SCHEMA_V18,
                                           SCHEMA_V19, SCHEMA_V20, SCHEMA_V21, SCHEMA_V22, SCHEMA_V23, SCHEMA_V24, SCHEMA_V25, SCHEMA_V26, SCHEMA_V27, SCHEMA_V28, SCHEMA_V29, SCHEMA_V30, SCHEMA_V31, SCHEMA_V32, SCHEMA_V33, SCHEMA_V34, SCHEMA_V35, SCHEMA_V36, SCHEMA_V37, SCHEMA_V38, SCHEMA_V39};

#define MIGRATION_COUNT ((int)(sizeof g_migrations / sizeof g_migrations[0]))

int sel_schema_version(sqlite3* db) {
    sqlite3_stmt* st = NULL;
    int v = -1;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            v = sqlite3_column_int(st, 0);
        }
    }
    sqlite3_finalize(st);
    return v;
}

static void migrate_failed(sqlite3* db, const sel_host* host, int version, const char* step) {
    char msg[160];

    snprintf(msg, sizeof msg, "library schema migration to v%d failed at %s: %s (code %d)", version, step, sqlite3_errmsg(db),
             sqlite3_extended_errcode(db));
    if (host != NULL && host->log != NULL) {
        host->log(host, SEL_LOG_ERROR, msg);
    } else {
        fprintf(stderr, "[ERROR] %s\n", msg);
    }
}

static int g_trace;
static uint32_t g_trace_t0;

void sel_library_trace_enable(int on) {
    g_trace = on;
}

void sel_library_trace(const sel_host* host, const char* what, int n) {
    if (g_trace && host != NULL && host->clock_ms != NULL) {
        uint32_t now = host->clock_ms(host);
        fprintf(stderr, "trace lib dt_ms=%u %s %d\n", (unsigned)(g_trace_t0 == 0 ? 0 : now - g_trace_t0), what, n);
        fflush(stderr);
        g_trace_t0 = now;
    }
}

/* I625a8b: every ALTER TABLE ADD COLUMN reloads the whole schema: 721 ms each at v18 on a 68020 (rig trace), 1.4 s for the two dup columns,
 * against 10 ms for the rebuild itself. SCHEMA_V1 now creates the columns with songs, so only a database made before that (user_version
 * 17 without them) runs the ALTERs. */
static int has_dup_columns(sqlite3* db) {
    sqlite3_stmt* st = NULL;
    int n = 0;

    if (sqlite3_prepare_v2(db, "SELECT count(*) FROM pragma_table_info('songs') WHERE name IN ('dup_of', 'dup_members')", -1, &st, NULL) ==
            SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW) {
        n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return n == 2;
}

/* V33 adds genre_prov only when songs lacks it: a file stepped back from SCHEMA_FINAL, or a half-applied v33, already has it. */
static int has_genre_prov(sqlite3* db) {
    sqlite3_stmt* st = NULL;
    int n = 0;

    if (sqlite3_prepare_v2(db, "SELECT count(*) FROM pragma_table_info('songs') WHERE name = 'genre_prov'", -1, &st, NULL) == SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW) {
        n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return n == 1;
}

/* One migration's statements (v18 also recomputes the duplicate groups); the caller owns the transaction. */
/* V32: every playlist entry keyed by a known-host URL gets its source key (SCHEMA_V32). */
static int rekey_url_entries(sqlite3* db) {
    sqlite3_stmt* sel = NULL;
    sqlite3_stmt* upd = NULL;
    int rc = sqlite3_prepare_v2(db,
                                "SELECT playlist_id, pos, key FROM playlist_entries WHERE key LIKE 'http%://ftp.modland.com/%'"
                                " OR key LIKE 'ftp://ftp.modland.com/%' OR key LIKE 'http%://hvsc.c64.org/download/C64Music/%'",
                                -1, &sel, NULL);

    if (rc == SQLITE_OK) rc = sqlite3_prepare_v2(db, "UPDATE playlist_entries SET key=?3 WHERE playlist_id=?1 AND pos=?2", -1, &upd, NULL);
    while (rc == SQLITE_OK && sqlite3_step(sel) == SQLITE_ROW) {
        char key[SEL_SONG_KEY_MAX];
        const char* url = (const char*)sqlite3_column_text(sel, 2);

        if (url == NULL || !sel_song_key_of_url(url, key, sizeof key) || strcmp(key, url) == 0) continue;
        sqlite3_reset(upd);
        sqlite3_bind_int64(upd, 1, sqlite3_column_int64(sel, 0));
        sqlite3_bind_int64(upd, 2, sqlite3_column_int64(sel, 1));
        sqlite3_bind_text(upd, 3, key, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(upd) != SQLITE_DONE) rc = SQLITE_ERROR;
    }
    sqlite3_finalize(sel);
    sqlite3_finalize(upd);
    return rc == SQLITE_OK;
}

/* V34: every user-table key `modland:pub/modules/PlaySID/...` gets its HVSC twin (SCHEMA_V34). OR IGNORE: a table keyed by song that
 * already holds the twin keeps its row and the dead one stays. One log line counts matched and unmatched keys. */
static int rekey_playsid(sqlite3* db, const sel_host* host) {
    static const char* const tables[] = {"playlist_entries", "liked", "kept", "ratings", "history", "cues", "notes", "flags", "stickers"};
    sqlite3_stmt* sel = NULL;
    int rc = sqlite3_prepare_v2(db,
                                "SELECT key FROM playlist_entries WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM liked WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM kept WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM ratings WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM history WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM cues WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM notes WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM flags WHERE key LIKE 'modland:pub/modules/PlaySID/%'"
                                " UNION SELECT key FROM stickers WHERE key LIKE 'modland:pub/modules/PlaySID/%'",
                                -1, &sel, NULL);
    int matched = 0, unmatched = 0;

    while (rc == SQLITE_OK && sqlite3_step(sel) == SQLITE_ROW) {
        char hv[SEL_SONG_KEY_MAX];
        const char* old = (const char*)sqlite3_column_text(sel, 0);
        size_t t;

        if (old == NULL || !sel_playsid_hvsc_key(db, old, strlen(old), hv, sizeof hv)) {
            unmatched++;
            continue;
        }
        matched++;
        for (t = 0; rc == SQLITE_OK && t < sizeof tables / sizeof tables[0]; t++) {
            char sql[96];
            sqlite3_stmt* upd = NULL;

            sqlite3_snprintf((int)sizeof sql, sql, "UPDATE OR IGNORE %s SET key=?2 WHERE key=?1", tables[t]);
            rc = sqlite3_prepare_v2(db, sql, -1, &upd, NULL);
            if (rc == SQLITE_OK) {
                sqlite3_bind_text(upd, 1, old, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(upd, 2, hv, -1, SQLITE_TRANSIENT);
                if (sqlite3_step(upd) != SQLITE_DONE) rc = SQLITE_ERROR;
            }
            sqlite3_finalize(upd);
        }
    }
    sqlite3_finalize(sel);
    if (matched + unmatched > 0 && host != NULL && host->log != NULL) {
        char msg[96];

        snprintf(msg, sizeof msg, "library v34: PlaySID keys rekeyed to HVSC matched=%d unmatched=%d", matched, unmatched);
        host->log(host, SEL_LOG_INFO, msg);
    }
    return rc == SQLITE_OK;
}

static int migration_apply(sqlite3* db, const sel_host* host, int index) {
    if (index + 1 == 34) return rekey_playsid(db, host);
    if (index + 1 == 32) return rekey_url_entries(db);
    if (index + 1 == 33 && !has_genre_prov(db) && sqlite3_exec(db, SCHEMA_V33_COLUMN, NULL, NULL, NULL) != SQLITE_OK) return 0;
    if (index + 1 == 37 && (sqlite3_exec(db, SCHEMA_V37_BACKFILL, NULL, NULL, NULL) != SQLITE_OK ||
                            sqlite3_exec(db, SCHEMA_V37_UPDATE, NULL, NULL, NULL) != SQLITE_OK))
        return 0;
    if (index + 1 == 18 && !has_dup_columns(db) && sqlite3_exec(db, SCHEMA_V18_COLUMNS, NULL, NULL, NULL) != SQLITE_OK) return 0;
    return sqlite3_exec(db, g_migrations[index], NULL, NULL, NULL) == SQLITE_OK && (index + 1 != 18 || sel_dup_rebuild(db) == SQLITE_OK);
}

/* I625a8: a database with user_version 0 has nothing to protect, so all migrations run in ONE transaction and one COMMIT
 * (one journal create, sync and delete). The per-version commits of an upgrade cost 18 journal cycles on the 68020 IDE disk. */
static int migrate_chain_fresh(sqlite3* db, const sel_host* host) {
    char pragma[40];
    int i;

    if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK) {
        migrate_failed(db, host, 1, "BEGIN");
        return 0;
    }
    for (i = 0; i < MIGRATION_COUNT; i++) {
        if (!migration_apply(db, host, i)) {
            migrate_failed(db, host, i + 1, "statements");
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
            return 0;
        }
        sel_library_trace(host, "migration applied v", i + 1);
    }
    sqlite3_snprintf((int)sizeof pragma, pragma, "PRAGMA user_version=%d", MIGRATION_COUNT);
    if (sqlite3_exec(db, pragma, NULL, NULL, NULL) != SQLITE_OK || sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
        migrate_failed(db, host, MIGRATION_COUNT, "COMMIT");
        sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        return 0;
    }
    sel_library_trace(host, "fresh migration committed", MIGRATION_COUNT);
    return 1;
}

/* I625a8c: the complete schema as the 18 migrations leave it, for a database with user_version 0. Every ALTER TABLE ADD COLUMN reloads
 * the whole schema (721 ms each on the 68020) and v1, v7, v12 rebuild tables, so a fresh library.db is created from this one script
 * instead: 65 statements, no ALTER. The fts5 shadow tables (song_fts_*) are created by CREATE VIRTUAL TABLE itself and are not listed.
 * DRIFT GUARD: a migration appended to g_migrations MUST be mirrored here; the ctest library-schema-final compares the result of this
 * script with the chain (sqlite_master, columns, indexes, seeded rows) and fails on any difference. Derived from the chain with
 * `schema_final_test --dump`, formatting untouched. Kept as an array of statements: one string literal over 4095 characters is not C99. */
static const char* const SCHEMA_FINAL[] = {
    "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID;",
    "CREATE TABLE files(source TEXT NOT NULL, path TEXT NOT NULL, format TEXT, artist TEXT, album TEXT, name TEXT, hidden INTEGER NOT NULL DEFAULT 0, md5 TEXT, size INTEGER, PRIMARY KEY(source, path)) WITHOUT ROWID;",
    "CREATE TABLE songs(id INTEGER PRIMARY KEY, key TEXT NOT NULL UNIQUE, source TEXT NOT NULL, path TEXT NOT NULL, name TEXT, artist TEXT, album TEXT, format TEXT, year INTEGER, genre TEXT, duration_ms INTEGER, loudness_gain INTEGER, md5 TEXT, size INTEGER, added INTEGER NOT NULL DEFAULT 0, dup_of TEXT, dup_members INTEGER NOT NULL DEFAULT 1, loudness_prov INTEGER NOT NULL DEFAULT 0, uade_key TEXT, channels INTEGER NOT NULL DEFAULT 0, publisher TEXT, genre_prov INTEGER NOT NULL DEFAULT 0);",
    "CREATE TABLE albums(id INTEGER PRIMARY KEY, name TEXT NOT NULL, artist TEXT, year INTEGER, source TEXT);",
    "CREATE INDEX albums_name ON albums(name, artist);",
    "CREATE TABLE artwork(album_id INTEGER NOT NULL, kind TEXT NOT NULL, data BLOB, PRIMARY KEY(album_id, kind));",
    "CREATE TABLE history(id INTEGER PRIMARY KEY, key TEXT NOT NULL, played_at INTEGER NOT NULL, duration_ms INTEGER, skipped INTEGER NOT NULL DEFAULT 0, format TEXT);",
    "CREATE INDEX history_key ON history(key);",
    "CREATE TABLE liked(key TEXT PRIMARY KEY, at INTEGER NOT NULL) WITHOUT ROWID;",
    "CREATE TABLE kept(key TEXT PRIMARY KEY, at INTEGER NOT NULL) WITHOUT ROWID;",
    "CREATE TABLE ratings(key TEXT PRIMARY KEY, rating INTEGER NOT NULL, synced INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;",
    "CREATE TABLE cues(key TEXT NOT NULL, idx INTEGER NOT NULL, pos_ms INTEGER NOT NULL, label TEXT, PRIMARY KEY(key, idx)) WITHOUT ROWID;",
    "CREATE TABLE notes(key TEXT PRIMARY KEY, note TEXT NOT NULL) WITHOUT ROWID;",
    "CREATE TABLE flags(key TEXT PRIMARY KEY, wrong INTEGER NOT NULL DEFAULT 0, skip INTEGER NOT NULL DEFAULT 0, note TEXT) WITHOUT ROWID;",
    "CREATE TABLE stickers(key TEXT NOT NULL, name TEXT NOT NULL, value TEXT, PRIMARY KEY(key, name)) WITHOUT ROWID;",
    "CREATE TABLE genre_cache(key TEXT PRIMARY KEY, genre TEXT, fetched INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;",
    "CREATE TABLE pending_push(id INTEGER PRIMARY KEY, kind TEXT NOT NULL, key TEXT, payload TEXT, created INTEGER NOT NULL DEFAULT 0);",
    "CREATE TABLE folders(id INTEGER PRIMARY KEY, name TEXT NOT NULL, parent_id INTEGER REFERENCES folders(id));",
    "CREATE TABLE playlists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, folder_id INTEGER REFERENCES folders(id));",
    "CREATE TABLE playlist_entries(playlist_id INTEGER NOT NULL, pos INTEGER NOT NULL, key TEXT NOT NULL, PRIMARY KEY(playlist_id, pos)) WITHOUT ROWID;",
    "CREATE TABLE views(name TEXT PRIMARY KEY, query TEXT NOT NULL) WITHOUT ROWID;",
    "CREATE VIRTUAL TABLE song_fts USING fts5(name, artist, format, path, content='songs', content_rowid='id', prefix='2 3');",
    "CREATE TRIGGER songs_ai AFTER INSERT ON songs BEGIN INSERT INTO song_fts(rowid, name, artist, format, path) VALUES(new.id, new.name, new.artist, new.format, new.path);END;",
    "CREATE TRIGGER songs_ad AFTER DELETE ON songs BEGIN INSERT INTO song_fts(song_fts, rowid, name, artist, format, path) VALUES('delete', old.id, old.name, old.artist, old.format, old.path);END;",
    "CREATE TRIGGER songs_au AFTER UPDATE ON songs BEGIN INSERT INTO song_fts(song_fts, rowid, name, artist, format, path) VALUES('delete', old.id, old.name, old.artist, old.format, old.path); INSERT INTO song_fts(rowid, name, artist, format, path) VALUES(new.id, new.name, new.artist, new.format, new.path);END;",
    "CREATE VIRTUAL TABLE song_strings USING fts5(key UNINDEXED, text);",
    "CREATE TABLE songdb_cache(key TEXT PRIMARY KEY, authors TEXT, fetched INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;",
    "CREATE TABLE song_composers(song_key TEXT NOT NULL, canon TEXT NOT NULL, display TEXT NOT NULL, tag INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(song_key, canon)) WITHOUT ROWID;",
    "CREATE INDEX song_composers_canon ON song_composers(canon);",
    "CREATE VIEW stats_plays AS SELECT h.key AS key, strftime('%Y', h.played_at, 'unixepoch') AS period, COALESCE(h.duration_ms, 0) AS duration_ms, COALESCE(NULLIF(s.format, ''), 'Unknown') AS format, COALESCE(NULLIF(s.artist, ''), 'Unknown') AS artist FROM history h LEFT JOIN songs s ON s.key = h.key WHERE h.skipped = 0;",
    "CREATE VIEW stats_totals AS SELECT (SELECT COUNT(*) FROM songs) AS songs, (SELECT COUNT(*) FROM stats_plays) AS plays, (SELECT COALESCE(SUM(duration_ms), 0) FROM stats_plays) AS play_ms;",
    "CREATE VIEW stats_periods AS SELECT period, COUNT(*) AS plays, SUM(duration_ms) AS play_ms FROM stats_plays GROUP BY period;",
    "CREATE VIEW stats_format_counts AS SELECT period, format AS name, COUNT(*) AS plays FROM stats_plays GROUP BY period, format;",
    "CREATE VIEW stats_artist_counts AS SELECT period, artist AS name, COUNT(*) AS plays FROM stats_plays GROUP BY period, artist;",
    "CREATE VIEW stats_top_formats AS SELECT a.period AS period, a.name AS name, a.plays AS plays, (SELECT COUNT(*) FROM stats_format_counts b WHERE b.period = a.period  AND (b.plays > a.plays OR (b.plays = a.plays AND b.name < a.name))) + 1 AS rank FROM stats_format_counts a;",
    "CREATE VIEW stats_top_artists AS SELECT a.period AS period, a.name AS name, a.plays AS plays, (SELECT COUNT(*) FROM stats_artist_counts b WHERE b.period = a.period  AND (b.plays > a.plays OR (b.plays = a.plays AND b.name < a.name))) + 1 AS rank FROM stats_artist_counts a;",
    "CREATE TABLE composers(canon TEXT PRIMARY KEY, display TEXT NOT NULL, songs INTEGER NOT NULL, pk TEXT) WITHOUT ROWID;",
    "CREATE INDEX composers_by_name ON composers(display, canon, songs);",
    "CREATE TABLE composer_spellings(canon TEXT NOT NULL, display TEXT NOT NULL, n INTEGER NOT NULL, PRIMARY KEY(canon, display)) WITHOUT ROWID;",
    "CREATE TABLE composer_unknown(n INTEGER NOT NULL);",
    "CREATE TRIGGER song_composers_ai AFTER INSERT ON song_composers BEGIN INSERT INTO composer_spellings(canon, display, n) VALUES(new.canon, new.display, 1) ON CONFLICT(canon, display) DO UPDATE SET n = n + 1;INSERT INTO composers(canon, display, songs) VALUES(new.canon, new.display, 1) ON CONFLICT(canon) DO UPDATE SET songs = songs + 1, display = MIN(display, excluded.display);UPDATE composer_unknown SET n = n - 1 WHERE EXISTS (SELECT 1 FROM songs WHERE key = new.song_key) AND (SELECT COUNT(*) FROM song_composers WHERE song_key = new.song_key) = 1;END;",
    "CREATE TRIGGER song_composers_ad AFTER DELETE ON song_composers BEGIN UPDATE composer_spellings SET n = n - 1 WHERE canon = old.canon AND display = old.display;DELETE FROM composer_spellings WHERE canon = old.canon AND display = old.display AND n <= 0;UPDATE composers SET songs = songs - 1, display = COALESCE((SELECT MIN(display) FROM composer_spellings WHERE canon = old.canon), display) WHERE canon = old.canon;DELETE FROM composers WHERE canon = old.canon AND songs <= 0;UPDATE composer_unknown SET n = n + 1 WHERE EXISTS (SELECT 1 FROM songs WHERE key = old.song_key) AND NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = old.song_key);END;",
    "CREATE TRIGGER song_composers_au AFTER UPDATE OF canon, display ON song_composers BEGIN UPDATE composer_spellings SET n = n - 1 WHERE canon = old.canon AND display = old.display;DELETE FROM composer_spellings WHERE canon = old.canon AND display = old.display AND n <= 0;UPDATE composers SET songs = songs - 1, display = COALESCE((SELECT MIN(display) FROM composer_spellings WHERE canon = old.canon), display) WHERE canon = old.canon;DELETE FROM composers WHERE canon = old.canon AND songs <= 0;INSERT INTO composer_spellings(canon, display, n) VALUES(new.canon, new.display, 1) ON CONFLICT(canon, display) DO UPDATE SET n = n + 1;INSERT INTO composers(canon, display, songs) VALUES(new.canon, new.display, 1) ON CONFLICT(canon) DO UPDATE SET songs = songs + 1, display = MIN(display, excluded.display);END;",
    "CREATE TRIGGER songs_composers_ai AFTER INSERT ON songs BEGIN UPDATE composer_unknown SET n = n + 1 WHERE NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = new.key);END;",
    "CREATE TRIGGER songs_composers_ad AFTER DELETE ON songs BEGIN UPDATE composer_unknown SET n = n - 1 WHERE NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = old.key);END;",
    "CREATE TRIGGER songs_composers_au AFTER UPDATE OF key ON songs WHEN new.key <> old.key BEGIN UPDATE composer_unknown SET n = n - (NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = old.key)) + (NOT EXISTS (SELECT 1 FROM song_composers WHERE song_key = new.key));END;",
    "CREATE TABLE source_songs(source TEXT PRIMARY KEY, n INTEGER NOT NULL) WITHOUT ROWID;",
    "CREATE TRIGGER songs_source_ai AFTER INSERT ON songs BEGIN INSERT INTO source_songs(source, n) VALUES(new.source, 1) ON CONFLICT(source) DO UPDATE SET n = n + 1;END;",
    "CREATE TRIGGER songs_source_ad AFTER DELETE ON songs BEGIN UPDATE source_songs SET n = n - 1 WHERE source = old.source;DELETE FROM source_songs WHERE source = old.source AND n <= 0;END;",
    "CREATE TRIGGER songs_source_au AFTER UPDATE OF source ON songs WHEN new.source <> old.source BEGIN UPDATE source_songs SET n = n - 1 WHERE source = old.source;DELETE FROM source_songs WHERE source = old.source AND n <= 0;INSERT INTO source_songs(source, n) VALUES(new.source, 1) ON CONFLICT(source) DO UPDATE SET n = n + 1;END;",
    "CREATE TABLE opened(kind INTEGER NOT NULL, id TEXT NOT NULL, at INTEGER NOT NULL, PRIMARY KEY(kind, id)) WITHOUT ROWID;",
    "CREATE TRIGGER songs_album_ai AFTER INSERT ON songs BEGIN INSERT INTO albums(name, artist, source) SELECT new.album, NULLIF(new.artist,''), new.source WHERE new.album IS NOT NULL AND new.album <> '' AND NOT EXISTS (SELECT 1 FROM albums a WHERE a.name = new.album AND a.artist IS NULLIF(new.artist,'') AND (a.source IS NULL OR a.source = new.source));END;",
    "CREATE TRIGGER songs_album_au AFTER UPDATE OF album, artist ON songs BEGIN INSERT INTO albums(name, artist, source) SELECT new.album, NULLIF(new.artist,''), new.source WHERE new.album IS NOT NULL AND new.album <> '' AND NOT EXISTS (SELECT 1 FROM albums a WHERE a.name = new.album AND a.artist IS NULLIF(new.artist,'') AND (a.source IS NULL OR a.source = new.source));END;",
    "CREATE TRIGGER songs_album_ad AFTER DELETE ON songs BEGIN DELETE FROM artwork WHERE old.album IS NOT NULL AND album_id IN (SELECT a.id FROM albums a WHERE a.name = old.album AND a.artist IS NULLIF(old.artist,'') AND NOT EXISTS (SELECT 1 FROM songs o WHERE o.album = old.album AND NULLIF(o.artist,'') IS NULLIF(old.artist,'')));DELETE FROM albums WHERE old.album IS NOT NULL AND id IN (SELECT a.id FROM albums a WHERE a.name = old.album AND a.artist IS NULLIF(old.artist,'') AND NOT EXISTS (SELECT 1 FROM songs o WHERE o.album = old.album AND NULLIF(o.artist,'') IS NULLIF(old.artist,'')));END;",
    "CREATE INDEX songs_album ON songs(album, artist, added);",
    "CREATE INDEX songs_artist_added ON songs(artist, added);",
    "CREATE INDEX songs_artist_nocase ON songs(artist COLLATE NOCASE, added);",
    "CREATE INDEX songs_added ON songs(added);",
    "CREATE INDEX songs_source_format ON songs(source, format, artist, size);",
    "CREATE INDEX songs_source_artist ON songs(source, artist, format, size);",
    "CREATE INDEX songs_source_year ON songs(source, year, artist, size) WHERE year>0;",
    "CREATE INDEX songs_source_publisher ON songs(source, publisher, artist, size) WHERE publisher<>'';",
    "CREATE INDEX songs_source_album ON songs(source, album, artist, size) WHERE album<>'';",
    "CREATE INDEX stickers_origin ON stickers(value) WHERE name='origin';",
    "CREATE INDEX stickers_name ON stickers(name);",
    "CREATE INDEX songs_genre ON songs(genre COLLATE NOCASE, source, artist) WHERE genre<>'';",
    "CREATE TABLE source_new(source TEXT NOT NULL, day INTEGER NOT NULL, n INTEGER NOT NULL, PRIMARY KEY(source, day)) WITHOUT ROWID;",
    "CREATE TABLE item_formats(kind INTEGER NOT NULL, key TEXT NOT NULL, stamp INTEGER NOT NULL, fmt TEXT NOT NULL, PRIMARY KEY(kind, key)) WITHOUT ROWID;",
    "CREATE INDEX songs_md5 ON songs(md5) WHERE md5 <> '';",
    "CREATE INDEX songs_source_path ON songs(source, path);",
    "CREATE TABLE source_state(source TEXT NOT NULL, key TEXT NOT NULL, value BLOB NOT NULL, PRIMARY KEY(source, key)) WITHOUT ROWID;",
    "CREATE TRIGGER source_songs_state_ad AFTER DELETE ON source_songs BEGIN DELETE FROM source_state WHERE source = old.source;END;",
    "CREATE INDEX songs_dup_of ON songs(dup_of) WHERE dup_of IS NOT NULL;",
    "CREATE TABLE dup_pick(md5 TEXT PRIMARY KEY, key TEXT NOT NULL) WITHOUT ROWID;",
    "CREATE TABLE search_cache(source TEXT NOT NULL, query TEXT NOT NULL, at INTEGER NOT NULL, used INTEGER NOT NULL, hits BLOB NOT NULL, PRIMARY KEY(source, query)) WITHOUT ROWID;",
    "CREATE INDEX search_cache_used ON search_cache(used);",
    "CREATE TRIGGER source_songs_search_cache_ad AFTER DELETE ON source_songs BEGIN DELETE FROM search_cache WHERE source = old.source;END;",
    "CREATE TABLE song_meta_key(key TEXT PRIMARY KEY, meta_key TEXT NOT NULL, route INTEGER NOT NULL) WITHOUT ROWID;",
    V37_TABLES,
    V37_SONGS_TRIGGERS,
    V37_UPDATE_TRIGGER,
    V37_PERSON_TRIGGERS,
    /* seed: the v7 step counts songs without a composer, which is 0 on a fresh database */
    "INSERT INTO composer_unknown(n) VALUES(0)",
};
static int migrate_fresh(sqlite3* db, const sel_host* host) {
    char pragma[40];
    int i;

    if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK) {
        migrate_failed(db, host, 1, "BEGIN");
        return 0;
    }
    sqlite3_snprintf((int)sizeof pragma, pragma, "PRAGMA user_version=%d", MIGRATION_COUNT);
    for (i = 0; i < (int)(sizeof SCHEMA_FINAL / sizeof SCHEMA_FINAL[0]); i++) {
        if (sqlite3_exec(db, SCHEMA_FINAL[i], NULL, NULL, NULL) != SQLITE_OK) {
            migrate_failed(db, host, MIGRATION_COUNT, "SCHEMA_FINAL");
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
            return 0;
        }
    }
    sel_library_trace(host, "final schema created v", MIGRATION_COUNT);
    if (sqlite3_exec(db, pragma, NULL, NULL, NULL) != SQLITE_OK || sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
        migrate_failed(db, host, MIGRATION_COUNT, "COMMIT");
        sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        return 0;
    }
    sel_library_trace(host, "fresh migration committed", MIGRATION_COUNT);
    return 1;
}

/* I1162c: a database a newer Selecta already migrated is refused, and the caller can only say "cannot open the library database".
 * Say why, on the channel migrate_failed uses: a stale executable beside a newer app reads exactly like a lock failure otherwise. */
static void schema_refused(const sel_host* host, int version) {
    char msg[160];

    snprintf(msg, sizeof msg, "library schema v%d is newer than this build supports (v%d): this Selecta is out of date, rebuild or update it",
             version, MIGRATION_COUNT);
    if (host != NULL && host->log != NULL) {
        host->log(host, SEL_LOG_ERROR, msg);
    } else {
        fprintf(stderr, "[ERROR] %s\n", msg);
    }
}

static int migrate_steps(sqlite3* db, const sel_host* host) {
    int v;
    char pragma[40];
    int i;

    sel_library_trace(host, "user_version read begin", 0);
    v = sel_schema_version(db);
    sel_library_trace(host, "user_version read done", v);
    if (v < 0) { /* user_version unreadable: sel_schema_version already failed, nothing to migrate from */
        return 0;
    }
    if (v > MIGRATION_COUNT) { /* newer DB than this build: refuse, never downgrade, and say why */
        schema_refused(host, v);
        return 0;
    }
    sel_library_trace(host, "migrate begin from_version", v);
    if (v == 0) {
        return migrate_fresh(db, host);
    }
    for (i = v; i < MIGRATION_COUNT; i++) { /* an upgrade keeps one transaction per version: a half-applied step rolls back alone */
        if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK) {
            migrate_failed(db, host, i + 1, "BEGIN");
            return 0;
        }
        if (!migration_apply(db, host, i)) {
            migrate_failed(db, host, i + 1, "statements");
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
            return 0;
        }
        sqlite3_snprintf((int)sizeof pragma, pragma, "PRAGMA user_version=%d", i + 1);
        if (sqlite3_exec(db, pragma, NULL, NULL, NULL) != SQLITE_OK ||
            sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
            migrate_failed(db, host, i + 1, "COMMIT");
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
            return 0;
        }
        sel_library_trace(host, "migration committed v", i + 1);
    }
    return 1;
}

/* A migration can sort the whole catalogue (CREATE INDEX on songs). The library keeps temporary storage in memory
 * (SQLITE_TEMP_STORE=2), where the sorter never spills and 594 520 songs outgrow every heap tier (SQLITE_NOMEM, I787a).
 * Temp files for the migration only; the sorter writes a run to one whenever the heap nears its soft limit (db.c). */
int sel_schema_migrate(sqlite3* db, const sel_host* host) {
    int ok;

    sel_library_register_regexp(db); /* v37 backfill calls sel_person, on every connection that migrates */
    sqlite3_exec(db, "PRAGMA temp_store=FILE", NULL, NULL, NULL);
    sel_library_trace(host, "PRAGMA temp_store=FILE done", 0);
    ok = migrate_steps(db, host);
    sqlite3_exec(db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
    return ok;
}

/* The migration chain alone, even on a user_version 0 database: the invariant test (library-schema-final) builds the reference schema
 * with it and compares it with what sel_schema_migrate makes. Not used by the product. */
int sel_schema_migrate_chain(sqlite3* db, const sel_host* host) {
    int ok;

    sel_library_register_regexp(db); /* v37 backfill calls sel_person, on every connection that migrates */
    sqlite3_exec(db, "PRAGMA temp_store=FILE", NULL, NULL, NULL);
    ok = sel_schema_version(db) == 0 ? migrate_chain_fresh(db, host) : migrate_steps(db, host);
    sqlite3_exec(db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
    return ok;
}
