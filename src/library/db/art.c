/* Album artwork access for the desktop UI (design doc 2.7, DUI-P2-4). The worker half serves SEL_LIB_REQ_ART on
 * `albums` and `artwork`; sel_library_art_provider wraps it as the sel_ui_art table the shell hands to UI plugins,
 * so plugins never see sqlite or the library headers. */
#include "db_internal.h"

#include "../song_key.h"
#include "../source.h"
#include "../xxh32.h"
#include "../../core/count.h"

#include <selecta/ui.h>

#include <stdlib.h>
#include <string.h>

/* The album of a song: queue ref -> canonical key -> (source, path) or the stored songs.key -> songs row -> albums row with the song's album
 * name and artist (source matched when the albums row sets one). The basename of a file is never an album name. */
/* I469, I471: a Home shelf album tile names its album as "<album>" or, when the shelf row knows the artist, "<album>\x1f<artist>"
 * (sel_view_row.art_ref). A ref that names no song resolves to the albums row of that name and artist; a bare name matches any
 * artist. The row holding a cover wins, then the lowest id. */
static int art_find_album(sqlite3* db, const char* ref) {
    sqlite3_stmt* st = NULL;
    const char* us = strchr(ref, '\x1f');
    int id = 0;

    if (sqlite3_prepare_v2(db,
                           "SELECT a.id FROM albums a WHERE a.name = ?1 AND (?2 IS NULL OR a.artist IS ?2)"
                           " ORDER BY EXISTS(SELECT 1 FROM artwork w WHERE w.album_id = a.id AND w.kind = 'cover') DESC, a.id LIMIT 1",
                           -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, ref, us != NULL ? (int)(us - ref) : -1, SQLITE_STATIC);
    if (us != NULL) sqlite3_bind_text(st, 2, us + 1, -1, SQLITE_STATIC);
    else sqlite3_bind_null(st, 2);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return id;
}

/* I997: an album item card (library item, I678j) names its album by id: "\x1e<albums.id>". The id is the album, no name match. */
static int art_find_id(sqlite3* db, const char* ref) {
    sqlite3_stmt* st = NULL;
    int id = 0;

    if (ref[0] != '\x1e' || ref[1] < '0' || ref[1] > '9') return 0;
    if (sqlite3_prepare_v2(db, "SELECT id FROM albums WHERE id = ?1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, atoll(ref + 1));
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return id;
}

static int art_find_song(sqlite3* db, const sel_art_op* op) {
    char key[1024], source[64], path[1024];
    sqlite3_stmt* st = NULL;
    int id = 0;

    if (!sel_song_key_of(op->ref, key, sizeof key) || !sel_song_key_split(key, source, sizeof source, path, sizeof path)) return 0;
    if (sqlite3_prepare_v2(db,
                           "SELECT a.id FROM songs s JOIN albums a ON a.name = s.album AND a.artist IS NULLIF(s.artist,'')"
                           " AND (a.source IS NULL OR a.source = s.source)"
                           " WHERE (s.source = ?1 AND s.path = ?2) OR s.key = ?3 ORDER BY a.id LIMIT 1",
                           -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, source, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, path, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 3, op->ref, -1, SQLITE_STATIC); /* a shelf tile names its song by the stored key, which need not be source:path */
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return id;
}

/* I1303c: the key of a Modland song names no albums row; its Demozoo screenshots hang off a hashed negative artwork.album_id. */
int sel_art_dz_id(const char* key) { /* 31 bits: the ART reply carries an int32; a 'dz_key' row guards the rare collision */
    return -(int)((sel_xxh32(key, strlen(key), 0) & 0x7fffffffu) % 0x7fffffffu) - 1;
}

/* 1 when the stills stored under `key` (their dz_key row names it) hold a cover. */
static int dz_cover_of(sqlite3* db, const char* key) {
    sqlite3_stmt* st = NULL;
    int found = 0;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM artwork c JOIN artwork k ON k.album_id = c.album_id AND k.kind = 'dz_key' AND k.data = ?2"
                           " WHERE c.album_id = ?1 AND c.kind = 'cover'", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, sel_art_dz_id(key));
    sqlite3_bind_blob(st, 2, key, (int)strlen(key), SQLITE_STATIC);
    found = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return found;
}

/* I1465a: the stills of the song's meta key first, then those stored under its own key before the meta key existed. */
static int art_find_dz(sqlite3* db, const char* ref) {
    char key[1024], mk[1024];

    if (!sel_song_key_of(ref, key, sizeof key)) return 0;
    sel_meta_key(db, key, mk, sizeof mk);
    if (dz_cover_of(db, mk)) return sel_art_dz_id(mk);
    return strcmp(mk, key) != 0 && dz_cover_of(db, key) ? sel_art_dz_id(key) : 0;
}

static int art_find(sqlite3* db, const sel_art_op* op) {
    int id = art_find_id(db, op->ref);

    if (id == 0) id = art_find_song(db, op);
    if (id > 0) { /* I1401: an album row without a cover yields to the song's Demozoo stills */
        sqlite3_stmt* st = NULL;
        int has = 0;

        if (sqlite3_prepare_v2(db, "SELECT 1 FROM artwork WHERE album_id = ?1 AND kind = 'cover'", -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_int64(st, 1, id);
            has = sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
        }
        if (!has) {
            int dz = art_find_dz(db, op->ref);

            if (dz != 0) id = dz;
        }
    }
    if (id == 0) id = art_find_dz(db, op->ref);
    return id != 0 ? id : art_find_album(db, op->ref);
}

static int art_get(sqlite3* db, const sel_art_op* op) {
    sqlite3_stmt* st = NULL;
    int n = 0;

    if (sqlite3_prepare_v2(db, "SELECT data FROM artwork WHERE album_id = ?1 AND kind = ?2", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, op->album);
    sqlite3_bind_text(st, 2, op->kind, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW) {
        n = sqlite3_column_bytes(st, 0);
        if (n > 0 && op->data != NULL) memcpy(op->data, sqlite3_column_blob(st, 0), (size_t)n < op->cap ? (size_t)n : op->cap);
    }
    sqlite3_finalize(st);
    return n;
}

static int art_put(sqlite3* db, const sel_art_op* op) {
    sqlite3_stmt* st = NULL;
    int ok = 0;

    if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO artwork(album_id, kind, data) VALUES(?1, ?2, ?3)", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, op->album);
    sqlite3_bind_text(st, 2, op->kind, -1, SQLITE_STATIC);
    sqlite3_bind_blob(st, 3, op->data, (int)op->len, SQLITE_STATIC);
    ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

/* I437: the scan found an embedded cover. The albums row is the one art_find joins on (name, artist, source local);
 * created when the scan is the first to see the album. Raw image bytes (PNG / JPEG), as the fixture rows hold them. */
static int art_store(sqlite3* db, const sel_art_op* op) {
    sqlite3_stmt* st = NULL;
    sel_art_op put = *op;
    int id = 0;

    if (op->name == NULL || op->name[0] == '\0') return 0;
    if (sqlite3_prepare_v2(db, "SELECT id FROM albums WHERE name = ?1 AND artist IS ?2 AND (source IS NULL OR source = 'local') ORDER BY id LIMIT 1",
                           -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, op->name, -1, SQLITE_STATIC);
    if (op->artist != NULL && op->artist[0] != '\0') sqlite3_bind_text(st, 2, op->artist, -1, SQLITE_STATIC);
    else sqlite3_bind_null(st, 2);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (id == 0) {
        if (sqlite3_prepare_v2(db, "INSERT INTO albums(name, artist, source) VALUES(?1, ?2, 'local')", -1, &st, NULL) != SQLITE_OK) return 0;
        sqlite3_bind_text(st, 1, op->name, -1, SQLITE_STATIC);
        if (op->artist != NULL && op->artist[0] != '\0') sqlite3_bind_text(st, 2, op->artist, -1, SQLITE_STATIC);
        else sqlite3_bind_null(st, 2);
        if (sqlite3_step(st) == SQLITE_DONE) id = (int)sqlite3_last_insert_rowid(db);
        sqlite3_finalize(st);
        if (id == 0) return 0;
    }
    put.album = id;
    return art_put(db, &put);
}

static int art_text_column(sqlite3* db, const sel_art_op* op, const char* sql) {
    sqlite3_stmt* st = NULL;
    int ok = 0;

    if (op->data == NULL || op->cap == 0) return 0;
    op->data[0] = '\0';
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, op->album);
    if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) == SQLITE_TEXT) {
        snprintf((char*)op->data, op->cap, "%s", (const char*)sqlite3_column_text(st, 0));
        ok = op->data[0] != '\0';
    }
    sqlite3_finalize(st);
    return ok;
}

static int art_artist(sqlite3* db, const sel_art_op* op) { return art_text_column(db, op, "SELECT artist FROM albums WHERE id = ?1"); }

/* I1390a: the album name, for the now-playing card. */
static int art_album_name(sqlite3* db, const sel_art_op* op) { return art_text_column(db, op, "SELECT name FROM albums WHERE id = ?1"); }

/* I1003a: the next album the cover scraper looks up. Needs a name and an artist (a search by name alone matches the wrong
 * record), no cover, and no scrape_miss row newer than op->len. data = "name\0artist\0". Reply: the albums id, 0 = none. */
static int art_next_missing(sqlite3* db, const sel_art_op* op) {
    sqlite3_stmt* st = NULL;
    int id = 0;

    if (op->data == NULL || op->cap < 4u) return 0;
    if (sqlite3_prepare_v2(db,
            "SELECT a.id, a.name, a.artist FROM albums a WHERE a.id > ?1 AND a.name <> '' AND a.artist IS NOT NULL AND a.artist <> '' "
            "AND NOT EXISTS (SELECT 1 FROM artwork w WHERE w.album_id = a.id AND w.kind = 'cover') "
            "AND NOT EXISTS (SELECT 1 FROM artwork m WHERE m.album_id = a.id AND m.kind = 'scrape_miss' AND CAST(m.data AS INTEGER) > ?2) "
            "ORDER BY a.id LIMIT 1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, op->album);
    sqlite3_bind_int64(st, 2, (int64_t)op->len);
    if (sqlite3_step(st) == SQLITE_ROW) {
        int n = snprintf((char*)op->data, op->cap, "%s%c%s", (const char*)sqlite3_column_text(st, 1), '\0', (const char*)sqlite3_column_text(st, 2));

        if (n > 0 && (uint32_t)n + 2u < op->cap) {
            op->data[n + 1] = '\0';
            id = sqlite3_column_int(st, 0);
        }
    }
    sqlite3_finalize(st);
    return id;
}

/* I1401: an HVSC song has no artist tag; the composer folder of its path (MUSICIANS/H/Hubbard_Rob/x.sid -> "Hubbard Rob") is the author to ask by. */
static void hvsc_folder_artist(const char* key, char* out, size_t cap) {
    const char *p, *e;
    size_t n, i;

    out[0] = '\0';
    if (strncmp(key, "hvsc:MUSICIANS/", 15) != 0 || (p = strchr(key + 15, '/')) == NULL || (e = strchr(p + 1, '/')) == NULL || e == p + 1) return;
    n = (size_t)(e - (p + 1));
    if (n + 1u > cap) return;
    for (i = 0; i < n; i++) out[i] = p[1 + i] == '_' ? ' ' : p[1 + i];
    out[n] = '\0';
}

/* I1440h: the song's DeepSID key. The songs row gives source, path and md5; a key with no row is split at its first colon (md5 unknown). */
/* `key` is already a song key (a dz_key row stores one; hvsc keys are not resolvable by sel_song_key_of before the hvsc plugin registers). */
static int ds_key_of_key(sqlite3* db, const char* key, char* out, size_t cap) {
    char src[64], path[1024], md5[64];
    sqlite3_stmt* st = NULL;
    const char* colon;

    src[0] = path[0] = md5[0] = '\0';
    if (sqlite3_prepare_v2(db, "SELECT source, path, COALESCE(md5, '') FROM songs WHERE key = ?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) {
            snprintf(src, sizeof src, "%s", (const char*)sqlite3_column_text(st, 0));
            snprintf(path, sizeof path, "%s", (const char*)sqlite3_column_text(st, 1));
            snprintf(md5, sizeof md5, "%s", (const char*)sqlite3_column_text(st, 2));
        }
        sqlite3_finalize(st);
    }
    if (path[0] == '\0' && (colon = strchr(key, ':')) != NULL && (size_t)(colon - key) < sizeof src) {
        snprintf(src, sizeof src, "%.*s", (int)(colon - key), key);
        snprintf(path, sizeof path, "%s", colon + 1);
    }
    return sel_deepsid_key(db, src, path, md5, out, cap) != SEL_DEEPSID_NONE;
}

static int art_ds_key(sqlite3* db, const sel_art_op* op) {
    char key[1024];

    if (op->data == NULL || op->cap < 8u || !sel_song_key_of(op->ref, key, sizeof key)) return 0;
    return ds_key_of_key(db, key, (char*)op->data, op->cap);
}

/* 1 when the ds_composer JSON names a real photo (the placeholder composer.png is not one); same rule as composer_art in art_scrape.c. */
static int ds_has_photo(const char* js) {
    const char* p = strstr(js, "\"photo\"");

    if (p == NULL) return 0;
    p += 7;
    while (*p == ' ' || *p == ':') p++;
    return *p == '"' && p[1] != '"' && strncmp(p + 1, "composer.png\"", 13) != 0;
}

/* I1488c: covers scraped before the cover_photo marker existed. A cover counts as a composer photo when its stills were written under the
 * song key (dz_key) and that song's DeepSID composer row names a real photo: composer_art runs first, so the photo is the first still stored.
 * shortcut: a photo fetch that failed back then left a screenshot as the cover, which this also marks; only a refetch could tell. Idempotent
 * (INSERT OR IGNORE); returns the rows added. Album art and folder covers have no dz_key row and are never marked. */
int sel_art_photo_backfill(sqlite3* db) {
    sqlite3_stmt *st = NULL, *ins = NULL, *get = NULL;
    int added = 0;

    if (sqlite3_prepare_v2(db, "SELECT k.album_id, CAST(k.data AS TEXT) FROM artwork k WHERE k.kind = 'dz_key' AND EXISTS (SELECT 1 FROM artwork c WHERE c.album_id = k.album_id AND c.kind = 'cover') AND NOT EXISTS (SELECT 1 FROM artwork m WHERE m.album_id = k.album_id AND m.kind = 'cover_photo')", -1, &st, NULL) != SQLITE_OK) return 0;
    if (sqlite3_prepare_v2(db, "INSERT OR IGNORE INTO artwork(album_id, kind, data) VALUES(?1, 'cover_photo', '1')", -1, &ins, NULL) == SQLITE_OK &&
        sqlite3_prepare_v2(db, "SELECT CAST(data AS TEXT) FROM artwork WHERE album_id = ?1 AND kind = 'ds_composer'", -1, &get, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const char* key = (const char*)sqlite3_column_text(st, 1);
            char dk[1100];
            char* slash;
            int has = 0;

            if (key == NULL) continue;
            if (!ds_key_of_key(db, key, dk, sizeof dk) || (slash = strrchr(dk, '/')) == NULL) continue;
            *slash = '\0';
            sqlite3_bind_int(get, 1, sel_art_dz_id(dk));
            if (sqlite3_step(get) == SQLITE_ROW && sqlite3_column_text(get, 0) != NULL) has = ds_has_photo((const char*)sqlite3_column_text(get, 0));
            sqlite3_reset(get);
            if (!has) continue;
            sqlite3_bind_int(ins, 1, sqlite3_column_int(st, 0));
            if (sqlite3_step(ins) == SQLITE_DONE) added += sqlite3_changes(db);
            sqlite3_reset(ins);
        }
    }
    sqlite3_finalize(get);
    sqlite3_finalize(ins);
    sqlite3_finalize(st);
    return added;
}

static int art_meta_key(sqlite3* db, const sel_art_op* op) {
    char key[1024];

    if (op->data == NULL || op->cap < 8u || !sel_song_key_of(op->ref, key, sizeof key)) return 0;
    sel_meta_key(db, key, (char*)op->data, op->cap);
    return 1;
}

static int art_song_meta(sqlite3* db, const sel_art_op* op) {
    char key[1024], fold[256];
    sqlite3_stmt* st = NULL;
    int ok = 0;

    if (op->data == NULL || op->cap < 4u || !sel_song_key_of(op->ref, key, sizeof key)) return 0;
    if (sqlite3_prepare_v2(db, "SELECT name, artist FROM songs WHERE key = ?1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_bytes(st, 0) > 0) {
        const char* artist = sqlite3_column_bytes(st, 1) > 0 ? (const char*)sqlite3_column_text(st, 1) : NULL;
        int n;

        if (artist == NULL) {
            hvsc_folder_artist(key, fold, sizeof fold);
            if (fold[0] != '\0') artist = fold;
        }
        n = artist != NULL ? snprintf((char*)op->data, op->cap, "%s%c%s", (const char*)sqlite3_column_text(st, 0), '\0', artist) : 0;
        if (n > 0 && (uint32_t)n + 2u < op->cap) {
            op->data[n + 1] = '\0';
            ok = 1;
        }
    }
    sqlite3_finalize(st);
    return ok;
}

/* I1384b: the single place that knows which artwork kinds make a song's slide show (the UIs only ask this). */
static int art_kinds(sqlite3* db, const sel_art_op* op) {
    sqlite3_stmt* st = NULL;
    uint32_t mask = 0u;

    if (sqlite3_prepare_v2(db, "SELECT kind FROM artwork WHERE album_id = ?1 AND (kind = 'cover' OR kind = 'dz_video' OR kind = 'cover_photo' OR kind GLOB 'dz[1-7]')", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_int64(st, 1, op->album);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char* k = (const char*)sqlite3_column_text(st, 0);

        if (strcmp(k, "cover") == 0) mask |= 1u;
        else if (strcmp(k, "dz_video") == 0) mask |= SEL_ART_KIND_VIDEO;
        else if (strcmp(k, "cover_photo") == 0) mask |= SEL_ART_KIND_PHOTO;
        else mask |= 1u << (k[2] - '0');
    }
    sqlite3_finalize(st);
    return (int)mask;
}

/* IDLE-FRAMES2-8C4F: an art op whose commits change nothing a reader sees. A lookup (FIND, META_KEY, SONG_META, DS_KEY) writes only the
 * song_meta_key cache of sel_meta_key; a scraper bookkeeping stamp (a miss, the dz_more3 done mark, an empty DeepSID list where no rows were
 * shown before) changes no view either. Counted, each moved library_serial: the UI re-read every model and redrew the whole window, and its
 * art recheck looked covers up again (13 such commits on the fixture Home view, ctest dui-list-key-frames). A real cover or still counts. */
static int art_op_is_cache(const sel_art_op* op) {
    if (op->op == SEL_ART_FIND || op->op == SEL_ART_META_KEY || op->op == SEL_ART_SONG_META || op->op == SEL_ART_DS_KEY) return 1;
    if (op->op != SEL_ART_PUT || op->kind == NULL) return 0;
    if (strcmp(op->kind, "scrape_miss") == 0 || strcmp(op->kind, "dz_miss") == 0 || strcmp(op->kind, "dz_more3") == 0) return 1;
    return strcmp(op->kind, "ds_list") == 0 && op->len == 2u && op->data != NULL && memcmp(op->data, "[]", 2u) == 0;
}

void sel_library_art_op(sel_library* lib, const sel_art_op* op, sel_message* reply) {
    int v = 0;
    int cache = art_op_is_cache(op);

    if (cache) SEL_ATOMIC_STORE_REL(&lib->in_cache, 1u);
    if (op->op == SEL_ART_FIND || op->op == SEL_ART_ARTIST) sel_library_test_slow("SELECTA_LIB_ART_SLOW_MS"); /* I906d test knob: view art ids on a busy worker */
    if (op->op == SEL_ART_FIND && op->ref != NULL) {
        v = art_find(lib->db, op);
    } else if (op->op == SEL_ART_ARTIST) {
        v = art_artist(lib->db, op);
    } else if (op->op == SEL_ART_ALBUM_NAME) {
        v = art_album_name(lib->db, op);
    } else if (op->op == SEL_ART_GET && op->kind != NULL) {
        v = art_get(lib->db, op);
    } else if (op->op == SEL_ART_PUT && op->kind != NULL && op->data != NULL) {
        v = art_put(lib->db, op);
    } else if (op->op == SEL_ART_NEXT_MISSING) {
        v = art_next_missing(lib->db, op);
    } else if (op->op == SEL_ART_DS_KEY && op->ref != NULL) {
        v = art_ds_key(lib->db, op);
    } else if (op->op == SEL_ART_META_KEY && op->ref != NULL) {
        v = art_meta_key(lib->db, op);
    } else if (op->op == SEL_ART_SONG_META && op->ref != NULL) {
        v = art_song_meta(lib->db, op);
    } else if (op->op == SEL_ART_KINDS) {
        v = art_kinds(lib->db, op);
    } else if (op->op == SEL_ART_STORE && op->kind != NULL && op->data != NULL) {
        v = art_store(lib->db, op);
    }
    if (cache) SEL_ATOMIC_STORE_REL(&lib->in_cache, 0u);
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_ART;
    reply->argc = 1;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = v;
}

static int art_call(sel_library* lib, const sel_art_op* op) {
    sel_message reply;

    memset(&reply, 0, sizeof reply);
    if (!sel_library_request(lib, SEL_LIB_REQ_ART, op, &reply) || reply.argc < 1) return 0;
    return reply.args[0].v.i;
}

static int64_t prov_find(void* ctx, const char* song_ref) {
    sel_art_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_ART_FIND;
    op.ref = song_ref;
    return art_call((sel_library*)ctx, &op);
}

static uint32_t prov_get(void* ctx, int64_t album, const char* kind, uint8_t* out, uint32_t cap) {
    sel_art_op op;
    int n;

    memset(&op, 0, sizeof op);
    op.op = SEL_ART_GET;
    op.album = album;
    op.kind = kind;
    op.data = out;
    op.cap = cap;
    n = art_call((sel_library*)ctx, &op);
    return n > 0 ? (uint32_t)n : 0u;
}

static int prov_put(void* ctx, int64_t album, const char* kind, const uint8_t* data, uint32_t len) {
    sel_art_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_ART_PUT;
    op.album = album;
    op.kind = kind;
    op.data = (uint8_t*)data;
    op.len = len;
    return art_call((sel_library*)ctx, &op);
}

static uint32_t prov_kinds(void* ctx, int64_t album) {
    sel_art_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_ART_KINDS;
    op.album = album;
    return (uint32_t)art_call((sel_library*)ctx, &op);
}

static int prov_album_name(void* ctx, int64_t album, char* out, uint32_t cap) {
    sel_art_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_ART_ALBUM_NAME;
    op.album = album;
    op.data = (uint8_t*)out;
    op.cap = cap;
    return art_call((sel_library*)ctx, &op) > 0;
}

int sel_library_album_artist(sel_library* lib, int64_t album, char* out, uint32_t cap) {
    sel_art_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_ART_ARTIST;
    op.album = album;
    op.data = (uint8_t*)out;
    op.cap = cap;
    return art_call(lib, &op) > 0;
}

void sel_library_art_provider(sel_library* lib, sel_ui_art* out) {
    out->ctx = lib;
    out->find = prov_find;
    out->get = prov_get;
    out->put = prov_put;
    out->kinds = prov_kinds;
    out->album_name = prov_album_name;
}
