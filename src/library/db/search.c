/* Library search on the worker (plan Phase 2, I149 and I150): LIBRARY_SEARCH, saved views and the
 * TSV catalogue import. Query text becomes SQL only through sel_query_compile; bare words are
 * served by the FTS5 index (prefix match per word), everything else by the compiled SQL with
 * keys sorted page by page (I198a). REGEXP is a SQL function backed by src/library/regex.c, so `key:/re/`
 * runs the same on the desktop and the 68k. */
#include "db_internal.h"

#include "../regex.h"
#include "../composer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void regexp_fn(sqlite3_context* ctx, int argc, sqlite3_value** argv) {
    const char* pat = (const char*)sqlite3_value_text(argv[0]);
    const char* txt = (const char*)sqlite3_value_text(argv[1]);
    int r;

    (void)argc;
    if (pat == NULL || txt == NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    r = sel_regex_match(pat, txt);
    if (r < 0) {
        sqlite3_result_error(ctx, "bad_regex", -1);
        return;
    }
    sqlite3_result_int(ctx, r);
}

/* Long FTS prefixes (I198b). The index has prefix lengths 2 and 3; a longer prefix makes FTS5 merge every
 * matching doclist into one buffer (fts5SetupPrefixIter), which does not fit the 512 KiB heap. So a word
 * of 4+ letters searches the streamed 3-letter prefix, and sel_fts_prefix() re-checks the full word against
 * the row's tokens. The check tokenizes with FTS5's own unicode61 tokenizer, so folding matches the index. */
#define FTS_WORDS 8
#define FTS_WORD_MAX 48

typedef struct {
    fts5_api* api;
    fts5_tokenizer tm;
    Fts5Tokenizer* tok;
} fts_tok;

typedef struct {
    int n;
    int len[FTS_WORDS];
    char w[FTS_WORDS][FTS_WORD_MAX];
} fts_words;

typedef struct {
    const fts_words* words;
    unsigned seen; /* bit per word already found as a prefix of a token */
    fts_words* collect;
} fts_scan;

static int fts_word_cb(void* c, int flags, const char* tok, int n, int start, int end) {
    fts_scan* sc = (fts_scan*)c;
    int i;

    (void)flags;
    (void)start;
    (void)end;
    if (sc->collect != NULL) {
        fts_words* w = sc->collect;
        if (w->n < FTS_WORDS && n < FTS_WORD_MAX) {
            memcpy(w->w[w->n], tok, (size_t)n);
            w->len[w->n++] = n;
        }
        return SQLITE_OK;
    }
    for (i = 0; i < sc->words->n; i++) {
        if (n >= sc->words->len[i] && memcmp(tok, sc->words->w[i], (size_t)sc->words->len[i]) == 0) {
            sc->seen |= 1u << i;
        }
    }
    return sc->seen == (1u << sc->words->n) - 1u ? SQLITE_DONE : SQLITE_OK;
}

static int fts_tokenize(fts_tok* t, fts_scan* sc, const char* text) {
    int rc = t->tm.xTokenize(t->tok, sc, FTS5_TOKENIZE_DOCUMENT, text, (int)strlen(text), fts_word_cb);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

static void fts_prefix_fn(sqlite3_context* ctx, int argc, sqlite3_value** argv) {
    fts_tok* t = (fts_tok*)sqlite3_user_data(ctx);
    fts_words* w = (fts_words*)sqlite3_get_auxdata(ctx, 0);
    fts_scan sc;
    int i;

    if (w == NULL) {
        const char* q = (const char*)sqlite3_value_text(argv[0]);
        w = (fts_words*)sqlite3_malloc((int)sizeof *w);
        if (w == NULL || q == NULL) {
            sqlite3_free(w);
            sqlite3_result_error_nomem(ctx);
            return;
        }
        memset(w, 0, sizeof *w);
        memset(&sc, 0, sizeof sc);
        sc.collect = w;
        if (fts_tokenize(t, &sc, q) != SQLITE_OK) {
            sqlite3_free(w);
            sqlite3_result_error(ctx, "fts_tokenize", -1);
            return;
        }
        sqlite3_set_auxdata(ctx, 0, w, sqlite3_free);
    }
    memset(&sc, 0, sizeof sc);
    sc.words = w;
    for (i = 1; i < argc && sc.seen != (1u << w->n) - 1u; i++) {
        const char* col = (const char*)sqlite3_value_text(argv[i]);
        if (col != NULL && fts_tokenize(t, &sc, col) != SQLITE_OK) {
            sqlite3_result_error(ctx, "fts_tokenize", -1);
            return;
        }
    }
    sqlite3_result_int(ctx, sc.seen == (1u << w->n) - 1u);
}

static void fts_tok_free(void* p) {
    fts_tok* t = (fts_tok*)p;
    if (t->tok != NULL) {
        t->tm.xDelete(t->tok);
    }
    sqlite3_free(t);
}

/* fts5_api through `SELECT fts5(?1)` with a pointer binding, then the unicode61 tokenizer. */
static int fts_open(sqlite3* db, fts_tok* t) {
    sqlite3_stmt* st = NULL;
    void* ctx = NULL;

    memset(t, 0, sizeof *t);
    if (sqlite3_prepare_v2(db, "SELECT fts5(?1)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_pointer(st, 1, (void*)&t->api, "fts5_api_ptr", NULL);
        sqlite3_step(st);
    }
    sqlite3_finalize(st);
    return t->api != NULL && t->api->xFindTokenizer(t->api, "unicode61", &ctx, &t->tm) == SQLITE_OK &&
           t->tm.xCreate(ctx, NULL, 0, &t->tok) == SQLITE_OK;
}

static int register_fts_prefix(sqlite3* db) {
    fts_tok* t = (fts_tok*)sqlite3_malloc((int)sizeof *t);

    if (t == NULL) {
        return 0;
    }
    if (fts_open(db, t)) {
        return sqlite3_create_function_v2(db, "sel_fts_prefix", -1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, t,
                                          fts_prefix_fn, NULL, NULL, fts_tok_free) == SQLITE_OK;
    }
    sqlite3_free(t);
    return 0;
}

/* The tokens unicode61 makes of a query word (I198d). A non-ASCII word folds (e with an acute accent becomes e),
 * so its length is the length of the folded token in characters, not the bytes typed; a word of punctuation
 * only makes no token at all. The same tokenizer as the index and sel_fts_prefix(), so the three agree. */
static int fts_fold_word(sqlite3* db, const char* w, size_t len, fts_words* out) {
    fts_tok t;
    fts_scan sc;
    int rc;

    memset(out, 0, sizeof *out);
    if (!fts_open(db, &t)) {
        return 0;
    }
    memset(&sc, 0, sizeof sc);
    sc.collect = out;
    rc = t.tm.xTokenize(t.tok, &sc, FTS5_TOKENIZE_DOCUMENT, w, (int)len, fts_word_cb);
    t.tm.xDelete(t.tok);
    return rc == SQLITE_OK || rc == SQLITE_DONE;
}

/* Characters (UTF-8 code points) in n bytes. */
static int utf8_chars(const char* s, int n) {
    int c = 0, i;

    for (i = 0; i < n; i++) {
        c += ((unsigned char)s[i] & 0xC0) != 0x80;
    }
    return c;
}

/* Bytes of the first k characters of s (n bytes). */
static int utf8_prefix_bytes(const char* s, int n, int k) {
    int i = 0;

    while (i < n && k > 0) {
        i++;
        while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) {
            i++;
        }
        k--;
    }
    return i;
}

/* 8C4F: sel_person(name) is the person key (sel_person_key, "" when none); sel_person_fts(name) is the song_fts query that finds
 * every artist spelling with the same words, so a person page seeks song_fts instead of scanning songs. */
static unsigned long g_person_calls; /* B39-REGRESSION-8C4F sentinel: sel_person() calls */

unsigned long sel_db_person_calls(void) { return g_person_calls; }

static void person_fn(sqlite3_context* ctx, int argc, sqlite3_value** argv) {
    char key[SEL_COMPOSER_MAX];

    (void)argc;
    g_person_calls++;
    sel_person_key((const char*)sqlite3_value_text(argv[0]), key, sizeof key);
    sqlite3_result_text(ctx, key, -1, SQLITE_TRANSIENT);
}

/* ARTIST-ONLINE-SONGS-8C4F: sel_person_in(credit, name) = sel_person_credited(credit, person key of name); co-credits count. */
static void person_in_fn(sqlite3_context* ctx, int argc, sqlite3_value** argv) {
    char key[SEL_COMPOSER_MAX];

    (void)argc;
    sel_person_key((const char*)sqlite3_value_text(argv[1]), key, sizeof key);
    sqlite3_result_int(ctx, sel_person_credited((const char*)sqlite3_value_text(argv[0]), key));
}

static void person_fts_fn(sqlite3_context* ctx, int argc, sqlite3_value** argv) {
    char canon[SEL_COMPOSER_MAX];
    char q[SEL_COMPOSER_MAX * 8];
    const char* w = canon;
    size_t o = 0;

    (void)argc;
    q[0] = '\0';
    if (sel_composer_canon((const char*)sqlite3_value_text(argv[0]), canon, sizeof canon)) {
        while (*w != '\0') { /* canon words hold letters and digits only, so they need no quote escaping */
            size_t len = strcspn(w, " ");

            if (o + len + 16u >= sizeof q) break;
            o += (size_t)snprintf(q + o, sizeof q - o, "%sartist:\"%.*s\"", o > 0 ? " AND " : "", (int)len, w);
            w += len;
            while (*w == ' ') w++;
        }
    }
    sqlite3_result_text(ctx, o > 0 ? q : "\"\"", -1, SQLITE_TRANSIENT); /* "" matches no row */
}

int sel_library_register_regexp(sqlite3* db) {
    return sqlite3_create_function(db, "regexp", 2, SQLITE_UTF8 | SQLITE_DETERMINISTIC, NULL, regexp_fn, NULL,
                                   NULL) == SQLITE_OK &&
           sqlite3_create_function(db, "sel_person", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, NULL, person_fn, NULL, NULL) == SQLITE_OK &&
           sqlite3_create_function(db, "sel_person_in", 2, SQLITE_UTF8 | SQLITE_DETERMINISTIC, NULL, person_in_fn, NULL, NULL) == SQLITE_OK &&
           sqlite3_create_function(db, "sel_person_fts", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, NULL, person_fts_fn, NULL, NULL) == SQLITE_OK &&
           register_fts_prefix(db);
}

/* Saved query lookup for `view:name`: the text lives in a per-compile slot, because the compiler
 * keeps reading the text of every view on its expansion stack. */
static const char* view_lookup(void* ctx, const char* name) {
    sel_library* lib = ctx;
    sqlite3_stmt* st = NULL;
    const char* text = NULL;

    if (lib->view_used >= sizeof lib->view_text / sizeof lib->view_text[0]) {
        return NULL;
    }
    if (sqlite3_prepare_v2(lib->db, "SELECT query FROM views WHERE name = ?1", -1, &st, NULL) != SQLITE_OK) {
        return NULL;
    }
    sqlite3_bind_text(st, 1, name, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW) {
        char* slot = lib->view_text[lib->view_used];
        const char* q = (const char*)sqlite3_column_text(st, 0);
        if (q != NULL && strlen(q) < sizeof lib->view_text[0]) {
            strcpy(slot, q);
            lib->view_used++;
            text = slot;
        }
    }
    sqlite3_finalize(st);
    return text;
}

static void set_error(sel_lib_job* job, const char* code) {
    strncpy(job->error, code, sizeof job->error - 1u);
    job->error[sizeof job->error - 1u] = '\0';
}

/* Maps the last SQLite failure on `db` to the engine's error vocabulary: an exhausted library heap is
 * out_of_memory, never bad_value (which stays for a statement SQLite rejects). */
static void set_sql_error(sel_lib_job* job, sqlite3* db) {
    int rc = sqlite3_errcode(db);

    set_error(job, (rc & 0xff) == SQLITE_NOMEM ? "out_of_memory" : "bad_value");
}

/* Bare words: letters, digits, `_`, non-ASCII (UTF-8) characters and blanks only, and none of the query operators. */
static int word_is_ascii(const char* w, size_t n) {
    size_t i;

    for (i = 0; i < n; i++) {
        if ((unsigned char)w[i] >= 0x80) {
            return 0;
        }
    }
    return 1;
}

static int is_bare_words(const char* t) {
    int words = 0;
    int in_word = 0;
    const char* w = t;

    for (; *t != '\0'; t++) {
        char c = *t;
        int alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                    (unsigned char)c >= 0x80;
        if (alnum) {
            if (!in_word) {
                w = t;
                words++;
            }
            in_word = 1;
        } else if (c == ' ') {
            if (in_word && ((t - w == 2 && strncmp(w, "or", 2) == 0) || (t - w == 3 && (strncmp(w, "and", 3) == 0 || strncmp(w, "not", 3) == 0)))) {
                return 0;
            }
            in_word = 0;
        } else {
            return 0;
        }
    }
    if (in_word && ((t - w == 2 && strncmp(w, "or", 2) == 0) || (t - w == 3 && (strncmp(w, "and", 3) == 0 || strncmp(w, "not", 3) == 0)))) {
        return 0;
    }
    return words > 0;
}

/* A query of punctuation only (no letter, digit, non-ASCII character, quote, bracket, `:` or `/`) tokenizes to
 * nothing, so no row can match it (I198d). */
static int punct_only(const char* t) {
    int any = 0;

    for (; *t != '\0'; t++) {
        unsigned char c = (unsigned char)*t;
        if (c == ' ') {
            continue;
        }
        if (c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
            c == '"' || c == '(' || c == ')' || c == ':' || c == '/') {
            return 0;
        }
        any = 1;
    }
    return any;
}

/* Sorted hits come in pages (I198a): `ORDER BY key LIMIT n` keeps at most n rows in the sorter, and the
 * next page starts after the last key copied. One sort over every hit holds all of them in the SQLite
 * heap, and a broad search over the attached index runs out of the 512 KiB heap of a 2 MB machine.
 * SQLite does not push the LIMIT of a UNION ALL into its arms (it sorts each arm whole, then merges), so
 * the user DB and the index run as two paged statements and collect() merges their sorted keys. */
static int page_rows(const sel_library* lib) {
    uint32_t n = lib->heap_bytes / 2048u;
    return n < 64u ? 64 : n > 16384u ? 16384 : (int)n;
}

/* Binds the FTS match text, or the compiled query's parameters. */
static void bind_query(sel_library* lib, sqlite3_stmt* st, const char* match) {
    unsigned i;

    if (match != NULL) {
        int px = sqlite3_bind_parameter_index(st, ":pfx");
        sqlite3_bind_text(st, 1, match, -1, SQLITE_STATIC);
        if (px > 0) {
            sqlite3_bind_text(st, px, lib->fts_long, -1, SQLITE_STATIC);
        }
        return;
    }
    for (i = 0; i < lib->query.nparams; i++) {
        const sel_query_param* p = &lib->query.params[i];
        if (p->is_int) {
            sqlite3_bind_int64(st, (int)i + 1, p->i);
        } else {
            sqlite3_bind_text(st, (int)i + 1, p->s, -1, SQLITE_STATIC);
        }
    }
}

/* Prepares `sql` with `arm` (one column named key) in its one %s and binds the query. NULL on an error. */
static sqlite3_stmt* prepare_arm(sel_library* lib, const char* sql, const char* arm, const char* match,
                                 sel_lib_job* job) {
    sqlite3_stmt* st = NULL;
    char* text = sqlite3_mprintf(sql, arm);

    if (text == NULL || sqlite3_prepare_v2(lib->db, text, -1, &st, NULL) != SQLITE_OK) {
        set_sql_error(job, lib->db);
        sqlite3_finalize(st);
        st = NULL;
    } else {
        bind_query(lib, st, match);
    }
    sqlite3_free(text);
    return st;
}

/* One paged statement over one schema. `after` is the last key taken from it (a copy in job->out). */
typedef struct {
    const char* arm;
    sqlite3_stmt* st;
    const char* after;
    int got;  /* rows of the current page stepped */
    int live; /* st holds a row */
} sel_page_arm;

/* Steps `a` to its next row, starting the next page when a full page ran out. 0 on an error. */
static int arm_step(sel_library* lib, sel_page_arm* a, int rows, sel_lib_job* job) {
    for (;;) {
        int rc = sqlite3_step(a->st);
        if (rc == SQLITE_ROW) {
            a->got++;
            a->live = 1;
            return 1;
        }
        a->live = 0;
        if (rc != SQLITE_DONE) {
            set_sql_error(job, lib->db);
            return 0;
        }
        if (a->got < rows) {
            return 1;
        }
        sqlite3_reset(a->st);
        sqlite3_bind_text(a->st, sqlite3_bind_parameter_index(a->st, ":after"), a->after, -1, SQLITE_STATIC);
        a->got = 0;
    }
}

void sel_library_set_sources_off(sel_library* lib, const char* csv) {
    if (lib == NULL) return;
    /* one writer (the engine thread), read by the worker: a torn read only skips or admits one row for one search */
    snprintf(lib->src_off, sizeof lib->src_off, "%s", csv != NULL ? csv : "");
}

void sel_library_set_hide_duplicates(sel_library* lib, const char* value) {
    if (lib == NULL) return;
    lib->hide_dups = value == NULL || strcmp(value, "off") != 0; /* default on */
}

int sel_library_csv_has(const char* csv, const char* id) {
    const char* p;
    size_t n;
    if (csv == NULL || id == NULL || id[0] == '\0') return 0;
    n = strlen(id);
    for (p = csv; *p != '\0';) {
        const char* end = strchr(p, ',');
        size_t len = end != NULL ? (size_t)(end - p) : strlen(p);
        if (len == n && strncmp(p, id, n) == 0) return 1;
        p += len;
        if (*p == ',') p++;
    }
    return 0;
}

int sel_library_key_source_off(sel_library* lib, const char* key) {
    char src[32];
    const char* colon;
    if (lib == NULL || lib->src_off[0] == '\0' || key == NULL) return 0;
    colon = strchr(key, ':');
    if (colon == NULL || (size_t)(colon - key) >= sizeof src) return 0;
    memcpy(src, key, (size_t)(colon - key));
    src[colon - key] = '\0';
    return sel_library_csv_has(lib->src_off, src);
}

/* Copies the sorted keys of `arm` (and of `arm_idx`, the same query over the attached index) into job->out
 * until they run out or one does not fit. A key equal to the one before it (the same song in the user DB
 * and the index) is copied once. */
static void collect(sel_library* lib, const char* arm, const char* arm_idx, const char* match, uint32_t max_hits,
                    sel_lib_job* job, int hide) {
    static const char PAGE[] = "SELECT key FROM (%s) WHERE key > :after ORDER BY key LIMIT :rows";
    sel_page_arm arms[2];
    const char* last = NULL; /* the last key copied into job->out */
    unsigned narms = arm_idx != NULL ? 2u : 1u, i;
    uint32_t used = 0;
    int rows = page_rows(lib), ok = 1;
    char* wrapped = NULL;
    char* wrapped_idx = NULL;
    char* limited[2] = {NULL, NULL};

    memset(arms, 0, sizeof arms);
    /* I1094c: hide every copy but the best, in SQL before paging so a page stays full. An index arm (idx.songs) carries the
     * dup_of its export copied from the main database; an index older than schema v18 has none, so its rows follow the main
     * database's group by key. */
    if (hide && lib->hide_dups) {
        wrapped = sqlite3_mprintf("SELECT q.key AS key FROM (%s) AS q WHERE NOT EXISTS"
                                  " (SELECT 1 FROM songs d WHERE d.key = q.key AND d.dup_of IS NOT NULL)", arm);
        if (wrapped == NULL) {
            set_error(job, "out_of_memory");
            return;
        }
        if (arm_idx != NULL) {
            wrapped_idx = sqlite3_mprintf(lib->idx_dup ? "SELECT q.key AS key FROM (%s) AS q WHERE NOT EXISTS"
                                                         " (SELECT 1 FROM idx.songs d WHERE d.key = q.key AND d.dup_of IS NOT NULL)"
                                                       : "SELECT q.key AS key FROM (%s) AS q WHERE NOT EXISTS"
                                                         " (SELECT 1 FROM songs d WHERE d.key = q.key AND d.dup_of IS NOT NULL)",
                                          arm_idx);
            if (wrapped_idx == NULL) {
                sqlite3_free(wrapped);
                set_error(job, "out_of_memory");
                return;
            }
        }
    }
    arms[0].arm = wrapped != NULL ? wrapped : arm;
    arms[1].arm = wrapped_idx != NULL ? wrapped_idx : arm_idx;
    if (max_hits > 0 && match != NULL) {
        /* I1416s2: a capped FTS query takes the first max_hits+1 hits in index order (no sort), then the paging sorts only those:
         * ORDER BY key over every hit of "mod*" walked hundreds of thousands of rows per page. The +1 is how the cap shows truncated. */
        limited[0] = sqlite3_mprintf("SELECT key FROM (%s LIMIT %u)", arms[0].arm, (unsigned)max_hits + 1u);
        limited[1] = arm_idx != NULL ? sqlite3_mprintf("SELECT key FROM (%s LIMIT %u)", arms[1].arm, (unsigned)max_hits + 1u) : NULL;
        if (limited[0] == NULL || (arm_idx != NULL && limited[1] == NULL)) {
            sqlite3_free(limited[0]);
            sqlite3_free(limited[1]);
            sqlite3_free(wrapped);
            sqlite3_free(wrapped_idx);
            set_error(job, "out_of_memory");
            return;
        }
        arms[0].arm = limited[0];
        arms[1].arm = limited[1];
    }
    for (i = 0; i < narms && ok; i++) {
        arms[i].after = "";
        arms[i].st = prepare_arm(lib, PAGE, arms[i].arm, match, job);
        if (arms[i].st == NULL) {
            ok = 0;
            break;
        }
        sqlite3_bind_text(arms[i].st, sqlite3_bind_parameter_index(arms[i].st, ":after"), "", -1, SQLITE_STATIC);
        sqlite3_bind_int(arms[i].st, sqlite3_bind_parameter_index(arms[i].st, ":rows"), rows);
        ok = arm_step(lib, &arms[i], rows, job);
    }
    while (ok && (arms[0].live || arms[1].live)) {
        sel_page_arm* t = &arms[0];
        const char* k;
        size_t n;
        if (!arms[0].live ||
            (arms[1].live && strcmp((const char*)sqlite3_column_text(arms[1].st, 0),
                                    (const char*)sqlite3_column_text(arms[0].st, 0)) < 0)) {
            t = &arms[1];
        }
        k = (const char*)sqlite3_column_text(t->st, 0);
        n = k != NULL ? strlen(k) + 1u : 0;
        if (n > 0 && sel_library_key_source_off(lib, k)) n = 0; /* a switched-off source (I265) */
        if (n > 0 && (last == NULL || strcmp(k, last) != 0)) {
            if (max_hits > 0 && job->count >= max_hits) {
                /* A per-row scan stops here: counting the rest would walk every row again (I198e). */
                job->truncated = 1;
                break;
            }
            if (used + n > job->out_cap) {
                /* This key did not fit: at least one more, not counted. Counting the rest was a second full scan
                 * of every hit (60 s on 672259 songs for "mod", I1416s). */
                job->truncated = 1;
                break;
            }
            memcpy(job->out + used, k, n);
            last = job->out + used;
            used += (uint32_t)n;
            job->count++;
        }
        if (last != NULL) {
            t->after = last; /* this key, or the equal one copied before it */
        }
        ok = arm_step(lib, t, rows, job);
    }
    for (i = 0; i < narms; i++) {
        sqlite3_finalize(arms[i].st);
    }
    sqlite3_free(limited[0]);
    sqlite3_free(limited[1]);
    sqlite3_free(wrapped);
    sqlite3_free(wrapped_idx);
}

/* I1408: albums.id of the song's album ("" when it has none), the seventh meta field; the Search Albums rows carry it so a click opens the album page. */
#define ALB_ID(t) SEL_ALBUM_ID_SQL(#t)

/* Fills job->meta with title, artist, format, duration, album, copies and albums.id for each key collected into job->out.
 * A row that does not fit, or has no match, gets seven empty fields so the rows stay aligned. */
static void collect_meta(sel_library* lib, sel_lib_job* job) {
    sqlite3_stmt* st = NULL;
    const char* key = job->out;
    uint32_t used = 0, i;

    job->meta_used = 0;
    if (job->meta == NULL || job->meta_cap == 0) {
        return;
    }
    if (sqlite3_prepare_v2(lib->db,
                           lib->has_index
                               ? (lib->idx_dup
                                      ? "SELECT name, artist, format, duration_ms, album, dup_members, "ALB_ID(songs)" FROM songs WHERE key = ?1"
                                        " UNION ALL SELECT name, artist, format, duration_ms, album, dup_members, "ALB_ID(idx.songs)" FROM idx.songs WHERE key = ?1"
                                      : "SELECT name, artist, format, duration_ms, album, dup_members, "ALB_ID(songs)" FROM songs WHERE key = ?1"
                                        " UNION ALL SELECT name, artist, format, duration_ms, album, 0, "ALB_ID(idx.songs)" FROM idx.songs WHERE key = ?1")
                               : "SELECT name, artist, format, duration_ms, album, dup_members, "ALB_ID(songs)" FROM songs WHERE key = ?1",
                           -1, &st, NULL) != SQLITE_OK) {
        st = NULL;
    }
    for (i = 0; i < job->count; i++) {
        const char* f[3] = {"", "", ""}, *album = "";
        char dur[32] = "", copies[16] = "", aid[24] = ""; /* copies: the group size when the song has several copies, else empty (I1094c) */
        /* two long long fields: 19 + 1 + 19 digits would not fit 16 */
        size_t need;
        int k;
        if (st != NULL) {
            sqlite3_reset(st);
            sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_ROW) {
                for (k = 0; k < 3; k++) {
                    const char* t = (const char*)sqlite3_column_text(st, k);
                    f[k] = t != NULL ? t : "";
                }
                album = (const char*)sqlite3_column_text(st, 4);
                album = album != NULL ? album : "";
                if (sqlite3_column_int64(st, 3) > 0) {
                    long long s = sqlite3_column_int64(st, 3) / 1000;
                    snprintf(dur, sizeof dur, "%lld:%02lld", s / 60, s % 60);
                }
                if (sqlite3_column_int64(st, 5) > 1) {
                    snprintf(copies, sizeof copies, "%lld", (long long)sqlite3_column_int64(st, 5));
                }
                if (sqlite3_column_int64(st, 6) > 0) {
                    snprintf(aid, sizeof aid, "%lld", (long long)sqlite3_column_int64(st, 6));
                }
            }
        }
        need = strlen(f[0]) + strlen(f[1]) + strlen(f[2]) + strlen(dur) + strlen(album) + strlen(copies) + strlen(aid) + 7u;
        if (used + need > job->meta_cap) {
            if (used + 7u > job->meta_cap) {
                break;
            }
            f[0] = f[1] = f[2] = album = "";
            dur[0] = copies[0] = aid[0] = '\0';
            need = 7u;
        }
        for (k = 0; k < 3; k++) {
            size_t n = strlen(f[k]) + 1u;
            memcpy(job->meta + used, f[k], n);
            used += (uint32_t)n;
        }
        memcpy(job->meta + used, dur, strlen(dur) + 1u);
        used += (uint32_t)strlen(dur) + 1u;
        memcpy(job->meta + used, album, strlen(album) + 1u);
        used += (uint32_t)strlen(album) + 1u;
        memcpy(job->meta + used, copies, strlen(copies) + 1u);
        used += (uint32_t)strlen(copies) + 1u;
        memcpy(job->meta + used, aid, strlen(aid) + 1u);
        used += (uint32_t)strlen(aid) + 1u;
        key += strlen(key) + 1u;
        job->meta_used = used;
    }
    sqlite3_finalize(st);
}

/* I1231: the FTS5 MATCH text of a bare-words query, shared by the library search and the per-source catalogue search.
 * Words longer than 3 letters keep their 3-letter prefix in the MATCH and go whole into lib->fts_long for sel_fts_prefix();
 * one-letter words only go there. Sets *nterms (MATCH terms) and *nlong (bytes of lib->fts_long). */
static void fts_match_build(sel_library* lib, const char* text, char* match, size_t cap, size_t* nterms_out, size_t* nlong_out) {
    size_t nlong = 0, nterms = 0;
    const char* p = text;
    size_t o = 0;
    lib->fts_long[0] = '\0';
    while (*p != '\0' && o + 6 < cap) {
        const char* w = p;
        size_t len, keep;
        if (*p == ' ') {
            match[o++] = *p++;
            continue;
        }
        while (*p != '\0' && *p != ' ') {
            p++;
        }
        len = (size_t)(p - w);
        if (len > cap - o - 6) {
            len = cap - o - 6;
        }
        keep = len;
        if (!word_is_ascii(w, len)) {
            /* Non-ASCII: the folded tokens decide (I198d). One character after folding is a per-row check,
             * as for one ASCII letter; longer than 3 searches the first 3 characters of the token. No token
             * at all (symbols) drops the word. */
            fts_words fw;
            int k;
            if (!fts_fold_word(lib->db, w, len, &fw)) {
                fw.n = 0;
            }
            for (k = 0; k < fw.n; k++) {
                int nc = utf8_chars(fw.w[k], fw.len[k]);
                int kb = nc > 3 ? utf8_prefix_bytes(fw.w[k], fw.len[k], 3) : fw.len[k];
                if ((nc == 1 || nc > 3) && nlong + (size_t)fw.len[k] + 1 < sizeof lib->fts_long) {
                    memcpy(lib->fts_long + nlong, fw.w[k], (size_t)fw.len[k]);
                    nlong += (size_t)fw.len[k];
                    lib->fts_long[nlong++] = ' ';
                    lib->fts_long[nlong] = '\0';
                }
                if (nc != 1 && o + (size_t)kb + 4 < cap) {
                    match[o++] = '"';
                    memcpy(match + o, fw.w[k], (size_t)kb);
                    o += (size_t)kb;
                    match[o++] = '"';
                    match[o++] = '*';
                    match[o++] = ' ';
                    nterms++;
                }
            }
            continue;
        }
        if (len == 1 && nlong + 2 < sizeof lib->fts_long) {
            /* No prefix index covers one letter: FTS5 would merge every doclist of the letter in memory.
             * The word leaves the MATCH and sel_fts_prefix() checks it against each row's tokens (I198c). */
            memcpy(lib->fts_long + nlong, w, len);
            nlong += len;
            lib->fts_long[nlong++] = ' ';
            lib->fts_long[nlong] = '\0';
            continue;
        }
        if (len > 3 && memchr(w, '_', len) == NULL && nlong + len + 1 < sizeof lib->fts_long) {
            /* the 3-letter prefix streams from the index; sel_fts_prefix checks the whole word */
            keep = 3;
            memcpy(lib->fts_long + nlong, w, len);
            nlong += len;
            lib->fts_long[nlong++] = ' ';
            lib->fts_long[nlong] = '\0';
        }
        match[o++] = '"';
        memcpy(match + o, w, keep);
        o += keep;
        match[o++] = '"';
        match[o++] = '*';
        nterms++;
    }
    match[o] = '\0';
    *nterms_out = nterms;
    *nlong_out = nlong;
}

enum { SHORT_QUERY_LETTERS = 3, SHORT_QUERY_HITS = 2000 };

void sel_library_search(sel_library* lib, sel_lib_job* job) {
    sel_library_test_slow("SELECTA_LIB_SEARCH_SLOW_MS"); /* I906g test knob: a search on a busy worker */
    lib->search_runs++;
    char sql_idx[SEL_QUERY_SQL_MAX + 64]; /* the compiled query over the attached index */
    char match[SEL_QUERY_TEXT_MAX * 2];
    static const char CHECK[] = " AND sel_fts_prefix(:pfx, songs.name, songs.artist, songs.format, songs.path)";
    char arm[256], arm_idx[256];
    size_t nlong = 0, nterms = 0;

    job->count = job->truncated = job->used_fts = 0;
    job->error[0] = '\0';
    if (punct_only(job->text)) {
        collect_meta(lib, job);
        return;
    }
    if (is_bare_words(job->text)) {
        fts_match_build(lib, job->text, match, sizeof match, &nterms, &nlong);
        if (nterms == 0 && nlong == 0) {
            /* every word tokenized to nothing: no row can match, and an empty MATCH is a syntax error */
            collect_meta(lib, job);
            return;
        }
        job->used_fts = 1;
        snprintf(arm, sizeof arm,
                 "SELECT songs.key AS key FROM song_fts JOIN songs ON songs.id = song_fts.rowid"
                 " WHERE song_fts MATCH ?1%s",
                 nlong > 0 ? CHECK : "");
        snprintf(arm_idx, sizeof arm_idx,
                 "SELECT songs.key AS key FROM idx.song_fts JOIN idx.songs AS songs ON songs.id = song_fts.rowid"
                 " WHERE song_fts MATCH ?1%s",
                 nlong > 0 ? CHECK : "");
        if (nterms == 0) {
            /* only one-letter words: an ordered scan of the songs key, O(page) memory, no FTS */
            snprintf(arm, sizeof arm, "SELECT songs.key AS key FROM songs WHERE 1%s", CHECK);
            snprintf(arm_idx, sizeof arm_idx, "SELECT songs.key AS key FROM idx.songs AS songs WHERE 1%s", CHECK);
            job->used_fts = 0;
        }
        {
            /* I1416s2: a 1-3 letter search matches hundreds of thousands of rows; it returns the first SHORT_QUERY_HITS (truncated is set) */
            uint32_t cap = nterms == 0 ? job->scan_max : 0;
            size_t len = strlen(job->text);
            while (len > 0 && job->text[len - 1] == ' ') len--;
            if (len <= SHORT_QUERY_LETTERS && (cap == 0 || cap > SHORT_QUERY_HITS)) cap = SHORT_QUERY_HITS;
            collect(lib, arm, lib->has_index ? arm_idx : NULL, match, cap, job, 1);
        }
    } else {
        lib->view_used = 0;
        if (!sel_query_compile(job->text, job->now, view_lookup, lib, &lib->query)) {
            set_error(job, lib->query.error);
            return;
        }
        if (lib->has_index) {
            /* The same query once more over the index: only the FROM table changes (the user tables a query
             * joins stay unqualified and resolve to the main DB first). Each copy has its own `?` numbers. */
            const char* where = strstr(lib->query.sql, " WHERE ");
            sqlite3_snprintf((int)sizeof sql_idx, sql_idx, "SELECT songs.key FROM idx.songs AS songs%s",
                             where != NULL ? where : "");
        }
        collect(lib, lib->query.sql, lib->has_index ? sql_idx : NULL, NULL, 0, job, !lib->query.all_copies);
    }
    collect_meta(lib, job);
}

void sel_library_save_view(sel_library* lib, sel_lib_job* job) {
    sqlite3_stmt* st = NULL;

    job->error[0] = '\0';
    lib->view_used = 0;
    if (!sel_query_compile(job->text2, job->now, view_lookup, lib, &lib->query)) {
        set_error(job, lib->query.error);
        return;
    }
    if (sqlite3_prepare_v2(lib->db, "INSERT OR REPLACE INTO views(name, query) VALUES(?1, ?2)", -1, &st, NULL) !=
        SQLITE_OK) {
        set_error(job, "bad_value");
        return;
    }
    sqlite3_bind_text(st, 1, job->text, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, job->text2, -1, SQLITE_STATIC);
    if (sqlite3_step(st) != SQLITE_DONE) {
        set_error(job, "bad_value");
    }
    sqlite3_finalize(st);
    job->count = 1;
}

/* TSV columns: key, source, path, name, artist, format, year. `#` lines and blank lines are skipped. */
void sel_library_import(sel_library* lib, sel_lib_job* job) {
    sqlite3_stmt* st = NULL;
    const char* p = job->text;

    job->count = 0;
    job->error[0] = '\0';
    if (sqlite3_exec(lib->db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(lib->db,
                           "INSERT INTO songs(key, source, path, name, artist, format, year)"
                           " VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7) ON CONFLICT(key) DO UPDATE SET"
                           " source = excluded.source, path = excluded.path, name = " SEL_SONG_TAG_KEEP(name) ","
                           " artist = " SEL_SONG_TAG_KEEP(artist) ", format = excluded.format, year = excluded.year",
                           -1, &st, NULL) != SQLITE_OK) {
        sqlite3_exec(lib->db, "ROLLBACK", NULL, NULL, NULL);
        set_error(job, "bad_value");
        return;
    }
    while (*p != '\0') {
        char line[512];
        size_t n = strcspn(p, "\n");
        char* f[7];
        unsigned nf = 0;
        char* c;
        unsigned i;

        if (n >= sizeof line) {
            p += n + (p[n] == '\n');
            continue;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        p += n + (p[n] == '\n');
        if (line[0] == '#' || line[0] == '\0') {
            continue;
        }
        for (c = line; nf < 7; c++) {
            f[nf++] = c;
            c = strchr(c, '\t');
            if (c == NULL) {
                break;
            }
            *c = '\0';
        }
        if (nf < 7) {
            continue;
        }
        sqlite3_reset(st);
        for (i = 0; i < 6; i++) {
            sqlite3_bind_text(st, (int)i + 1, f[i], -1, SQLITE_STATIC);
        }
        sqlite3_bind_int(st, 7, atoi(f[6]));
        if (sqlite3_step(st) == SQLITE_DONE) {
            job->count++;
        }
    }
    sqlite3_finalize(st);
    if (sel_dup_rebuild(lib->db) != SQLITE_OK) { /* I1094b: bulk write, one rebuild inside the transaction */
        sqlite3_exec(lib->db, "ROLLBACK", NULL, NULL, NULL);
        set_error(job, "bad_value");
        job->count = 0;
        return;
    }
    sqlite3_exec(lib->db, "COMMIT", NULL, NULL, NULL);
}

/* I1231: one FTS5 query over the synced rows of several sources, grouped by source: up to job->scan_max hits per source,
 * each source's in key order. The catalogue search of a fan-out used to run `source:=id (words)` once per source, which
 * compiles to LIKE '%word%' over name, artist and path: a scan of every row of the library, per source, one after another
 * on the worker (3.7 s cold for modland alone on a 650k-row library). This is the library search's own bare-words FTS arm,
 * restricted to the sources and partitioned by source, in one statement.
 * In: text = the query (bare words), text2 = the source ids separated by spaces (at most SEL_LIB_GROUP_SOURCES_MAX).
 * Out: count records in `out`, each five NUL terminated fields: source, key, title, artist, format. error "not_fts" when
 * the query is not bare words with an FTS term (the caller searches each source on its own then). */
void sel_library_search_sources(sel_library* lib, sel_lib_job* job) {
    static const char CHECK[] = " AND sel_fts_prefix(:pfx, songs.name, songs.artist, songs.format, songs.path)";
    char match[SEL_QUERY_TEXT_MAX * 2];
    char ids[SEL_LIB_GROUP_SOURCES_MAX][32];
    char in[SEL_LIB_GROUP_SOURCES_MAX * 5 + 8];
    char* arm;
    char* sql;
    const char* p;
    sqlite3_stmt* st = NULL;
    size_t nterms = 0, nlong = 0, o = 0;
    unsigned nids = 0, i;
    uint32_t used = 0;
    int px, rc;

    job->count = job->truncated = job->used_fts = 0;
    job->error[0] = '\0';
    lib->search_sources_runs++;
    if (job->text == NULL || job->text2 == NULL || !is_bare_words(job->text)) {
        set_error(job, "not_fts");
        return;
    }
    fts_match_build(lib, job->text, match, sizeof match, &nterms, &nlong);
    if (nterms == 0) {
        set_error(job, "not_fts"); /* one-letter words only: a per-row scan, the per-source path caps it (I198e) */
        return;
    }
    in[0] = '\0';
    for (p = job->text2; *p != '\0' && nids < SEL_LIB_GROUP_SOURCES_MAX;) {
        size_t n = strcspn(p, " ");
        if (n > 0 && n < sizeof ids[0]) {
            memcpy(ids[nids], p, n);
            ids[nids][n] = '\0';
            o += (size_t)snprintf(in + o, sizeof in - o, "%s?%u", nids > 0 ? "," : "", nids + 3u);
            nids++;
        }
        p += n;
        p += *p == ' ';
    }
    if (nids == 0) {
        return;
    }
    job->used_fts = 1;
    arm = sqlite3_mprintf("SELECT songs.source AS source, songs.key AS key, COALESCE(songs.name, '') AS name,"
                          " COALESCE(songs.artist, '') AS artist, COALESCE(songs.format, '') AS format"
                          " FROM main.song_fts JOIN main.songs AS songs ON songs.id = song_fts.rowid"
                          " WHERE song_fts MATCH ?1%s AND songs.source IN (%s)%s",
                          nlong > 0 ? CHECK : "", in, lib->hide_dups ? " AND songs.dup_of IS NULL" : "");
    if (arm != NULL && lib->has_index) {
        char* both = sqlite3_mprintf("%s UNION SELECT songs.source, songs.key, COALESCE(songs.name, ''), COALESCE(songs.artist, ''),"
                                     " COALESCE(songs.format, '') FROM idx.song_fts JOIN idx.songs AS songs ON songs.id = song_fts.rowid"
                                     " WHERE song_fts MATCH ?1%s AND songs.source IN (%s)",
                                     arm, nlong > 0 ? CHECK : "", in);
        sqlite3_free(arm);
        arm = both;
    }
    sql = arm != NULL ? sqlite3_mprintf("SELECT source, key, name, artist, format FROM (SELECT q.*, ROW_NUMBER() OVER"
                                        " (PARTITION BY q.source ORDER BY q.key) AS rn FROM (%s) AS q) WHERE rn <= ?2"
                                        " ORDER BY source, key",
                                        arm)
                      : NULL;
    sqlite3_free(arm);
    if (sql == NULL) {
        set_error(job, "out_of_memory");
        return;
    }
    rc = sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL);
    sqlite3_free(sql);
    if (rc != SQLITE_OK) {
        set_sql_error(job, lib->db);
        return;
    }
    sqlite3_bind_text(st, 1, match, -1, SQLITE_STATIC);
    sqlite3_bind_int64(st, 2, job->scan_max > 0 ? (sqlite3_int64)job->scan_max : (sqlite3_int64)1 << 30);
    for (i = 0; i < nids; i++) {
        sqlite3_bind_text(st, (int)i + 3, ids[i], -1, SQLITE_STATIC);
    }
    px = sqlite3_bind_parameter_index(st, ":pfx");
    if (px > 0) {
        sqlite3_bind_text(st, px, lib->fts_long, -1, SQLITE_STATIC);
    }
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        uint32_t need = 0;
        int c;
        for (c = 0; c < 5; c++) {
            need += (uint32_t)sqlite3_column_bytes(st, c) + 1u;
        }
        if (used + need > job->out_cap) {
            job->truncated++;
            continue;
        }
        for (c = 0; c < 5; c++) {
            const unsigned char* t = sqlite3_column_text(st, c);
            uint32_t n = (uint32_t)sqlite3_column_bytes(st, c);
            if (n > 0 && t != NULL) memcpy(job->out + used, t, n);
            used += n;
            job->out[used++] = '\0';
        }
        job->count++;
    }
    if (rc != SQLITE_DONE) {
        set_sql_error(job, lib->db);
    }
    sqlite3_finalize(st);
}

void sel_library_search_counts(const sel_library* lib, uint32_t* searches, uint32_t* grouped) {
    if (searches != NULL) *searches = lib != NULL ? lib->search_runs : 0u;
    if (grouped != NULL) *grouped = lib != NULL ? lib->search_sources_runs : 0u;
}
