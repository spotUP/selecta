/* Library database and worker (plan 2026-10-25-m3-library.md Phase 1; D-M3-1,
 * D-M3-2; design doc section 9.2). One worker owns the only SQLite
 * connection of a library; callers talk to it through a request and a result
 * SPSC queue. SQLite runs on a memsys5 heap allocated once at open and sized
 * from sel_machine (rule 4: no allocation after start). Every entry point
 * takes the library handle, which stands for the account (F52): no global
 * library. On the Amiga build requests run on the caller's task until the
 * library subtask lands (Phase 12). */
#ifndef SELECTA_LIBRARY_DB_H
#define SELECTA_LIBRARY_DB_H

#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/protocol.h>
#include <selecta/registry.h>
#include <selecta/tags.h>

#include <stdint.h>

typedef struct sel_library sel_library;

/* Request codes (sel_message.id of a SEL_MSG_CMD on the request queue). */
enum {
    SEL_LIB_REQ_STATS = 1, /* counts plus an FTS5 self-check in a rolled-back savepoint */
    SEL_LIB_REQ_STOP = 2,
    SEL_LIB_REQ_SEARCH = 3,    /* run a query text; keys come back in sel_lib_job.out (I149) */
    SEL_LIB_REQ_SAVE_VIEW = 4, /* store text2 as the saved query `text` (I150) */
    SEL_LIB_REQ_IMPORT = 5,    /* import a TSV catalogue held in `text` (test and CLI seeding) */
    SEL_LIB_REQ_SCAN_BATCH = 6, /* payload: const sel_scan_batch*; writes files and songs rows (I158) */
    SEL_LIB_REQ_REMOVE = 7,     /* payload: const sel_remove_batch*; deletes files and songs rows (I161) */
    SEL_LIB_REQ_ANNOTATE = 8,   /* payload: const sel_annotate_batch*; lengths and notes onto existing songs (I162) */
    SEL_LIB_REQ_MOVE = 9,       /* payload: const sel_move*; re-keys one song row in place (I161b) */
    SEL_LIB_REQ_USER = 10,      /* payload: const sel_user_op*; history, liked, kept, per-song stickers (I170) */
    SEL_LIB_REQ_META = 11,      /* payload: sel_meta_op*; reads or writes one row of the meta table (I161a) */
    SEL_LIB_REQ_GENRE = 12,     /* payload: sel_genre_op*; genre_cache and songs.genre (I181) */
    SEL_LIB_REQ_ART = 13,       /* payload: sel_art_op*; albums and artwork rows (DUI-P2-4) */
    SEL_LIB_REQ_SRCSTATE = 14,  /* payload: sel_srcstate_op*; a source's sync state blob (I894a6) */
    SEL_LIB_REQ_SEARCH_SOURCES = 15, /* I1231: one FTS query over several sources' rows, grouped by source (sel_lib_job) */
    SEL_LIB_REQ_SEARCH_CACHE = 16,   /* payload: sel_searchcache_op*; the live search result cache (I1231b) */
    SEL_LIB_REQ_MERGE_ORIGIN = 17,   /* payload: sel_merge_origin_out* or NULL; merges each online row into its saved file row (sticker origin), file wins (I285n2b) */
    SEL_LIB_REQ_PRUNE = 18           /* RADIO-DBLCLICK-8C4F: payload const sel_remove_batch* holding the COMPLETE listing; deletes every other row of the source */
};

/* One genre_cache operation (SEL_LIB_REQ_GENRE). The reply is INT [0] 1 = done and found/stored, 0 = not found
 * or failed, [1] SQLite result code, [2] row id (NEXT). */
enum {
    SEL_GENRE_NEXT = 1, /* next local song with id > `after`: `out` = song key NUL path NUL, reply [2] = its id (0: none left) */
    SEL_GENRE_GET,      /* cached entry of `key`: reply [0] = 1 when cached; `out` = genre, "" when cached as "no genre" */
    SEL_GENRE_PUT,      /* cache `key` -> `value` (NULL = no genre) with fetch time `at` */
    SEL_GENRE_APPLY,    /* songs.genre of song key `key` = `value`, unless the user edited the tag (sticker tag.genre) */
    SEL_SONGDB_GET,     /* I182: cached songdb answer of UADE key `key`: reply [0] = 1 when cached; `out` = authors, one per line, "" = not in songdb */
    SEL_SONGDB_PUT,     /* I182: cache UADE key `key` -> authors `value` (lines; NULL = not in songdb) with fetch time `at` */
    SEL_SONGDB_APPLY,   /* I182: rebuild song_composers of song key `key` from authors `value` (lines) */
    SEL_COMPOSER_NEXT,  /* I182: next song with id > `after` that has composer canon `key`: `out` = song key NUL name NUL display NUL, reply [2] = its id (0: none) */
    SEL_SIMILAR_NEXT,   /* I183: the similar list of song key `key` (at most 100 rows) streamed through `row`: key, name, genre, rating, genre_match (decimal text); reply [2] = row count */
    SEL_ALSOBY_NEXT,    /* I183: the other songs sharing a composer with song key `key`, streamed through `row`: key, name, composer display; reply [2] = row count */
    SEL_DUP_HASH,       /* I184: hashes the next local song with id > `after` that has no md5 and stores it: reply [2] = its id (0: none left) */
    SEL_DUP_NEXT,       /* I184: every duplicate group (same md5, two or more songs) streamed through `row`: md5, member count, best key; reply [2] = row count */
    SEL_BEST_SOURCE,    /* I184: best song among those sharing the md5 of song key `key` (D-M3-14): `out` = key NUL, reply [2] = 1 (0: key unknown or no md5) */
    SEL_DUP_PICK,       /* I184b: next local song with id > `after` that has no md5, not hashed: `out` = key NUL path NUL, reply [2] = its id (0: none left) */
    SEL_DUP_STORE,      /* I184b: store md5 `value` for local song key `key` (songs and files tables) */
    SEL_COMPOSER_LIST,  /* DUI-P4-3: every composer (by display name, Unknown composer last) streamed through `row` in one request: canon, display, song count (decimal); reply [2] = row count (I528) */
    SEL_FORMAT_LIST,    /* I615c: every song format with its song count (most songs first) streamed through `row`: format, song count (decimal); reply [2] = row count */
    SEL_LIBRARY_ITEMS,  /* I678a: the Your Library list of the kinds in `mask`, rows [offset, offset + limit) streamed through `row`: kind, key, name, sub, songs, added, last played, art id, pinned, opened, majority format (I691c; decimal text except the last); reply [2] = total row count */
    SEL_COLLECTION,     /* I678f: one list of the collection page of item kind `offset`, key `key`: shelf `mask` (SEL_COLL_*) streamed through `row`: key, name, artist, year, number, majority format (I691c), added, duration_ms (I994d1; "0" outside a SEL_COLL_SONGS list; decimal text except the format); reply [2] = row count */
    SEL_UADE_FILL,    /* I774m: fills the blanks of song key `key` from the UADE bake files beside library.db (D2: tags and catalogue win): format, year, album, channels, publisher, song_composers; `value` = its UADE key (NULL: songs.uade_key); reply [0] = 1 when the key is in the bake */
    SEL_SAME_TUNE,    /* I774o R13: the other songs of song key `key` that sit in its UADE same-tune group (uadegroups.bin beside library.db) streamed through `row`: key; reply [2] = row count */
    SEL_GENRE_SOURCE, /* I1392l: songs.genre of song key `key` = `value` at rank 3 (a source tag, like a scan row's genre), unless the user edited the tag; reply [0] = 1 when written */
    SEL_PARTY_LIST    /* I1522-PARTY: the demo parties of the library's songs (sticker "party", year from "party.year"), most songs first, at most `limit`
                       * rows, streamed through `row`: party name, year (decimal, "" unknown), song count (decimal); reply [2] = row count */
};
/* One albums/artwork operation (SEL_LIB_REQ_ART, DUI-P2-4). Reply INT [0]: SEL_ART_FIND the id of the albums row the song belongs to (0: none),
 * SEL_ART_GET the blob size (0: none; `data` holds min(size, cap) bytes), SEL_ART_PUT 1 when stored,
 * SEL_ART_STORE (I437, embedded cover found by the scan) finds or creates the albums row (`album`, `artist`, source local) and stores the
 * raw image bytes as its `kind` artwork row, replying 1 when stored. */
enum { SEL_ART_FIND = 1, SEL_ART_GET, SEL_ART_PUT, SEL_ART_STORE, SEL_ART_ARTIST /* I476: albums.artist of `album` into data/cap, reply 1 when it has one */,
       SEL_ART_NEXT_MISSING /* I1003a: the first albums row after `album` with a name, an artist, no 'cover' artwork and no scrape_miss row newer than `len` (epoch seconds); data = "name\0artist\0"; reply = its id, 0 = none */,
       SEL_ART_KINDS /* I1384b: which stills the artwork of `album` holds: reply = mask, bit 0 = 'cover', bit n = 'dz<n>' (n 1..7), SEL_ART_KIND_VIDEO = a 'dz_video' link row */,
       SEL_ART_ALBUM_NAME /* I1390a: albums.name of `album` into data/cap, reply 1 when it has one */,
       SEL_ART_DS_KEY /* I1440h: the DeepSID key (`hvsc:<path>`, sel_deepsid_key) of the song `ref` into data/cap; reply 1 when it has one */,
       SEL_ART_SONG_META /* I1401: songs.name and songs.artist of the song `ref` into data/cap as "name\0artist\0"; reply 1 when both are non-empty */,
       SEL_ART_META_KEY /* I1465a: the meta key (sel_meta_key) of the song `ref` into data/cap; reply 1 */ };
typedef struct sel_art_op {
    uint32_t op;       /* SEL_ART_* */
    const char* ref;   /* FIND: a queue path or song key; resolved to source + path of the songs row */
    int64_t album;     /* GET, PUT: albums.id */
    const char* kind;  /* GET, PUT: artwork.kind */
    uint8_t* data;     /* GET: out buffer; PUT: bytes to store */
    uint32_t len;      /* PUT: byte count; NEXT_MISSING: oldest scrape_miss (epoch seconds) that still blocks a retry */
    uint32_t cap;      /* GET: buffer size */
    const char* name;  /* STORE: album name */
    const char* artist;/* STORE: album artist, NULL = none */
} sel_art_op;

/* One row of a streamed list: the column texts, valid only during the call. Returns 0 to go on. */
typedef int (*sel_genre_row_fn)(void* ctx, const char* const* f);

typedef struct sel_genre_op {
    uint32_t op;       /* SEL_GENRE_* */
    const char* key;
    const char* value;
    int64_t at;
    int64_t after;
    char* out;
    uint32_t out_cap;
    sel_genre_row_fn row; /* I528: *_LIST/_NEXT list ops stream every row through this sink in ONE request; sel_genre_call buffers the rows on the library worker and calls the sink on the caller's thread after the reply, so the sink may call the library; reply [2] = row count */
    void* row_ctx;
    uint32_t mask;     /* SEL_LIBRARY_ITEMS: kind bits (include/selecta/library_item.h) */
    uint32_t offset;   /* SEL_LIBRARY_ITEMS: rows to skip */
    uint32_t limit;    /* SEL_LIBRARY_ITEMS: rows to stream after the skipped ones */
} sel_genre_op;

/* Counters of one sel_library_genre_sync run. */
typedef struct sel_genre_stats {
    uint32_t songs;        /* local songs looked at */
    uint32_t unreadable;   /* files that could not be read */
    uint32_t genre_lookups;    /* requests sent to the DEViLBOX genre endpoint */
    uint32_t genre_cache_hits; /* songs served from genre_cache without a request */
    uint32_t genre_set;    /* songs whose songs.genre was set */
    uint32_t unknown;      /* lookups that left the genre unknown (503, 404, transport error, untagged) */
    uint32_t busy_503;     /* I1392b: lookups answered 503 (budget/queue); one sets the back-off hold */
    uint32_t held;         /* I1392b: lookups skipped because a 503 back-off hold was active */
    uint32_t http_requests;
    uint32_t songdb_lookups;    /* I182: requests sent to the DEViLBOX songdb endpoint */
    uint32_t songdb_cache_hits; /* I182: songs whose songdb answer came from songdb_cache */
    uint32_t composers_set;     /* I182: songs that got song_composers rows */
    uint32_t bake_hits;         /* I774m: songs whose key is in the UADE bake files, so the songdb endpoint was not asked */
} sel_genre_stats;

/* One user-data operation (SEL_LIB_REQ_USER). The reply is INT [0] 0 = failed, 1 = done, 2 = done and a
 * STICKER_GET found its value, [1] SQLite result code. `at` is epoch seconds. */
enum {
    SEL_USER_HISTORY = 1, SEL_USER_LIKE, SEL_USER_KEEP, SEL_USER_STICKER_SET, SEL_USER_STICKER_GET,
    SEL_USER_FLAG,         /* I171: name "wrong" (value = note) or "skip" on the song key */
    SEL_USER_FLAG_SKIPPED, /* I171: reply [0] = 2 when the key carries the skip flag */
    SEL_USER_DUP_HIDDEN,   /* I1094c: reply [0] = 2 when hide-duplicates is on and the key is a hidden copy (songs.dup_of IS NOT NULL) */
    SEL_USER_FLAG_EXPORT,  /* I171: name = path of the sounds-wrong.txt to write */
    SEL_USER_NOTE,         /* I172: value = note text on the song key (empty text removes it); queues a pending_push comment */
    SEL_USER_TAG_EDIT,     /* I172: name = artist|name|album|genre, value = edited tag (empty drops the edit) */
    SEL_USER_COUNTS,       /* I172: reply [2..5] = rows in history, flags, notes, pending_push */
    SEL_USER_STICKER_DEL,  /* I176: reply [0] = 2 when a row was deleted */
    SEL_USER_STICKER_LIST, /* I176: out = "name\0value\0" pairs in name order that fit; reply [2] = rows found */
    SEL_USER_CUE_SET,      /* I175: at = cue index, duration_ms = position in ms; name = label or NULL */
    SEL_USER_CUE_GET,      /* I175: at = cue index; reply [0] = 2 and [2] = position in ms when the cue exists */
    SEL_USER_FOLDER_ADD,   /* I178: name = folder name, at = parent folder id (0 = root); reply [2] = new id */
    SEL_USER_FOLDER_MOVE,  /* I178: at = folder id, to = new parent id (0 = root) */
    SEL_USER_FOLDER_DEL,   /* I178: at = folder id; refused while it holds folders or playlists */
    SEL_USER_PLAYLIST_MOVE,/* I178: at = playlist id, to = folder id (0 = root) */
    SEL_USER_PLAYLIST_ADD, /* I178: name = title, at = folder id, value = song keys joined by newline; reply [2] = new id */
    SEL_USER_PLAYLIST_ADD_SONG, /* I241: at = playlist id, value = one song key appended at the next position */
    SEL_USER_LIBRARY_TOUCH,     /* I678c: to = SEL_LIB_ITEM_* kind, name = item key, at = epoch seconds; records the item as opened */
    SEL_USER_PLAYLIST_RENAME,   /* DUI-P4-9: at = playlist id, name = new title */
    SEL_USER_PLAYLIST_DEL,      /* DUI-P4-9: at = playlist id; removes its entries and the row */
    SEL_USER_PLAYLIST_REMOVE_SONG, /* I633: at = playlist id, to = entry index in position order; drops that one entry */
    SEL_USER_SONG_REMOVE,       /* DUI-P4-18: value = song key or path; drops the catalogue rows of the song, its composers and the artwork of an album left without songs; reply [2] = songs removed */
    SEL_USER_LIBRARY_COUNT,     /* DUI-P4-18: reply [2] = songs in the catalogue */
    SEL_USER_LIBRARY_CLEAR,     /* DUI-P4-18 (Q16): drops every catalogue row and every playlist, folder, rating, note and other per-song user row; settings stay; reply [2] = songs removed */
    SEL_USER_SONG_TITLE,        /* DUI-P4-18: value = song key or path; out = its catalogue title; reply [2] = 1 when it has one */
    SEL_USER_SONG_GROUP,        /* I258: value = song key or path; out = its album, else its source; reply [2] = 1 when the song is catalogued */
    SEL_USER_SONG_META,         /* I678h3: value = song key or path; out = "artist\0album\0album id\0composer canon\0" (empty strings when absent); reply [2] = 1 when the song is catalogued */
    SEL_USER_SONG_BRIEFS,       /* I782: value = song keys, each NUL terminated, then "\0"; out = per key "title\0artist\0album\0album id\0year\0group\0"; reply [2] = songs written */
    SEL_USER_FOLDER_COUNTS,/* I178: reply [2..5] = folders, playlists in folders, playlists, playlist entries */
    SEL_USER_FOLDER_PLAYLISTS, /* I178: at = folder id (0 = all); out = "id\0name\0" pairs then "\0"; reply [2] = playlists */
    SEL_USER_PLAYLIST_KEYS,/* I178: at = playlist id; out = song keys, each NUL terminated, then "\0"; reply [2] = keys */
    SEL_USER_PLAYLIST_NAMED, /* RADIO-CHIP-8C4F: name = title; reply [2] = id of the oldest playlist so named, 0 when none */
    SEL_USER_FOLDER_TREE,  /* I178: out = indented tree text "F|P <id> <name>" per line; reply [2] = lines */
    SEL_USER_STATS,        /* I192: out = "label\0value\0" rows of the stats screen read from the stats_* views, then "\0"; reply [2] = rows */
    SEL_USER_PANEL,        /* I185: out = "label\0value\0" rows of the module info panel, then "\0"; reply [2] = rows */
    SEL_USER_LOUDNESS_SET, /* I187: at = gain in centi-dB; to = 1 provisional (I190); value = path used when the song row does not exist yet */
    SEL_USER_LOUDNESS_GET, /* I187: reply [0] = 2 (3 when provisional) and [2] = gain in centi-dB (signed) when songs.loudness_gain is set */
    SEL_USER_RATING_SET,   /* I173: at = stars 1..5 (0 removes the rating), to = SEL_RATING_*; replaces the ratings row */
    SEL_USER_RATING_GET,   /* I173: reply [0] = 2 and [2] = stars when the song is rated */
    SEL_USER_RATING_PENDING, /* I173: out = "key\0stars\0" pairs of the ratings not yet on DEViLBOX, then "\0"; reply [2] = rows */
    SEL_USER_HOME,         /* I191: out = home view lines "H heading", "S entry", "C count entry" per line; reply [2] = lines */
    SEL_USER_RATING_DONE,  /* I173: the push of the key's rating is over: drops its pending row, marks the rating synced */
    SEL_USER_UNKEEP,       /* I170b: KEEP off, deletes the key from kept */
    SEL_USER_UNLIKE,       /* I306: deletes the key from liked */
    SEL_USER_LIKE_GET,     /* I306: reply [0] = 2 when the key is liked */
    SEL_USER_LIKE_DONE,    /* I306: the push of the key's like is over: drops its pending row */
    SEL_USER_LIKE_QUEUE,   /* I306: queues the pending_push "like" row of the key (value = "token mkey r"), replacing an older one */
    SEL_USER_KEPT_GET,     /* I829b: reply [0] = 2 when the key is kept or liked (the cache trim's protect test) */
    SEL_USER_TOP_PLAYED,   /* I829b: at = max keys; out = the most played unskipped keys (most first), each NUL terminated, then "\0"; reply [2] = keys */
    SEL_USER_STICKER_BATCH, /* I1440n4: name = sticker name, value = song keys, each NUL terminated, then "\0"; out = per key its value, NUL terminated ("" when absent); reply [2] = keys answered */
    SEL_USER_RATING_BATCH, /* I1388L: value = song keys, each NUL terminated, then "\0"; out = per key its stars "0".."5", NUL terminated ("" when unrated); reply [2] = keys answered */
    SEL_USER_META_FILL     /* I1314a: name = title, value = author, duration_ms = length (0 = unknown) the player reported at play time; fills
                            * only the EMPTY name, artist and duration_ms of the songs row, never one with a value; reply [0] = 2 when the row changed */
};
/* Where a rating came from (sel_user_op.to of SEL_USER_RATING_SET). */
enum { SEL_RATING_LOCAL = 0, SEL_RATING_QUEUE = 1, SEL_RATING_SERVER = 2 };
/* Why a folder op was refused: reply [0] = 0, [1] = SQLITE_CONSTRAINT, [2] = one of these. */
enum { SEL_FOLDER_OK = 0, SEL_FOLDER_ERR_NO_FOLDER = 1, SEL_FOLDER_ERR_CYCLE = 2, SEL_FOLDER_ERR_NOT_EMPTY = 3,
       SEL_FOLDER_ERR_NO_PLAYLIST = 4, SEL_FOLDER_ERR_FAILED = 5 };
/* I678j: the Home format chips. */
enum { SEL_HOME_CHIP_ALL = 0, SEL_HOME_CHIP_MUSIC, SEL_HOME_CHIP_MODULES, SEL_HOME_CHIP_CHIPTUNES, SEL_HOME_CHIPS };

typedef struct sel_user_op {
    uint32_t op;       /* SEL_USER_* */
    const char* key;   /* song key */
    const char* name;  /* STICKER_*: sticker name */
    const char* value; /* STICKER_SET: value */
    int64_t at;
    int64_t to;          /* FOLDER_MOVE / PLAYLIST_MOVE: target folder id */
    int32_t skipped;     /* HISTORY: 1 = ended by the user before the natural end */
    int32_t duration_ms; /* HISTORY: 0 = unknown */
    const char* album;   /* META_FILL: the group, NULL or "" = leave */
    int32_t year;        /* META_FILL: 0 = leave */
    char* out;           /* STICKER_GET: value, "" when absent */
    uint32_t out_cap;
    uint32_t chip;       /* HOME: the Home chip (SEL_HOME_CHIP_*, I678j) */
} sel_user_op;

/* One meta key/value (text). set != 0 stores `value`; set == 0 reads into `value` (capacity `cap`, "" when the
 * key is unset). Reply: INT [0] 1 when the key exists (read) or was stored (write), [1] SQLite code. */
typedef struct sel_meta_op {
    const char* key;
    char* value;
    uint32_t cap;
    int set;
} sel_meta_op;

/* One per-source state blob (table source_state, dropped with the source's last song row). set != 0 stores
 * `data`/`len` (data NULL = delete the key); set == 0 copies up to `cap` bytes into `data` and sets `len` to the full
 * stored size (data NULL = size query). Reply: INT [0] 1 when found (read) or stored/deleted (write), [1] SQLite code. */
typedef struct sel_srcstate_op {
    const char* source;
    const char* key;
    void* data;
    uint32_t len;
    uint32_t cap;
    int set;
} sel_srcstate_op;

/* I1231b: live search result cache (table search_cache). One row per (source, normalised query) holding the hits as a blob.
 * Defaults: an entry older than SEL_SEARCH_CACHE_TTL_S (7 days) is never served; at most SEL_SEARCH_CACHE_CAP (500) rows are kept,
 * the least recently used go first on every PUT. A source's rows drop with its last source_songs row (source reset, trigger),
 * on LIBRARY_CLEAR, and when the source is switched off (DROP with the sources_off csv). */
#define SEL_SEARCH_CACHE_TTL_S (7 * 24 * 3600)
#define SEL_SEARCH_CACHE_CAP 500u
enum { SEL_SEARCH_CACHE_GET = 0, SEL_SEARCH_CACHE_PUT = 1, SEL_SEARCH_CACHE_DROP = 2 };
/* GET copies up to `cap` bytes of a fresh entry into `data`, sets `len` and reply INT [0] = 1. PUT stores data/len and trims to
 * `cap_rows` (0 = SEL_SEARCH_CACHE_CAP). DROP deletes every row of the sources in csv `source` (NULL = every row). `now` is unix
 * seconds (0 = the clock). The query is normalised here (sel_library_search_cache_norm). Reply INT [1] = SQLite code. */
typedef struct sel_searchcache_op {
    int op;
    const char* source;
    const char* query;
    int64_t now;
    void* data;
    uint32_t len;
    uint32_t cap;
    uint32_t cap_rows;
} sel_searchcache_op;

/* The data of a SEARCH, SAVE_VIEW or IMPORT request. The caller fills the inputs, passes the job to
 * sel_library_run and blocks until the worker answers, so the pointers stay valid. No allocation:
 * `out` is a caller buffer of NUL-terminated keys. */
/* I1231: the most sources one SEL_LIB_REQ_SEARCH_SOURCES request searches. */
#define SEL_LIB_GROUP_SOURCES_MAX 24u

typedef struct sel_lib_job {
    const char* text;  /* SEARCH: query text; SAVE_VIEW: view name; IMPORT: catalogue TSV */
    const char* text2; /* SAVE_VIEW: the query text */
    long long now;     /* SEARCH: seconds since the epoch for relative times */
    char* out;         /* SEARCH: keys, each NUL terminated */
    uint32_t out_cap;
    char* meta;         /* SEARCH, optional: per key in `out`, seven NUL terminated fields: title, artist, format, duration "m:ss" ("" unknown), album, copies (group size when above 1, else ""), albums.id of the album ("" none) */
    uint32_t meta_cap;
    uint32_t meta_used; /* out: bytes of `meta` written (whole rows) */
    uint32_t count;     /* out: keys stored (SEARCH), rows imported (IMPORT) */
    uint32_t scan_max;  /* in, SEARCH: 0 = none; else the most keys a per-row scan (no FTS term, e.g. one letter) returns (I198e) */
    uint32_t truncated; /* out: keys that did not fit; a search whose keys overflow, or a scan stopped at scan_max, sets 1 (at least one more, not counted) */
    uint32_t used_fts;  /* out: 1 when the FTS5 index served the query */
    char error[24];     /* out: "" or a query error code (unknown_key, unknown_view, ...) */
} sel_lib_job;

/* One catalogue row from a source (design doc 9.2 `files` plus the `songs` columns a scan knows).
 * Text is NUL-terminated, "" = unknown. */
typedef struct sel_scan_row {
    const char* source; /* "local" */
    const char* path;
    const char* format;
    const char* artist;
    const char* album; /* "" = unknown */
    const char* name;
    const char* md5;
    int64_t size;
    int32_t duration_ms; /* 0 = unknown */
    int32_t year;        /* 0 = unknown */
    const char* publisher; /* I1521a: group or publisher, NULL or "" = keep the stored value */
    const char* genre;     /* I1392a: source or file tag genre (rank 3); NULL or "" = format-family fallback (rank 1) */
} sel_scan_row;

/* I1392o: the format-family fallback genre of a path ("Amiga", "C64", "Chip"), NULL for plain music files. */
const char* sel_genre_of_family(const char* path);

typedef struct sel_scan_batch {
    const sel_scan_row* rows;
    uint32_t count;
    int64_t now; /* epoch seconds stored in songs.added */
    int64_t new_day; /* I790: not 0 = epoch day; the batch adds its songs not yet in the catalogue to
                      * source_new(source, new_day), the New level of the source page. 0 = record nothing */
    int pin; /* I1077b: not 0 = a pin batch (pin.c): its commits also count in sel_library_pin_gen */
} sel_scan_batch;

/* Rows to delete again (a changelog's deleted: and moved: entries): `count` paths of one source. */
typedef struct sel_remove_batch {
    const char* source;
    const char* const* paths;
    uint32_t count;
} sel_remove_batch;

/* One moved file (a changelog's moved:/to: pair): the row at `from` is re-keyed to `to->path` in place, so
 * md5, size, duration, year, added, stickers, likes, ratings, history and playlist entries stay. Only
 * name, artist and format are taken from `to` (the new path may parse differently). A row already at the
 * destination is replaced. Reply: INT [0] 1 when a row moved, 0 when `from` was unknown; [1] SQLite code. */
typedef struct sel_move {
    const char* source;
    const char* from;
    const sel_scan_row* to;
} sel_move;

/* SEL_LIB_REQ_MERGE_ORIGIN payload (I285n2j3): the worker writes one "<file key>\t<origin key>\n" line per re-keyed missing file into
 * text (cap bytes, NUL-ended; a line that does not fit is left out), so the engine can retarget queue entries. */
typedef struct sel_merge_origin_out {
    char* text;
    size_t cap;
} sel_merge_origin_out;

/* Side data for songs that already have a row (HVSC Songlengths.md5 and STIL, I162). `duration_ms` > 0
 * and a non-empty `md5` replace the song's values; every sticker is stored under the song key in the
 * stickers table. A path without a songs row is skipped (not an error, not counted). */
typedef struct sel_sticker {
    const char* name;
    const char* value;
} sel_sticker;
typedef struct sel_annotation {
    const char* path;
    const char* md5;      /* "" or NULL = keep */
    int32_t duration_ms;  /* 0 = keep */
    const sel_sticker* stickers;
    uint32_t sticker_n;
} sel_annotation;
typedef struct sel_annotate_batch {
    const char* source;
    const sel_annotation* items;
    uint32_t count;
} sel_annotate_batch;
/* Reply to SEL_LIB_REQ_ANNOTATE: INT [0] songs annotated, [1] SQLite result code (0 = ok). */

/* Reply to SEL_LIB_REQ_REMOVE: INT [0] song rows deleted, [1] SQLite result code (0 = ok). */

/* Reply to SEL_LIB_REQ_SCAN_BATCH: INT [0] rows written, [1] SQLite result code (0 = ok). */

/* Reply to SEL_LIB_REQ_STATS (sel_message.id = the request code, kind SEL_MSG_EVT): args are INT
 * [0] schema_version, [1] fts5 compiled in, [2] fts_hits of the self-check, [3] songs rows,
 * [4] requests served so far, [5] SQLite result code of the last statement (0 = ok). */
enum {
    SEL_LIB_STAT_SCHEMA = 0,
    SEL_LIB_STAT_FTS5,
    SEL_LIB_STAT_FTS_HITS,
    SEL_LIB_STAT_SONGS,
    SEL_LIB_STAT_SERVED,
    SEL_LIB_STAT_RC
};

/* Schema version this build writes (PRAGMA user_version after migration). */
#define SEL_LIB_SCHEMA_VERSION 38
/* I625a8e: file name of the prebuilt empty database (tools/library_template_bake.c). sel_library_open copies it, from the directory
 * of the database path, when that database does not exist, instead of running the 65 DDL statements of SCHEMA_FINAL. */
#define SEL_LIBTEMPLATE_NAME "library-template.db"

/* Heap bytes for SQLite on a machine: the scaling table of D-M3-2 over fast + chip RAM
 * (<= 4 MiB: 672 KiB (512 KiB + 32 KiB I687c + 32 KiB I790 + 64 KiB I848a + 32 KiB I1417), <= 16 MiB: 2 MiB, <= 128 MiB: 8 MiB, above: 32 MiB). This is the ceiling:
 * sel_library_open halves it until the host grants one block, down to 672 KiB (sel_library_heap_size
 * reports what it got). */
uint32_t sel_library_heap_bytes(const sel_tag* machine);

/* Opens a library for `account` at `path` (":memory:" for a throwaway DB), allocates the heap
 * once, starts the worker, runs the schema and migrations. NULL on failure. */
struct sel_ui_art;
/* Fills the UI artwork table (include/selecta/ui.h) backed by the library's albums and artwork rows. */
void sel_library_art_provider(sel_library* lib, struct sel_ui_art* out);
/* I476: the album artist of albums.id `album` into out (NUL-terminated, cut to cap); 0 when the album has none. */
int sel_library_album_artist(sel_library* lib, int64_t album, char* out, uint32_t cap);
sel_library* sel_library_open(const sel_host* host, const sel_tag* machine, uint32_t account, const char* path);
void sel_library_close(sel_library* lib);

/* D-M3-16, I197: the prebuilt read-only index of a big source. export_index (desktop) copies the songs of
 * `source` from the open library into a fresh database file at `out_path` (full schema, FTS built), rows =
 * songs written. attach_index (any machine) ATTACHes such a file read-only as schema `idx` next to the
 * writable user DB; LIBRARY_SEARCH, metadata lookups and stats then cover both. Call both from the thread
 * that opened the library while no request is in flight. index_songs = rows of the attached index (0 when
 * none). heap_peak = high water mark of the SQLite heap since it was configured, bytes. */
int sel_library_export_index(sel_library* lib, const char* source, const char* out_path, uint32_t* rows);
int sel_library_attach_index(sel_library* lib, const char* path);
uint32_t sel_library_index_songs(sel_library* lib);
uint32_t sel_library_heap_peak(void);

/* Sends a request and waits for its reply. 1 on success. */
int sel_library_call(sel_library* lib, uint32_t req, sel_message* reply);
/* Same with a payload the worker reads while the caller waits (carried in args[0].v.s). */
int sel_library_request(sel_library* lib, uint32_t req, const void* payload, sel_message* reply);

/* Runs a request that carries a job (SEARCH, SAVE_VIEW, IMPORT). 1 on success; query errors are in job->error. */
int sel_library_run(sel_library* lib, uint32_t req, sel_lib_job* job);

/* LIBRARY_FETCH (I165, I166, I166a): `spec` is "<source>:<path>" with an optional "#md5=<hex>". The
 * song and the companions `rules` name (sel_companion_rules) land in the handle's file cache. 1 with
 * the cache path in `out` and the files delivered in `files`; 0 on failure; -1 when every mirror
 * delivered a body whose md5 differs. */
int sel_library_fetch_status(sel_library* lib); /* HTTP status of the last failed sel_library_fetch, 0 when none (I695b) */
int sel_library_fetch_banks_missing(sel_library* lib); /* I1127c: 1 when the last sel_library_fetch found a companion bank on no mirror */
int sel_library_fetch(sel_library* lib, const char* spec, const char* rules, char* out, size_t cap, uint32_t* files);
/* I1415: the same with a watch (progress out, cancel in); a cancelled fetch returns 0 and leaves the .part file for a Range resume. */
struct sel_cache_watch;
int sel_library_fetch_ex(sel_library* lib, const char* spec, const char* rules, char* out, size_t cap, uint32_t* files,
                         struct sel_cache_watch* watch);
/* Cache counters; 0 when the handle served no fetch. */
struct sel_cache_stats;
/* Trim the file cache to `budget` bytes (0 = the machine's default, sel_cache_budget) by last access.
 * Songs in the `kept` and `liked` tables are exempt. Runs after every LIBRARY_FETCH that stored a
 * file. Returns the trim_runs counter after the call; 0 when the handle has no cache dir. */
struct sel_cache_trim_result;
unsigned sel_library_cache_trim(sel_library* lib, uint32_t budget, struct sel_cache_trim_result* out);
/* User data (I170): 1 on success. A finished play or a skip goes to `history`; like and keep to their tables. */
int sel_library_history_add(sel_library* lib, const char* key, int64_t at, int skipped);
/* I1314a: fills the empty title (name), author (artist) and duration_ms of the song's row from what its player reported when it
 * played (a scan that described the song by signature left them empty). Fields with a value stay. 2 = the row changed, 1 = nothing to
 * fill, 0 = failed. NULL, "" or 0 skips a field. I1443: album and year fill the same way (a SID file's group and release year).
 * create 1 (YTTITLE-D4F7, online site keys): a key with no songs row gets one first, so the title is kept for every list. */
int sel_library_song_meta_fill(sel_library* lib, const char* key, const char* title, const char* author, const char* album, int32_t year,
                               int32_t duration_ms, int create);
int sel_library_like(sel_library* lib, const char* key, int64_t at);
/* I306: takes the like back (1 on success, also when the song was not liked). sel_library_liked: 1 when `key` is liked. */
int sel_library_unlike(sel_library* lib, const char* key, int64_t at);
int sel_library_liked(sel_library* lib, const char* key);
int sel_library_keep(sel_library* lib, const char* key, int64_t at);
/* KEEP off: removes `key` from the kept table (`at` unused); the next cache trim may evict its file. */
int sel_library_unkeep(sel_library* lib, const char* key, int64_t at);
/* Per-song replayer options (D-M2-8) live in the sticker "rp.config" of the song key. */
int sel_library_song_config_set(sel_library* lib, const char* key, const char* list);
/* Copies the list into `out` ("" when the song has none); 1 on success. */
int sel_library_song_config_get(sel_library* lib, const char* key, char* out, uint32_t cap);
/* FLAG (I171): kind "wrong" with a note, or "skip". 1 on success; *rows = rows now in `flags` (may be NULL). */
int sel_library_flag(sel_library* lib, const char* key, const char* kind, const char* note, uint32_t* rows);
/* 1 when the song key carries the skip flag. */
int sel_library_flag_skipped(sel_library* lib, const char* key);
/* I1094c: 1 when library.hide_duplicates is on and `key` is a copy other than the best one; the radio never picks it. */
int sel_library_key_hidden_duplicate(sel_library* lib, const char* key);
/* Writes the wrong-flagged songs to `path` as "key<TAB>note" lines in key order (sounds-wrong.txt). 1 on
 * success; *rows = lines written (may be NULL). */
int sel_library_flags_export(sel_library* lib, const char* path, uint32_t* rows);
/* NOTE (I172): stores the note for the song key and queues a "comment" row in pending_push for the optional
 * DEViLBOX push (nothing is sent by the library; no endpoint is defined in the repo). Empty note deletes it. */
int sel_library_note(sel_library* lib, const char* key, const char* note);
/* Tag edit (I172): `field` is artist, name, album or genre. The edit is kept in the sticker "tag.<field>" and
 * written to the songs row, so queries, FTS and display read it from one place; a rescan or catalogue import
 * keeps it (SEL_SONG_TAG_KEEP). An empty value drops the edit (the scanned value returns on the next scan). */
int sel_library_tag_edit(sel_library* lib, const char* key, const char* field, const char* value);
/* Stickers (I176, D-M3-17): per-key name/value rows. get: 1 when the sticker exists (value copied to `out`), 0
 * when absent or failed. del: 1 when a row was deleted. list: fills `out` with "name\0value\0" pairs in name
 * order (as many as fit) and *rows with the total; 1 on success. */
#define SEL_STICKER_VALUE_MAX 256u /* longest sticker value kept, with its NUL */
int sel_library_sticker_set(sel_library* lib, const char* key, const char* name, const char* value);
int sel_library_sticker_get(sel_library* lib, const char* key, const char* name, char* out, uint32_t cap);
/* I1521a-HVSCONLINE: writes the stickers chip.<chip1> and chip.<chip2> (NULL or "" skips one) = clock in Hz of song `key`, the way a
 * scan's annotate_chips does; a sticker that already holds the value is not rewritten. 2 = wrote, 1 = nothing to write, 0 = failed. */
int sel_library_chip_fill(sel_library* lib, const char* key, const char* chip1, const char* chip2, uint32_t clock_hz);
/* One sticker of many keys in one request: out gets one NUL terminated value per key ("" when absent), as many as fit; *done = keys answered. 1 on success. */
int sel_library_sticker_get_many(sel_library* lib, const char* name, const char* keys, char* out, uint32_t cap, uint32_t* done);
int sel_library_sticker_del(sel_library* lib, const char* key, const char* name);
int sel_library_sticker_list(sel_library* lib, const char* key, char* out, uint32_t cap, uint32_t* rows);
/* RADIO-OFFLINE-VISIBLE-8C4F (Johan 2026-12-07): a station that fails to play SEL_OFFLINE_FAILS times in a row lists as Offline (artist column)
 * until one play works. The run of failures is the sticker SEL_STICKER_OFFLINE_FAILS of the song key; the station row is never deleted.
 * ok != 0 clears it, ok == 0 adds one failure. 2 when the key turned Offline or back, 1 when it did not, 0 on failure. */
#define SEL_STICKER_OFFLINE_FAILS "offline_fails"
#define SEL_OFFLINE_FAILS 3
#define SEL_OFFLINE_FAILS_SQL "3" /* SEL_OFFLINE_FAILS inside SQL text */
int sel_library_play_result(sel_library* lib, const char* key, int ok);
/* I185: the catalogue rows of the module info panel for song `key` (STIL note, composer, release, year, genre,
 * rating, play count): "label\0value\0" pairs in display order, then an empty label. Data the DB lacks adds no row.
 * 1 on success; *rows = rows written (may be NULL). */
int sel_library_song_panel(sel_library* lib, const char* key, char* out, uint32_t cap, uint32_t* rows);
/* I192 (F24): the stats screen rows ("label\0value\0" pairs, then an empty label): totals and, per year, plays,
 * play time and top formats and artists, all read from the stats_* SQL views. 1 on success; *rows = rows written. */
int sel_library_stats(sel_library* lib, char* out, uint32_t cap, uint32_t* rows);
/* Cue points (I175): cue `idx` of a song key at `pos_ms`. get: 1 and *pos_ms when the cue exists. */
int sel_library_cue_set(sel_library* lib, const char* key, uint32_t idx, uint32_t pos_ms);
int sel_library_cue_get(sel_library* lib, const char* key, uint32_t idx, uint32_t* pos_ms);
/* I187: per-song loudness gain (centi-dB) in songs.loudness_gain; set creates the song row when missing. */
int sel_library_loudness_set(sel_library* lib, const char* key, const char* path, int32_t gain_cdb);
int sel_library_loudness_get(sel_library* lib, const char* key, int32_t* gain_cdb);
/* I190: provisional = 1 marks the adaptive leveler's estimate. A provisional set never replaces a real gain (it
 * only fills a missing or an earlier provisional one); a real set clears the mark. get_ex reports the mark. */
int sel_library_loudness_set_ex(sel_library* lib, const char* key, const char* path, int32_t gain_cdb, int provisional);
int sel_library_loudness_get_ex(sel_library* lib, const char* key, int32_t* gain_cdb, int* provisional);
/* Ratings (I173): stars 1..5, 0 removes. origin is SEL_RATING_LOCAL / QUEUE / SERVER. _pending fills out with
 * "key\0stars\0" pairs then "\0" (cap bytes) and *rows with the number of pending ratings; _done drops the key's
 * pending push. */
int sel_library_rating_set(sel_library* lib, const char* key, int stars, int origin);
int sel_library_rating_get(sel_library* lib, const char* key, int* stars);
/* I1388L: the ratings of many keys in one request, same layout as sel_library_sticker_get_many (value "" = unrated). 1 on success. */
int sel_library_rating_get_many(sel_library* lib, const char* keys, char* out, uint32_t cap, uint32_t* done);
int sel_library_rating_pending(sel_library* lib, char* out, uint32_t cap, uint32_t* rows);
int sel_library_rating_done(sel_library* lib, const char* key);
/* I306: the same queue holds likes (pending_push kind 'like', payload "token mkey r": the device token, the UADE key and
 * the vote 5 or 0 for /api/hip/vote). _pending lists "key\0payload\0" pairs like sel_library_rating_pending. */
int sel_library_like_queue(sel_library* lib, const char* key, const char* payload);
int sel_library_like_pending(sel_library* lib, char* out, uint32_t cap, uint32_t* rows);
int sel_library_like_done(sel_library* lib, const char* key);
/* Queues the vote r (5 like, 0 unlike) of the song `key` for DEViLBOX and wakes the library job thread, which flushes
 * it beside the ratings (sel_devilbox_vote). */
void sel_library_like_push(sel_library* lib, const char* key, const char* token, const char* mkey, int r);
/* Row counts of the user tables (any pointer may be NULL). 1 on success. */
/* I178 folder tree. Each returns SEL_FOLDER_OK or a SEL_FOLDER_ERR_* code; *out_id (when not NULL) = new id. */
int sel_library_folder_add(sel_library* lib, const char* name, uint32_t parent, uint32_t* out_id);
int sel_library_folder_move(sel_library* lib, uint32_t id, uint32_t parent);
int sel_library_folder_del(sel_library* lib, uint32_t id);
int sel_library_playlist_move(sel_library* lib, uint32_t id, uint32_t folder);
int sel_library_playlist_add_song(sel_library* lib, uint32_t id, const char* key);
int sel_library_playlist_remove_song(sel_library* lib, uint32_t id, uint32_t index);
int sel_library_playlist_rename(sel_library* lib, uint32_t id, const char* name);
/* I678c: records that item (kind, key) was opened at `at` (epoch seconds); Recents reads it back through sel_library_items. */
int sel_library_touch(sel_library* lib, uint32_t kind, const char* key, int64_t at);
int sel_library_playlist_del(sel_library* lib, uint32_t id);
/* DUI-P4-18: remove one song (key or path) / every song from the catalogue; *removed = songs dropped. The audio files are never touched. */
int sel_library_song_remove(sel_library* lib, const char* ref, uint32_t* removed);
int sel_library_clear(sel_library* lib, uint32_t* removed);
int sel_library_song_total(sel_library* lib, uint32_t* total);
/* DUI-P4-18: the catalogue title of one song (key or path) into out; 1 when the song has one, else 0 and out empty. */
int sel_library_song_title(sel_library* lib, const char* ref, char* out, size_t cap);
/* I258: the group a song sits under in the Queue page: its album, else its source; 1 when the song is catalogued, else 0 and out empty. */
int sel_library_song_group(sel_library* lib, const char* ref, char* out, size_t cap);
/* I678h3: the artist, album, album id (decimal, "" when the album is not in the albums table) and first composer canon of one song, then (I1522-LOOK7) its length in ms as decimal text ("0" when unknown), each NUL terminated, so a track row links to the pages the db row names; 1 when catalogued. */
int sel_library_song_meta(sel_library* lib, const char* ref, char* out, size_t cap);
/* I782: title, artist, album, album id, year and group (I1521a-DRILLCOL) of many songs in one request (see SEL_USER_SONG_BRIEFS); *done = songs written. 1 on success. */
int sel_library_song_briefs(sel_library* lib, const char* keys, char* out, size_t cap, uint32_t* done);
/* I782: the calling thread's requests never wait. With `on`, sel_library_request takes the call lock only if it is free and otherwise fails
 * at once (counted in sel_library_deferred), so a draw path never queues behind a sync. Returns the previous setting. */
int sel_library_nowait(int on);
uint32_t sel_library_deferred(void);
/* I829 sentinel: mark the calling thread as the UI/command thread (returns the previous setting); sel_library_watched_waits counts
 * every library request such a thread sent and waited on. The pump thread must keep it at 0. */
int sel_library_watch(int on);

/* I625a8: one stderr line per library-open step when on (set by the shell with --log or --stats); costs ~8 ms a line on a 68020. */
void sel_library_trace_enable(int on);
void sel_library_trace(const sel_host* host, const char* what, int n);

uint32_t sel_library_watched_waits(void);
/* I946: host clock ms the watched threads spent blocked in library requests (call lock queue plus reply). Unlike a turn's wall time it does not
 * grow when the machine is loaded and the UI thread is merely descheduled, so a test gates on it to prove no slowed read ran on the UI thread. */
uint32_t sel_library_watched_wait_ms(void);
/* I961: tag the calling thread's next requests with a call-site name (returns the previous tag; NULL clears it). Every counted watched wait
 * adds one call and its ms to the (tag, request id) row; untagged calls land under "untagged". sel_library_site_stat reads row `index`
 * (0 at the end). The tag must be a string literal (stored by pointer). */
const char* sel_library_site(const char* tag);
int sel_library_site_stat(uint32_t index, const char** site, uint32_t* req, uint32_t* calls, uint32_t* ms);
/* I906a: allow list of the debug UI-wait guard (SELECTA_LIB_UI_GUARD=log|abort, debug builds only). A watched thread that must wait on the
 * library wraps the call in sel_library_ui_allow(1) ... sel_library_ui_allow(prev) and says why; returns the previous setting.
 * sel_library_allowed_waits counts waits inside such windows, sel_library_ui_guard_hits waits outside nowait and outside the allow list.
 * sel_library_ui_wait_check is the guard itself (debug only; art.c calls it before joining its thread).
 * SEL_LIBRARY_UI_GUARD (I915) is the one condition for "the guard exists": a debug build with a library worker thread. The Amiga has
 * none, but only the library target gets SEL_LIBRARY_NO_THREAD from CMake, so the test names __amigaos__ / AMIGA as well (as the engine
 * and count.h do); declaration, definition (worker.c) and the engine's caller all use this macro and cannot disagree. */
#if !defined(NDEBUG) && !defined(SEL_LIBRARY_NO_THREAD) && !defined(__amigaos__) && !defined(AMIGA)
#define SEL_LIBRARY_UI_GUARD 1
#endif
int sel_library_ui_allow(int on);
uint32_t sel_library_allowed_waits(void);
uint32_t sel_library_ui_guard_hits(void);
#if defined(SEL_LIBRARY_UI_GUARD)
void sel_library_ui_wait_check(const char* what, uint32_t id); /* id 0xFFFFFFFF: none */
#endif
/* I829: 1 while a job or another caller holds the library (a request now would wait or, in nowait mode, be deferred). */
int sel_library_busy(sel_library* lib);
int sel_library_playlist_add(sel_library* lib, const char* name, uint32_t folder, const char* keys_nl, uint32_t* out_id);
/* The id of the saved playlist named `name` (STREAM_ADD's "Streams", the Radios list), the oldest when several share it.
 * 1 with *id set, 0 when there is none, -1 when the read failed. */
int sel_library_playlist_named(sel_library* lib, const char* name, uint32_t* id);
int sel_library_folder_counts(sel_library* lib, uint32_t* folders, uint32_t* in_folders, uint32_t* playlists, uint32_t* entries);
/* Fills `out` per the SEL_USER_FOLDER_PLAYLISTS / PLAYLIST_KEYS / FOLDER_TREE formats; *count = rows found. */
int sel_library_folder_playlists(sel_library* lib, uint32_t folder, char* out, uint32_t cap, uint32_t* count);
int sel_library_playlist_keys(sel_library* lib, uint32_t playlist, char* out, uint32_t cap, uint32_t* count);
int sel_library_folder_tree(sel_library* lib, char* out, uint32_t cap, uint32_t* count);
/* Home view text (I191): sections Recently played (newest play first), Jump back in (albums with a skipped song
 * and no finished play of it) and New this week (the modland changelog count stored by the sync), at most `limit`
 * entries per list section. Lines: `H <heading>`, `S <entry>`, `C <count> <entry>`. 1 on success. */
int sel_library_home(sel_library* lib, uint32_t limit, char* out, uint32_t cap, uint32_t* lines);
int sel_library_home_chip(sel_library* lib, uint32_t chip, uint32_t limit, char* out, uint32_t cap, uint32_t* lines); /* I678j: filtered by a Home chip */
int sel_library_user_counts(sel_library* lib, uint32_t* history, uint32_t* flags, uint32_t* notes, uint32_t* pending_push);
/* Marks song key `key` in table "kept" or "liked" (seeding and tests). 1 on success. */
int sel_library_mark(sel_library* lib, const char* table, const char* key);
/* Companion rules (sel_companion_rules) the trim honours; every LIBRARY_FETCH sets them. */
void sel_library_set_rules(sel_library* lib, const char* rules);
/* The plugin registry the cache asks for CONTENT_COMPANIONS hooks (I1127b); set once after plugin load. */
void sel_library_set_registry(sel_library* lib, uint32_t (*count)(void), const sel_tag* (*get)(uint32_t));
/* Overrides the machine-scaled cache budget of this handle (tests). */
void sel_library_set_budget(sel_library* lib, uint32_t budget);
/* Prefetch (I168): fetches `spec` ("<source>:<path>") and its companions into the cache on a low-priority
 * thread, one request at a time; a new request replaces a pending one. 0 when it cannot run (no thread,
 * no cache). Cancel drops a pending request; wait blocks until the thread is idle (tests). */
int sel_library_prefetch(sel_library* lib, const char* spec, const char* rules);
void sel_library_prefetch_cancel(sel_library* lib);
/* Smart downloads (I169, F34): plans up to `top` (capped at 8) remote songs not yet cached, first the songs of the
 * saved view `view` (the smart playlist; "" or NULL = none), then the most played songs of the history, and queues
 * them behind the prefetch on the same low-priority thread. A foreground fetch drops them, a prefetch request goes
 * first, and none starts once the cache holds its budget. Returns the songs queued. */
unsigned sel_library_smart(sel_library* lib, const char* view, unsigned top, const char* rules);
void sel_library_prefetch_wait(sel_library* lib);
/* Builds without threads (Amiga): runs the pending prefetch request, one blocking transfer per call; the engine
 * calls it from its tick right after playback started. Threaded builds: no-op, returns 0. Returns 1 when a
 * request was run. */
int sel_library_prefetch_poll(sel_library* lib);
void sel_library_prefetch_stop(sel_library* lib);

/* I173c: sends the pending DEViLBOX rating pushes on a background thread, so an unreachable server never stalls the
 * caller (the engine command thread). The rating is already stored (sel_library_rating_set). Without threads the push
 * runs inline. _wait returns once the thread is idle (test hook, T79); _stop is called by sel_library_close. */
void sel_library_rating_push(sel_library* lib);

/* I406b: pins one online search hit into the library (source, path, title, artist; `format` is the site's own string and
 * is mapped to a library format name, unknown ones stay as they are). The row is copied into a ring and written by the
 * library job thread as one SEL_LIB_REQ_SCAN_BATCH (added = 0, so it is not "New"; no md5, no size); the caller never
 * waits (I782). A full ring drops the row. Builds without threads write it inline. Pinning a key again upserts it.
 * _rows counts rows written, _dropped rows lost. sel_library_close drains the ring. */
void sel_library_pin(sel_library* lib, const char* source, const char* path, const char* title, const char* artist,
                     const char* format);
uint32_t sel_library_pin_rows(sel_library* lib);
/* I285k step 2: expands a playlist hit (`source:path`, the source's expand hook) into a new Selecta playlist `name`: every row is
 * pinned as a song and stored in order. 1 and the playlist id in *out_id; 0 when nothing came back or the playlist could not be made.
 * May block on the helper: worker thread only. */
int sel_library_import_expand(sel_library* lib, const char* source, const char* path, const char* name, uint32_t* out_id);
/* I1077b: the library's write generation, one count per committed write transaction (a sqlite commit hook on the read-write
 * connection, so no write path can skip it: autocommit statements, scan/folder/sync BEGIN..COMMIT, pin batches). A SELECT or a
 * ROLLBACK does not move it. For VIEWS (the engine's library_serial); never key a store cache on it (I838). _pin_gen counts the
 * commits of pin batches only, so the engine can tell a pins-only change (I1038). _touch_gen (I1130a) counts the commits of Recents
 * touches only (the opened table), so the engine can tell a change that moves nothing but the Recents order. Plain loads, never a request. */
uint32_t sel_library_write_gen(sel_library* lib);
uint32_t sel_library_pin_gen(sel_library* lib);
uint32_t sel_library_touch_gen(sel_library* lib);
/* I958: pending 'rating' pushes (what sel_library_rating_pending reports as rows), kept by the library's writer; a plain load, never a
 * request, so a per-frame UI read cannot wait on the worker. */
uint32_t sel_library_rating_pending_count(sel_library* lib);
uint32_t sel_library_pin_dropped(sel_library* lib);

/* I184a: fills songs.md5 of local files in the background, so OPEN of a remote copy finds its local twin (D-M3-14)
 * without a `library duplicates` run. The scan only stats files; hashing there would make it many times slower on a
 * 68020. _kick queues one pass over every unhashed local song (threads: the library job thread, one file at a time,
 * ended by close; the value is stored per file, so an interrupted pass resumes). _poll is the cooperative half for
 * builds without threads: each call hashes at most one file and returns 1 when it did, 0 when nothing is left; the
 * caller invokes it only while it is idle. With threads _poll does nothing and returns 0. */
void sel_library_hash_kick(sel_library* lib);

/* I1003a: online cover lookup for albums that have no cover (design 2026-11-09-artwork-scraper-design.md). _kick queues one
 * pass over every album without a 'cover' artwork row and without a recent 'scrape_miss' row: MusicBrainz release search,
 * Cover Art Archive front image, then the iTunes Search API. A hit is stored as the album's 'cover' row (the row the tiles
 * and Now Playing already draw); a definite miss as a 'scrape_miss' row holding the epoch seconds, retried after
 * SEL_ART_SCRAPE_RETRY_DAYS. Threads: the library job thread, one album per turn, never the UI thread. Without threads
 * _poll does one album per call (1 = did one, 0 = nothing left); with threads _poll returns 0. Off when
 * _set_enabled(0) or SELECTA_ART_SCRAPE=off; base URLs SELECTA_ART_MB_URL, SELECTA_ART_CAA_URL, SELECTA_ART_ITUNES_URL.
 * _wait returns once the pass is done (the CLI and tests). A network failure ends the pass without recording a miss. */
#define SEL_ART_SCRAPE_RETRY_DAYS 30
typedef struct sel_scrape_stats {
    uint32_t albums;    /* albums looked up */
    uint32_t scraped;   /* covers stored (artwork_scraped) */
    uint32_t misses;    /* definite misses recorded */
    uint32_t errors;    /* passes ended by a network failure */
    uint32_t requests;  /* HTTP requests sent (the sentinel) */
} sel_scrape_stats;
/* I1303c: Demozoo screenshots as the cover of a Modland song without album art (design section "Demozoo slide show"). _demozoo_kick(ref)
 * queues one lookup for the song (queue path or key; any non-modland song is ignored) on the same job thread: GET <hippoplayer.se>/api/demozoo/lookup,
 * then the screenshots from media.demozoo.org, stored as artwork rows of sel_art_dz_id(key): 'cover' = first, 'dz1'... = the rest,
 * 'dz_video' = the Watch demo link, 'dz_miss' = epoch seconds of a definite miss (retried after SEL_ART_SCRAPE_RETRY_DAYS). SEL_ART_FIND falls
 * back to that id for a song with no album. Base URL SELECTA_ART_DZ_URL. Off when _demozoo_set_enabled(0) (pref art.demozoo) or SELECTA_ART_SCRAPE=off. */
void sel_library_demozoo_set_enabled(sel_library* lib, int on);
void sel_library_demozoo_kick(sel_library* lib, const char* ref);
/* I1401d: remember the cover URL a source offers for song source:path (http/https only); dz_step fetches it as the song's cover. */
/* I1440h: DeepSID data for a song on the same job thread (design 2026-11-16-i1440-deepsid.md 2.2). _deepsid_kick(ref) resolves the song to its `hvsc:<path>`
 * key, then GET <base>/api/deepsid/file-by-path?path=<p>&full=1 (and /composer, /csdb/<id>), cached as artwork rows of sel_art_dz_id(key): 'ds_file' (server JSON),
 * 'ds_composer' (on the folder key), 'ds_csdb', 'ds_miss2' (a JSON not-found answer only; epoch seconds; I1450 retired the old 'ds_miss' rows, retried after SEL_ART_SCRAPE_RETRY_DAYS). The tags also go to the sticker "deepsid.tags"
 * of the key. Base URL SELECTA_DEEPSID_URL (default https://hippoplayer.se); off like Demozoo (SELECTA_ART_SCRAPE=off). */
void sel_library_deepsid_kick(sel_library* lib, const char* ref);
/* I1440k: Song Information rows from a DeepSID 'ds_file' answer (design 3.2). Appends "label\0value\0" pairs to a panel list `out` that already ends in an
 * empty label (the list keeps ending in one): tag groups (Genre tags, Production tags, Origin tags, Digi tags, Other tags), Player, Editor, Chip, Clock, Technical
 * (load, init and play address), Compo placings ("2nd at Assembly 1994, C64 music"), GB64 game. *rows grows by the rows added. Pure: no DB. Returns rows added. */
uint32_t sel_deepsid_rows(const char* json, char* out, uint32_t cap, uint32_t* rows);
/* I1392l: the first "genre" tag of a ds_file answer's tags[] (type contains "genre", any case) into out; returns its length, 0 when there is none. Pure: no DB. */
uint32_t sel_deepsid_genre(const char* json, char* out, uint32_t cap);
/* I1465b (design D5a): the YouTube link of a ds_file answer's youtube[]: the isDefault capture, else the first, restricted to `subtune` when > 0 (0 = any). Writes
 * https://www.youtube.com/watch?v=<id> to url; returns its length, 0 when none. Pure. The scraper stores it as 'dz_video' when Demozoo gave none; D5b lists every capture as "YouTube capture" rows of sel_deepsid_rows. */
uint32_t sel_deepsid_youtube(const char* json, int subtune, char* url, uint32_t cap);
/* I1440l: "CSDb release" rows (max 6) from a ds_csdb answer: name, group, year, type when present, and the csdb.dk release URL. Pure. Returns rows added. */
uint32_t sel_deepsid_csdb_rows(const char* json, char* out, uint32_t cap, uint32_t* rows);
/* I1440l2: the release ids (max 6) of a ds_csdb answer (row URL, id and artwork key helpers: selecta/uimodel/csdb.h). */
uint32_t sel_deepsid_csdb_ids(const char* json, int* ids, uint32_t max);
/* I1468 (design section 4): the release ids (max `max`) of a ds_csdb answer that are the tune's own production, judged with the ds_file answer: csdbType "release" -> the
 * file's csdbId; csdbType "sid" -> a release whose year equals the copyright year and whose group is in the copyright or whose name equals the title / STIL game name. Pure. */
uint32_t sel_deepsid_csdb_own(const char* file_json, const char* csdb_json, int* ids, uint32_t max);
/* I1465f (design D3a): the DeepSID `gb64` field is a PHP-serialized list of related games (a:N:{i:0;a:2:{s:4:"name";s:..:"Uridium v2";s:2:"id";s:5:"11606";}...}). _parse reads
 * up to `max` entries (a malformed entry ends the list, the ones before it stay); _pick takes the entry whose name equals `title` (letters and digits, case-insensitive), else
 * starts with / contains it, else the first, returns its id (0 for none); _id does both for a ds_file answer, and only for a game tune (tags hold "Game", application
 * "RELEASE"); the title is the STIL "[from the C64 game X]" name, else the file title. Pure. */
typedef struct {
    char name[64];
    int id;
} sel_gb64_entry;
uint32_t sel_deepsid_gb64_parse(const char* php, sel_gb64_entry* out, uint32_t max);
int sel_deepsid_gb64_pick(const sel_gb64_entry* e, uint32_t n, const char* title);
int sel_deepsid_gb64_id(const char* file_json);
/* I1440k: the same rows for the song `ref` from its cached ds_file row; a song with no row yet is kicked (sel_library_deepsid_kick) and shows them on the next read. */
uint32_t sel_library_deepsid_panel(sel_library* lib, const char* ref, char* out, uint32_t cap, uint32_t* rows);
/* I285j3: the "Description" row of a YouTube song from its cached yt_desc row; none yet: kicked, shown on the next read. */
uint32_t sel_library_yt_desc_panel(sel_library* lib, const char* ref, char* out, uint32_t cap, uint32_t* rows);
/* I1440j: the composer page header rows (label/value pairs, an empty label ends) from the ds_composer row of the folder of the hvsc: song `ref`; none cached kicks the fetcher. */
uint32_t sel_deepsid_composer_rows(const char* json, char* out, uint32_t cap);
uint32_t sel_library_deepsid_composer(sel_library* lib, const char* ref, char* out, uint32_t cap);
const char* sel_json_value(const char* p);
const char* sel_json_str(const char* from, const char* key, char* out, size_t cap);

/* I1440m: DeepSID list rows. Row fields by list: tags name,count,type,id; groups name,count; players title,0,developer,id; comps name,entries,year,eventId; folders path,files,leaf; files key,name,author,player. */
typedef void (*sel_deepsid_row_fn)(void* ctx, const char* const* f);
int sel_deepsid_list_parse(const char* what, const char* json, sel_deepsid_row_fn fn, void* ctx);
/* what: tags | tag(arg id) | groups | group(arg name) | players | player(arg title) | folders(arg path) | tunes(arg path) | charts(arg new) | comps | placings(arg event id). Rows, or -1 when not cached yet (a fetch is queued). */
int sel_library_deepsid_list(sel_library* lib, const char* what, const char* arg, sel_deepsid_row_fn fn, void* ctx);
void sel_library_deepsid_list_kick(sel_library* lib, const char* spec);
void sel_library_cover_url_put(sel_library* lib, const char* source, const char* path, const char* url);
/* I1401: the lookup query for a song of any source. A Modland key goes as key=<key>; every other song goes as title=<title>&author=<artist> and
 * needs both non-empty. Writes the query (no leading '?') into out; 0 when there is nothing to ask (no title or artist) or it does not fit. */
int sel_dz_query(const char* key, const char* title, const char* artist, const char* platform, char* out, size_t cap);
/* I1267: a title lookup of a song with a machine (family token from sel_dz_family, NULL = none) appends &platform=<token>; the answer is read with
 * sel_dz_pick, which only takes a production whose "families" holds the token. Modland keys, and families with no machine, are unfiltered. */
const char* sel_dz_family(uint32_t family);
const char* sel_dz_pick(const char* js, const char* fam, const char** end);
void sel_library_scrape_set_enabled(sel_library* lib, int on);
void sel_library_scrape_kick(sel_library* lib);
/* I1459: 1 while a cover scrape GET (MusicBrainz, Cover Art Archive, iTunes, Demozoo, DeepSID) for the cover of song `ref` (a path, URL or
 * song key) or for its album `album` (albums.id, 0 = unknown) is on the wire; the cover spinner shows it. NP-SPINNER-8C4F: a GET for
 * another song or another album is 0. */
int sel_library_cover_fetching(sel_library* lib, const char* ref, uint32_t album);
int sel_library_scrape_poll(sel_library* lib);
void sel_library_scrape_wait(sel_library* lib);
void sel_library_scrape_stats(sel_library* lib, sel_scrape_stats* out);
/* I336: runs one long caller task (the engine's folder scan) on the library job thread; builds without threads run it
 * inline inside _start. _start: 1 = accepted, 0 = a task is running or its end is uncollected. _take: 1 once per
 * finished task. _cancelled: the task polls it between items. _cancel: stops a running task and waits for it. */
int sel_library_task_start(sel_library* lib, void (*fn)(void* ctx), void* ctx);
int sel_library_task_take(sel_library* lib);
int sel_library_task_cancelled(sel_library* lib);
void sel_library_task_cancel(sel_library* lib);
/* I782: asks a running task to stop and returns at once (the UI thread must not wait); no-op when none runs. */
void sel_library_task_cancel_request(sel_library* lib);
int sel_library_hash_poll(sel_library* lib);
/* I184b: counters of the md5 pass. files = files hashed, chunks = file reads (builds without threads read one
 * chunk of at most SEL_HASH_CHUNK bytes per _poll; with threads one per file), tick_max = most bytes one _poll read. */
#define SEL_HASH_CHUNK 16384u
typedef struct sel_hash_stats {
    uint32_t files;
    uint32_t chunks;
    uint32_t tick_max;
} sel_hash_stats;
void sel_library_hash_stats(sel_library* lib, sel_hash_stats* out);
void sel_library_rating_wait(sel_library* lib);

/* I174: VOTE. Queues one HippoPlayer vote request on the library job thread (the one behind ratings and prefetch);
 * the engine command thread never waits on the network. `token` is the device token (32 hex), `mkey` the song's UADE
 * key (12 hex), r = 5 vote, 0 withdraw, -1 read only. A newer request replaces one still queued. Without threads the
 * request runs inline. sel_library_rating_wait also drains it (test hook). */
void sel_library_vote(sel_library* lib, const char* token, const char* mkey, int r);

/* The outcome of the last vote request: status is a SEL_VOTE_* value (net/devilbox.h), `done` 0 before any request. */
typedef struct sel_vote_result {
    unsigned done;
    int status;
    unsigned count, yours;
    char mkey[13];
    unsigned seq; /* answers stored so far; moves with every finished request (the engine stores the count once per move, I174a) */
} sel_vote_result;
void sel_library_vote_result(sel_library* lib, sel_vote_result* out);
/* "ok", "rate", "bad", "missing" or "down" for a SEL_VOTE_* status. */
const char* sel_vote_status_name(int status);

/* I193 (F19): DEViLBOX lyrics for a song that has none locally. Queues one request on the library job thread (the
 * network never runs on the engine command or audio thread): the job hashes the file (md5) and asks GET
 * /api/lyrics/<md5>. A newer request replaces one still queued. Without threads the request runs inline.
 * status is a SEL_DVB_LYRICS_* value (devilbox_lyrics.h); `seq` moves with every finished request. */
#define SEL_LYRICS_TEXT_MAX 8192u
typedef struct sel_lyrics_result {
    unsigned seq;
    int status;
    char path[512]; /* the song the answer belongs to */
    char text[SEL_LYRICS_TEXT_MAX];
} sel_lyrics_result;
/* local_lrc != 0: the song has a .lrc next to it; the answer is not used, but a definite 404 (and a DEViLBOX token)
 * makes the job POST that file once per session (I193b). */
void sel_library_lyrics_fetch(sel_library* lib, const char* song_path, int local_lrc);
unsigned sel_library_lyrics_seq(sel_library* lib);                     /* cheap: result sequence only */
void sel_library_lyrics_result(sel_library* lib, sel_lyrics_result* out); /* copies the whole result */
/* I710ga3: background download of a system file a replayer declares (sysfile_fetch.h). The request runs on the library
 * job thread (inline without threads): after a pending user prefetch, before smart downloads, never on the caller's
 * thread. A second request for a name that is queued or running is ignored and counted. _poll returns SEL_SYSF_NONE
 * (never requested), SEL_SYSF_RUNNING, or the finished result SEL_SYSF_OK / ALL_FAILED / NO_MATCH; the engine polls
 * it on its pump tick. config_dir is copied (255 chars at most). Returns 1 when queued, 0 when refused or ignored. */
int sel_library_sysfile_request(sel_library* lib, const char* config_dir, const sel_sysfile_decl* d);
int sel_library_sysfile_poll(sel_library* lib, const char* name);
unsigned sel_library_sysfile_dups(sel_library* lib);
/* I774o R12b: once per start, updates the UADE data set in config_dir from the server on the job thread (uadedata.h).
 * Poll with sel_library_sysfile_poll(lib, SEL_UADEDATA_SLOT); the readers open the files per call, so a new set is seen
 * at the next song info or library fill with no reload. Returns 1 when queued. */
#define SEL_UADEDATA_SLOT "uadedata"
int sel_library_uadedata_kick(sel_library* lib, const char* config_dir);
int sel_library_cache_stats(const sel_library* lib, struct sel_cache_stats* out);
/* Prints `cache_hits= fetches= companions= md5_mismatches= mirror_tries=` when a fetch was served. */
void sel_library_cache_report(const sel_library* lib);

/* Genre (I181, T85): for every local song reads the file, builds the UADE key (xxh32.h), takes the genre from
 * genre_cache or, on a miss, from GET <SELECTA_DEVILBOX_URL>/api/genre/<key>?name=&size= through the one HTTP
 * client, caches the answer and sets songs.genre. Only source "modarchive" with a genre counts as known; untagged,
 * miss and ambiguous answers are cached as "no genre". A 503, other status or transport failure caches nothing
 * and is not an error. 1 on success. */
int sel_library_genre_sync(sel_library* lib, sel_genre_stats* stats);
/* I1392b: queue one sel_library_genre_sync pass on the library job thread (after a scan, at start). Coalesces:
 * a kick while a pass is queued does nothing more. A 503 answer holds further lookups for 60 s, doubling per
 * repeated 503 up to 1 h; cached answers still apply during the hold. No-op on builds without the job thread. */
void sel_library_genre_kick(sel_library* lib);
/* I1392b: waits until the job queue is idle, then gives the counters of the last finished job pass (zeroes
 * before the first, and always on builds without the job thread). */
void sel_library_genre_last(sel_library* lib, sel_genre_stats* out);

/* Composer page (I182, T85): the songs of `name` under every spelling and alias songdb gave them (composer.h
 * folds both the stored authors and `name`). Calls `fn(ctx, song_key, song_name, composer_display)` per song in
 * library order; returns the row count, or -1 on a library error. Data comes from sel_library_genre_sync's songdb
 * step (GET /api/songdb/lookup?hash=<uade key>, cached in songdb_cache). */
typedef void (*sel_composer_row_fn)(void* ctx, const char* song_key, const char* song_name, const char* composer);
int sel_library_composer_page(sel_library* lib, const char* name, sel_composer_row_fn fn, void* ctx);

/* Every composer with its song count (DUI-P4-3), by display name: calls `fn(ctx, canon, display, songs)` each. Returns the
 * rows, -1 on a library error. */
typedef void (*sel_composer_list_fn)(void* ctx, const char* canon, const char* display, uint32_t songs);
int sel_library_composer_list(sel_library* lib, sel_composer_list_fn fn, void* ctx);

/* I678a: the Your Library list (pinned rows, playlists, albums, artists, composers, sources) of the kinds in `kind_mask`
 * (SEL_LIB_ITEM_BIT), ordered pinned first, then by kind and name. Fills out[0..max) from row `offset` and returns the rows
 * written (-1: failed); *total (when not NULL) is the row count of the whole list, so a caller pages with a window. */
int sel_library_items(sel_library* lib, uint32_t kind_mask, uint32_t offset, sel_library_item* out, uint32_t max, uint32_t* total);
/* I1551: the same list kept to the rows whose name holds `match` (ASCII case-insensitive; NULL or "" keeps every row) before the
 * offset and the limit, so a filter finds a row past the first `max` of a big kind (36k artists); *total counts the matches. */
int sel_library_items_match(sel_library* lib, uint32_t kind_mask, uint32_t offset, sel_library_item* out, uint32_t max, uint32_t* total,
                            const char* match);
/* B39-REGRESSION-8C4F: on = 1 ends the items read now running with SQLITE_INTERRUPT (any thread, lock-free); on = 0 clears it before the
 * next read is posted. A superseded sidebar read (the chip moved on) held the one library worker for minutes on a big library. */
void sel_library_items_cancel(sel_library* lib, int on);

/* I678f: one list of the collection page of item (kind, key) (SEL_COLL_*): calls `fn(ctx, f)` with the five column texts per row, valid
 * only during the call. Returns the rows, -1 on a library error. */
typedef void (*sel_collection_row_fn)(void* ctx, const char* const* f);
int sel_library_collection(sel_library* lib, uint32_t kind, const char* key, uint32_t shelf, sel_collection_row_fn fn, void* ctx);
/* I790: one windowed level of a source page (SEL_DRILL_*): rows [skip, skip+limit) of the level for `source` (a, b the level's format/artist
 * arguments). Returns the rows emitted, -1 on error. Never reads a whole source. */
int sel_library_source_drill(sel_library* lib, const char* source, uint32_t level, const char* a, const char* b, uint32_t skip,
                             uint32_t limit, sel_collection_row_fn fn, void* ctx);

/* I1521a: scope radio. Up to `want` random song keys of one browse node, written to `out` as "key\0key\0...\0". `facet` is the drill kind
 * ("" whole source, "format", "artist", "year", "group", "album", "chip"), `value` its value, `artist` narrows format/year/chip ("" any).
 * `source` may be "*a,b" (All sources). One COUNT, then one OFFSET pick per song on the node's index. Returns the keys written, -1 on error. */
int sel_library_drill_random(sel_library* lib, const char* source, const char* facet, const char* value, const char* artist, uint32_t seed,
                             uint32_t want, char* out, size_t cap);

/* Every song format of the catalogue with its song count (I615c), most songs first: calls `fn(ctx, format, songs)` each. Returns the
 * number of formats; negative on failure: -1 without a library or reply, else minus the SQLite result code (I1556). */
typedef void (*sel_format_list_fn)(void* ctx, const char* format, uint32_t songs);
int sel_library_format_list(sel_library* lib, sel_format_list_fn fn, void* ctx);
/* I1522-PARTY: the demo parties of the library (SEL_PARTY_LIST), at most `max` rows (0: all), most songs first; year "" when unknown. Rows streamed. */
typedef void (*sel_party_list_fn)(void* ctx, const char* party, const char* year, uint32_t songs);
int sel_library_party_list(sel_library* lib, uint32_t max, sel_party_list_fn fn, void* ctx);
/* I1522-PARTY (design 5.4.1): the stickers "party" and "party.year" of meta key `key`. `own` 1: the source is the song's own compo entry (CSDb
 * event of DeepSID), it replaces any value; 0 (Demozoo lookup): written only when the key has no party yet. Empty `party` writes nothing. */
void sel_library_party_put(sel_library* lib, const char* key, const char* party, int year, int own);
/* I1522-PARTY: the party name and year of the first "placings" entry of a DeepSID file answer ("competition", "year"); 1 found, 0 none. Pure. */
int sel_deepsid_party(const char* json, char* party, size_t cap, int* year);
/* I1522-PARTY: the "party" (and "party_year", else "year") of the Demozoo production that holds `at` (a pointer into `js`, from sel_dz_pick); 1 found. Pure. */
int sel_dz_party(const char* js, const char* at, char* party, size_t cap, int* year);
/* Songs rows of source id `source` (the SOURCES command, DUI-P4-3); -1 on a library error. */
int sel_library_source_songs(sel_library* lib, const char* source);
/* I1231 test sentinels: SEL_LIB_REQ_SEARCH and SEL_LIB_REQ_SEARCH_SOURCES requests the worker ran. */
void sel_library_search_counts(const sel_library* lib, uint32_t* searches, uint32_t* grouped);
/* I1231b: the search cache key of a query: ASCII lower case, trimmed, runs of white space as one space. */
void sel_library_search_cache_norm(const char* query, char* out, size_t cap);
/* I1231b: client side of SEL_LIB_REQ_SEARCH_CACHE. get: 1 and *len when a fresh entry was copied; put/drop: 1 on success. */
int sel_library_search_cache_get(sel_library* lib, const char* source, const char* query, int64_t now, void* buf, uint32_t cap, uint32_t* len);
int sel_library_search_cache_put(sel_library* lib, const char* source, const char* query, int64_t now, const void* data, uint32_t len);
int sel_library_search_cache_drop(sel_library* lib, const char* sources_csv);
/* I961c: last sync of source `source` (unix time, 0 never; the meta row "sync.<id>"). Both this and the song count read the writer-kept mirror
 * (srcmirror.c): a plain copy, never a worker request. */
int64_t sel_library_source_synced(sel_library* lib, const char* source);
/* Worker/open side of the mirror: recompute what a write dirtied. Called at the end of sel_library_handle and at open. */
void sel_library_source_mirror_open(sel_library* lib);
void sel_library_source_mirror_refresh(sel_library* lib);
/* Switched-off sources (I265): `csv` is the library.sources_off pref, comma separated ids. A song whose key carries one
 * of those ids is skipped by sel_library_search and the radio pick; this is the one place that owns the filter. */
void sel_library_set_sources_off(sel_library* lib, const char* csv);
/* I1094c: library.hide_duplicates; "on" (or NULL) hides every copy but the best (songs.dup_of IS NOT NULL) from searches and lists. */
void sel_library_set_hide_duplicates(sel_library* lib, const char* value);
int sel_library_csv_has(const char* csv, const char* id);
int sel_library_key_source_off(sel_library* lib, const char* key);

/* Also-by (I183, T86): the other songs that share a composer with song `song_key` (song_composers, canonical
 * spelling), in library order. Same row callback as the composer page (`composer` = the shared display name).
 * Returns the row count, or -1 on a library error. */
int sel_library_also_by(sel_library* lib, const char* song_key, sel_composer_row_fn fn, void* ctx);

/* Similar (I183, T86): every other song ordered by genre match with `song_key` (1 = same genre, case-insensitive;
 * empty genre never matches), then rating (unrated = 0, higher first), then library order; at most 100 rows.
 * Returns the row count, or -1 on a library error. */
typedef void (*sel_similar_row_fn)(void* ctx, const char* song_key, const char* song_name, const char* genre,
                                   int rating, int genre_match);
int sel_library_similar(sel_library* lib, const char* song_key, sel_similar_row_fn fn, void* ctx);

/* Radio (I186, T88; radio.c): the next song of a radio seeded from `seed` (a library key or the queue path of a
 * local song). Candidates are the seed's genre matches, its songs rated 4 or more and its composer's other songs
 * (the two queries above), never a skip-flagged song; the weighted draw uses `draw` (a caller-held xorshift
 * step), so one seed gives one sequence. `avoid` (the previous pick, may be NULL) is left out unless nothing else
 * is a candidate. Writes the queue form of the pick (plain path for a local song, the key otherwise) to `out`.
 * Returns 1 with a pick, 0 when there is none. */
int sel_library_radio_next(sel_library* lib, const char* seed, uint32_t draw, const char* avoid, char* out, size_t cap);

/* Radio stations (I1397, radio.c): the one station table every UI lists under Radios, Modules.pl Radio first. A station is
 * a name and its stream URL (a .pls / .m3u list URL stays as written and is resolved when it plays). */
typedef struct sel_radio_station {
    const char* name;
    const char* url;
    const char* source; /* RADIO-UNDER-SOURCE-8C4F: the source id whose drill root lists it under Radio ("modulespl"), or NULL */
} sel_radio_station;
const sel_radio_station* sel_radio_stations(uint32_t* count);
/* 1 when `st` lists under `source`'s Radio group: its own source, and every station under Radio Browser (RADIO-CHIP-8C4F). */
int sel_radio_station_in(const sel_radio_station* st, const char* source);
/* The URL of one station of `source` (the station table's source id), chosen by `draw`; NULL when it owns none (RADIO-UNDER-SOURCE-8C4F). */
const char* sel_radio_station_pick(const char* source, uint32_t draw);
/* The title of a stream URL with no songs row: its station name, else the URL host; 0 when `url` is no stream URL (RADIOLIST-D4F7). */
int sel_radio_stream_title(const char* url, char* out, size_t cap);
/* Creates the saved playlist "Radios" holding every station URL of the table, in table order, when the library has no
 * playlist of that name; an existing one is left as the user keeps it. Returns SEL_FOLDER_OK (also when it existed),
 * a folder error, or -1 out of memory. */
int sel_library_radios_seed(sel_library* lib);

/* Duplicates (I184, T86): groups of songs with the same md5 across sources. Hashes the local songs that have no
 * md5 yet, then calls `fn` once per group with the md5, the member count and the best key (D-M3-14: local >
 * home mirror > cache > modland > hvsc > hippo URL, ties by library order). Returns the group count, -1 on a
 * library error. */
typedef void (*sel_dup_row_fn)(void* ctx, const char* md5, int members, const char* best_key);
int sel_library_duplicates(sel_library* lib, sel_dup_row_fn fn, void* ctx);
/* I774o R13 Same tune: calls fn for every other library song in the UADE same-tune group of `song_key` (uadegroups.bin beside library.db). Returns the row count, -1 on error. */
typedef void (*sel_same_tune_fn)(void* ctx, const char* song_key);
int sel_library_same_tune(sel_library* lib, const char* song_key, sel_same_tune_fn fn, void* ctx);
/* Hashes the local songs without an md5 (what the duplicates step needs). Returns how many files were looked
 * at, -1 on a library error. */
int sel_library_hash_local(sel_library* lib);
/* The song OPEN plays for `song_key`: the best source among the songs with the same md5 (D-M3-14), which is
 * `song_key` itself when it is the best. A local best source comes back as its plain path, a remote one as its key
 * (the form read_song opens). An online key with no md5 twin falls back to the saved local file that owns it by sticker origin,
 * when that file exists (I285n2d2). A local song whose file is gone and that has a sticker origin plays that origin key and
 * returns 2, so OPEN can say the file is missing (I285n2j). 0 when the song has no md5 or is unknown. */
int sel_library_best_source(sel_library* lib, const char* song_key, char* out, size_t cap);
/* I847a: fills an open library with the deterministic perf catalogue of `songs` rows (testgen.c). 1 on success. */
int sel_library_gen(sel_library* lib, uint32_t songs);

uint32_t sel_library_account(const sel_library* lib);
uint32_t sel_library_heap_size(const sel_library* lib);
/* Heap allocations made so far by this library (1 after a successful open). */
uint32_t sel_library_heap_allocs(const sel_library* lib);
const char* sel_library_sqlite_version(void);

#endif
