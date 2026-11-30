/* Genre lookup (plan 2026-10-25-m3-library.md I181, T85; design doc 9.2 genre key). The worker half runs
 * SEL_LIB_REQ_GENRE on `genre_cache` and `songs.genre`; the caller half (sel_library_genre_sync) reads the
 * files, builds the UADE key and asks the DEViLBOX genre endpoint through the one HTTP client when the cache
 * has no entry. Endpoint: research 2026-10-25-m3-external-endpoints.md (server routes/genre.ts). */
#include "db_internal.h"

#include "../net/http.h"
#include "../net/mirrors.h"
#include "../xxh32.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NAME_ENC_MAX 800u
#define URL_MAX 1100u
#define GENRE_MAX 128u
#define REPLY_MAX 1024u

/* ---- worker half ---- */

static int op_next(sqlite3* db, const sel_genre_op* op, int64_t* id) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT id, key, path FROM songs WHERE source = 'local' AND genre_prov < 3 AND id > ?1 ORDER BY id LIMIT 1",
                                -1, &st, NULL);

    *id = 0;
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_int64(st, 1, op->after);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        const char* key = (const char*)sqlite3_column_text(st, 1);
        const char* path = (const char*)sqlite3_column_text(st, 2);
        size_t kl = strlen(key), pl = strlen(path);

        if (kl + pl + 2u <= op->out_cap) {
            memcpy(op->out, key, kl + 1u);
            memcpy(op->out + kl + 1u, path, pl + 1u);
            *id = sqlite3_column_int64(st, 0);
        }
        rc = SQLITE_DONE;
    }
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

static int op_get(sqlite3* db, const sel_genre_op* op, int* found) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT genre FROM genre_cache WHERE key = ?1", -1, &st, NULL);

    *found = 0;
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        const char* g = (const char*)sqlite3_column_text(st, 0);

        snprintf(op->out, op->out_cap, "%s", g != NULL ? g : "");
        *found = 1;
        rc = SQLITE_DONE;
    }
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

static int op_exec(sqlite3* db, const char* sql, const sel_genre_op* op, int put) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);

    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
    if (op->value != NULL && op->value[0] != '\0') {
        sqlite3_bind_text(st, 2, op->value, -1, SQLITE_STATIC);
    } else {
        sqlite3_bind_null(st, 2);
    }
    if (put) sqlite3_bind_int64(st, 3, op->at);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

void sel_library_genre_op(sel_library* lib, const sel_genre_op* op, sel_message* reply) {
    int rc = SQLITE_MISUSE;
    int found = 0;
    int64_t id = 0;

    if (op->op == SEL_GENRE_NEXT && op->out != NULL) {
        rc = op_next(lib->db, op, &id);
        found = id != 0;
    } else if (op->op == SEL_GENRE_GET && op->out != NULL && op->out_cap > 0) {
        rc = op_get(lib->db, op, &found);
    } else if (op->op == SEL_GENRE_PUT) {
        rc = op_exec(lib->db, "INSERT OR REPLACE INTO genre_cache(key, genre, fetched) VALUES(?1, ?2, ?3)", op, 1);
        found = rc == SQLITE_OK;
    } else if (op->op == SEL_GENRE_APPLY) {
        rc = op_exec(lib->db,
                     "UPDATE songs SET genre = ?2, genre_prov = 2 WHERE key = ?1 AND genre_prov <= 2 AND NOT EXISTS"
                     " (SELECT 1 FROM stickers WHERE key = ?1 AND name = 'tag.genre')",
                     op, 0);
        found = rc == SQLITE_OK && sqlite3_changes(lib->db) > 0;
    } else if (op->op == SEL_GENRE_SOURCE) {
        rc = op_exec(lib->db,
                     "UPDATE songs SET genre = ?2, genre_prov = 3 WHERE key = ?1 AND genre_prov <= 3 AND NOT EXISTS"
                     " (SELECT 1 FROM stickers WHERE key = ?1 AND name = 'tag.genre')",
                     op, 0);
        found = rc == SQLITE_OK && sqlite3_changes(lib->db) > 0;
    } else if ((op->op >= SEL_SONGDB_GET && op->op <= SEL_COMPOSER_NEXT) || op->op == SEL_COMPOSER_LIST || op->op == SEL_FORMAT_LIST || op->op == SEL_PARTY_LIST || op->op == SEL_UADE_FILL) {
        rc = sel_library_songdb_op(lib, op, &found, &id);
    } else if (op->op == SEL_LIBRARY_ITEMS) {
        rc = sel_library_items_op(lib, op, &found, &id);
    } else if (op->op == SEL_COLLECTION) {
        rc = sel_library_collection_op(lib, op, &found, &id);
    } else if (op->op == SEL_SIMILAR_NEXT || op->op == SEL_ALSOBY_NEXT) {
        rc = sel_library_similar_op(lib, op, &found, &id);
    } else if (op->op == SEL_DUP_HASH || op->op == SEL_DUP_NEXT || op->op == SEL_BEST_SOURCE || op->op == SEL_DUP_PICK
               || op->op == SEL_DUP_STORE || op->op == SEL_SAME_TUNE) {
        rc = sel_library_duplicates_op(lib, op, &found, &id);
    }
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_GENRE;
    reply->argc = 3;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = rc == SQLITE_OK && found;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
    reply->args[2].type = SEL_ARG_INT;
    reply->args[2].v.i = (int32_t)id;
}

/* ---- caller half ---- */

/* Rows of a streamed list op, collected on the library worker and replayed on the caller's thread once the
 * request returns. The caller's row callback may then call the library again (radio's admit asks whether each
 * candidate is skipped); calling it on the worker deadlocks, because the worker would wait on itself. */
typedef struct row_buf {
    char* text; /* each row: its fields NUL-terminated, back to back */
    size_t len, cap;
    uint32_t fields;
    int failed;
} row_buf;

/* Fields per row of each streamed list op (the db.h comments name them). */
static uint32_t row_fields(uint32_t op) {
    switch (op) {
    case SEL_SIMILAR_NEXT: return 5u;
    case SEL_SAME_TUNE: return 1u;
    case SEL_ALSOBY_NEXT:
    case SEL_DUP_NEXT:
    case SEL_COMPOSER_LIST:
    case SEL_PARTY_LIST: return 3u;
    case SEL_FORMAT_LIST: return 2u;
    case SEL_LIBRARY_ITEMS: return 11u;
    case SEL_COLLECTION: return 9u; /* I994d1: + songs.added, songs.duration_ms; I1392g: + songs.genre (sel_library_collection_op f[8]) */
    default: return 0u;
    }
}

static int row_keep(void* ctx, const char* const* f) {
    row_buf* b = ctx;
    uint32_t i;

    for (i = 0; i < b->fields; i++) {
        size_t n = strlen(f[i] != NULL ? f[i] : "") + 1u;

        if (b->len + n > b->cap) {
            size_t cap = b->cap == 0 ? 4096u : b->cap;
            char* np;

            while (cap < b->len + n) cap *= 2u;
            np = realloc(b->text, cap);
            if (np == NULL) {
                b->failed = 1;
                return 1;
            }
            b->text = np;
            b->cap = cap;
        }
        memcpy(b->text + b->len, f[i] != NULL ? f[i] : "", n);
        b->len += n;
    }
    return 0;
}

int sel_genre_call(sel_library* lib, const sel_genre_op* op, int64_t* id) {
    sel_message reply;
    sel_genre_op local;
    row_buf rows;
    const sel_genre_op* send = op;
    int ok;

    memset(&rows, 0, sizeof rows);
    if (op->row != NULL) {
        rows.fields = row_fields(op->op);
        if (rows.fields == 0) return -1;
        local = *op;
        local.row = row_keep;
        local.row_ctx = &rows;
        send = &local;
    }
    memset(&reply, 0, sizeof reply);
    ok = sel_library_request(lib, SEL_LIB_REQ_GENRE, send, &reply) && reply.argc >= 3 && reply.args[1].v.i == 0 && !rows.failed;
    if (ok && op->row != NULL) {
        const char* p = rows.text;
        const char* end = rows.text + rows.len;

        while (p < end) {
            const char* f[11];
            uint32_t i;

            for (i = 0; i < rows.fields; i++) {
                f[i] = p;
                p += strlen(p) + 1u;
            }
            if (op->row(op->row_ctx, f) != 0) break;
        }
    }
    free(rows.text);
    if (!ok) { /* I1556: the SQLite code goes back negated, so a caller can log why (-1 also for no reply) */
        if (reply.argc >= 3 && reply.args[1].v.i != 0) return -(int)reply.args[1].v.i;
        return rows.failed ? -7 /* SQLITE_NOMEM */ : -1;
    }
    if (id != NULL) *id = reply.args[2].v.i;
    return reply.args[0].v.i;
}

typedef struct body {
    char* text;
    size_t cap;
    size_t len;
} body;

static int body_sink(void* ctx, const void* data, size_t len) {
    body* b = ctx;

    if (b->len + len >= b->cap) return 0;
    memcpy(b->text + b->len, data, len);
    b->len += len;
    b->text[b->len] = '\0';
    return 1;
}

/* GET `url` through the one HTTP client into `text` (NUL-terminated, at most cap-1 bytes). Adds the transport
 * requests made to *requests. 1 when the answer is a 200 that fit; 0 for any other status, a transport failure or
 * an oversize body (nothing to cache). Shared by the genre and songdb lookups. */
int sel_library_http_json(const char* url, char* text, size_t cap, uint32_t* requests) {
    int status;

    return sel_library_http_json_status(url, text, cap, requests, &status);
}

int sel_library_http_json_status(const char* url, char* text, size_t cap, uint32_t* requests, int* status) {
    body b;
    sel_http_req req;
    sel_http_res res;
    sel_http_err err;

    memset(&req, 0, sizeof req);
    memset(&res, 0, sizeof res);
    b.text = text;
    b.cap = cap;
    b.len = 0;
    text[0] = '\0';
    req.url = url;
    err = sel_http_request(&req, body_sink, &b, &res);
    if (requests != NULL) *requests += res.requests;
    *status = err == SEL_HTTP_OK ? (int)res.status : 0;
    return err == SEL_HTTP_OK && res.status == 200;
}

/* Copies the JSON string value of `"name":` into `out` (empty when absent or not a string). Handles \" \\ \/. */
int sel_json_string(const char* json, const char* name, char* out, size_t cap) {
    char pat[32];
    const char* p;
    size_t n = 0;

    out[0] = '\0';
    snprintf(pat, sizeof pat, "\"%s\"", name);
    p = strstr(json, pat);
    if (p == NULL) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == ':' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != '"') return 0;
    for (p++; *p != '\0' && *p != '"'; p++) {
        char c = *p;

        if (c == '\\' && p[1] != '\0') c = *++p;
        if (n + 1 < cap) out[n++] = c;
    }
    out[n] = '\0';
    return *p == '"';
}

/* Percent-encodes `name` into `out` (unreserved bytes pass). 1 when all of it fit, 0 when cut short. */
int sel_url_encode(const char* name, char* out, size_t cap) {
    static const char hex[] = "0123456789ABCDEF";
    size_t n = 0;

    for (; *name != '\0' && n + 4 < cap; name++) {
        unsigned char c = (unsigned char)*name;

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') {
            out[n++] = (char)c;
        } else {
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15u];
        }
    }
    out[n] = '\0';
    return *name == '\0';
}

static const char* base_name(const char* path) {
    const char* s = path;
    const char* p;

    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == ':' || *p == '\\') s = p + 1;
    }
    return s;
}

/* Asks the endpoint. Returns 1 when the reply is final (genre in `genre`, "" = no genre), 0 when the genre stays unknown. */
static int lookup(const char* key, const char* path, int64_t size, char* genre, sel_genre_stats* st) {
    char enc[NAME_ENC_MAX];
    char url[URL_MAX];
    char source[24];
    char text[REPLY_MAX];
    int status;

    (void)sel_url_encode(base_name(path), enc, sizeof enc);
    snprintf(url, sizeof url, "%s/api/genre/%s?name=%s&size=%lld", sel_devilbox_base(), key, enc, (long long)size);
    st->genre_lookups++;
    genre[0] = '\0';
    if (!sel_library_http_json_status(url, text, sizeof text, &st->http_requests, &status)) {
        if (status == 503) st->busy_503++;
        return 0; /* 503 budget/queue, 502, 404, transport: unknown, not cached */
    }
    if (sel_json_string(text, "source", source, sizeof source) && strcmp(source, "modarchive") == 0) {
        sel_json_string(text, "genre", genre, GENRE_MAX);
    }
    return 1;
}

int sel_library_genre_sync(sel_library* lib, sel_genre_stats* stats) {
    sel_genre_stats local;
    char buf[1400];
    int64_t after = 0, id = 0;
    int hold;

    if (stats == NULL) stats = &local;
    memset(stats, 0, sizeof *stats);
    if (lib == NULL) return 0;
    hold = (int64_t)time(NULL) < lib->genre_hold_until; /* I1392b: decided once per pass, so one pass is all-or-none */
    for (;;) {
        sel_genre_op op;
        const char* song;
        const char* path;
        char ukey[SEL_UADE_KEY_CHARS + 1u];
        char genre[GENRE_MAX];
        int64_t size;
        int cached;

        memset(&op, 0, sizeof op);
        op.op = SEL_GENRE_NEXT;
        op.after = after;
        op.out = buf;
        op.out_cap = sizeof buf;
        if (sel_genre_call(lib, &op, &id) < 0) return 0;
        if (id == 0) break;
        after = id;
        song = buf;
        path = buf + strlen(buf) + 1u;
        stats->songs++;
        size = sel_file_key(path, ukey);
        if (size < 0) {
            stats->unreadable++;
            continue;
        }
        if (!hold && !sel_library_songdb_resolve(lib, ukey, path, song, stats)) return 0; /* hold: no songdb ask either */
        memset(&op, 0, sizeof op);
        op.op = SEL_GENRE_GET;
        op.key = ukey;
        op.out = genre;
        op.out_cap = sizeof genre;
        cached = sel_genre_call(lib, &op, NULL);
        if (cached < 0) return 0;
        if (cached == 1) {
            stats->genre_cache_hits++;
        } else if (hold) {
            stats->held++; /* I1392b: back off after a 503; the song is asked again on a later pass */
            stats->unknown++;
            continue;
        } else if (!lookup(ukey, path, size, genre, stats)) {
            if (stats->busy_503 != 0u) {
                unsigned n = lib->genre_503_runs < 6u ? lib->genre_503_runs : 6u;
                int64_t len = (int64_t)60 << n;

                lib->genre_hold_until = (int64_t)time(NULL) + (len < 3600 ? len : 3600);
            }
            stats->unknown++;
            continue;
        } else {
            memset(&op, 0, sizeof op);
            op.op = SEL_GENRE_PUT;
            op.key = ukey;
            op.value = genre;
            op.at = (int64_t)time(NULL);
            if (sel_genre_call(lib, &op, NULL) < 0) return 0;
        }
        if (genre[0] == '\0') {
            stats->unknown++;
            continue;
        }
        memset(&op, 0, sizeof op);
        op.op = SEL_GENRE_APPLY;
        op.key = song;
        op.value = genre;
        if (sel_genre_call(lib, &op, NULL) == 1) stats->genre_set++;
    }
    if (stats->busy_503 != 0u) {
        lib->genre_503_runs++;
    } else if (stats->held == 0u) {
        lib->genre_503_runs = 0;
    }
    return 1;
}

#if !defined(SEL_LIBRARY_NO_THREAD)
/* shortcut: one turn runs the whole pass (other job kinds wait behind it); split into per-song steps like
 * scrape_step if a large library makes the pass block prefetch for too long. */
void sel_genre_job_run(sel_library* lib) {
    sel_genre_stats st;

    pthread_mutex_unlock(&lib->job_lock);
    (void)sel_library_genre_sync(lib, &st);
    pthread_mutex_lock(&lib->job_lock);
    lib->genre_stats = st;
}

void sel_library_genre_kick(sel_library* lib) {
    if (lib == NULL || !sel_job_start(lib)) return;
    pthread_mutex_lock(&lib->job_lock);
    lib->job_genre = 1;
    sel_job_wake(lib);
    pthread_mutex_unlock(&lib->job_lock);
}

void sel_library_genre_last(sel_library* lib, sel_genre_stats* out) {
    memset(out, 0, sizeof *out);
    if (lib == NULL || !lib->job_started) return;
    sel_job_wait(lib);
    pthread_mutex_lock(&lib->job_lock);
    *out = lib->genre_stats;
    pthread_mutex_unlock(&lib->job_lock);
}
#else
/* shortcut: no job thread (Amiga), so no background pass; add an idle poll step like sel_library_scrape_poll
 * when Amiga gets genre sync. */
void sel_library_genre_kick(sel_library* lib) {
    (void)lib;
}

void sel_library_genre_last(sel_library* lib, sel_genre_stats* out) {
    (void)lib;
    memset(out, 0, sizeof *out);
}
#endif
