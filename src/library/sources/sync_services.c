/* Engine side of the net and catalogue host services (I517 D2). A source sees only sel_net and sel_catalogue; this
 * file turns the calls into sync_net.c requests and library requests. */
#include "sync_host.h"

#include "../cache.h"
#include "../composer.h"
#include "../local.h"
#include "../query.h"
#include "../source.h"
#include "../net/backoff.h"
#include "../net/http.h"
#include "sync_net.h"
#include "sync_util.h"

#include <selecta/catalogue.h>
#include <selecta/engine.h>
#include <selecta/net.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BATCH_ROWS 128u
#define BATCH_ARENA (BATCH_ROWS * 384u)

typedef struct sel_cat_batch {
    char source[SEL_SOURCE_ID_MAX + 1u];
    sel_scan_row rows[BATCH_ROWS];
    uint32_t count;
    uint32_t used;
    uint32_t batches;
    int failed;
    int prunes;      /* RADIO-DBLCLICK-8C4F: the source has SEL_SOURCE_SYNC_PRUNES; `seen` collects every listed path */
    char** seen;
    uint32_t seen_n, seen_cap;
    char arena[BATCH_ARENA];
} sel_cat_batch;

/* ---- net ---- */

/* A failed GET logs its HTTP status and URL through the host log, so a source that never syncs says why
 * (SYNC-AGAIN-D4F7). `status` is what sel_sync_net_* returned: 0 means no response at all, and
 * SEL_NET_CONTENT_REJECTED a 200 whose body failed the content check. */
static int net_logged(const sel_host* host, const char* what, const char* url, int status, int want) {
    char msg[320];

    if (status == want || host == NULL || host->log == NULL) {
        return status;
    }
    if (status == 0) {
        snprintf(msg, sizeof msg, "sync %s failed: no HTTP response: %.240s", what, url);
    } else if (status == SEL_NET_CONTENT_REJECTED) {
        snprintf(msg, sizeof msg, "sync %s failed: content rejected: %.240s", what, url);
    } else {
        snprintf(msg, sizeof msg, "sync %s failed: HTTP %d: %.240s", what, status, url);
    }
    host->log(host, SEL_LOG_WARN, msg);
    return status;
}

static int net_get_file(const sel_host* host, const char* url, const char* path, uint32_t* requests,
                        unsigned long* bytes) {
    return net_logged(host, "GET", url, sel_sync_net_get_file(url, path, requests, bytes), 200);
}

static int net_get_file_wait(const sel_host* host, const char* url, const char* path, uint32_t first_byte_ms,
                             uint32_t* requests, unsigned long* bytes) {
    return net_logged(host, "GET", url,
                      sel_sync_net_get_file_wait(url, path, (unsigned)first_byte_ms, requests, bytes), 200);
}

static int net_get_file_checked(const sel_host* host, const char* url, const char* path, sel_net_check check,
                                uint32_t* requests, unsigned long* bytes) {
    return net_logged(host, "GET", url, sel_sync_net_get_file_checked(url, path, check, requests, bytes), 200);
}

static int net_get_range(const sel_host* host, const char* url, const char* path, unsigned long from,
                         unsigned long to, uint32_t* requests, unsigned long* bytes) {
    return net_logged(host, "range GET", url, sel_sync_net_get_range(url, path, from, to, requests, bytes), 206);
}

static int net_head_length(const sel_host* host, const char* url, uint32_t* requests, unsigned long* length) {
    (void)host;
    return sel_sync_net_head_length(url, requests, length);
}

static void net_pause(const sel_host* host, uint32_t ms) {
    sel_sync_net_pause(host, ms);
}

typedef struct mem_sink {
    uint8_t* buf;
    uint32_t cap, got;
} mem_sink;

static int mem_sink_write(void* ctx, const void* data, size_t len) {
    mem_sink* m = ctx;
    size_t room = m->cap - m->got;

    memcpy(m->buf + m->got, data, len < room ? len : room);
    m->got += (uint32_t)(len < room ? len : room);
    return 1;
}

static void mem_sink_rewind(void* ctx) {
    ((mem_sink*)ctx)->got = 0;
}

/* 429 handling is shared (net/backoff.c): up to 3 retries, each after the server's Retry-After (clamped). */
static int net_request_ex(const sel_host* host, const char* url, const char* user_agent, const char* const* headers,
                          void* buf, uint32_t cap, uint32_t* got, uint32_t* requests) {
    sel_http_req req;
    sel_http_res res;
    mem_sink m;

    (void)host;
    memset(&req, 0, sizeof req);
    memset(&res, 0, sizeof res);
    m.buf = buf;
    m.cap = cap;
    m.got = 0;
    req.url = url;
    req.user_agent = user_agent;
    req.headers = headers;
    (void)sel_http_request_retry(&req, mem_sink_write, &m, &res, 3u, mem_sink_rewind, NULL);
    if (got != NULL) {
        *got = m.got;
    }
    if (requests != NULL) {
        *requests += res.requests;
    }
    return res.status;
}

static int net_request(const sel_host* host, const char* url, void* buf, uint32_t cap, uint32_t* got,
                       uint32_t* requests) {
    return net_request_ex(host, url, NULL, NULL, buf, cap, got, requests);
}

static const sel_net g_net = {net_get_file,         net_get_range, net_head_length, net_pause, net_request,
                              net_get_file_checked, net_request_ex, net_get_file_wait};

static const sel_net* host_net(const sel_host* host) {
    (void)host;
    return &g_net;
}

/* ---- catalogue ---- */

static sel_sync_ctx* ctx_of(const sel_host* host) {
    return (sel_sync_ctx*)host->ctx;
}

static int cat_flush(sel_sync_ctx* c) {
    sel_cat_batch* b = c->batch;
    int ok;

    if (sel_library_task_cancelled(c->scfg.lib)) { /* I782: Cancel in the UI ends the sync at its next batch */
        b->failed = 1;
        return 0;
    }
    ok = sel_sync_flush_scan(&c->scfg, b->rows, &b->count, &b->batches, &b->failed) && (b->used = 0, 1);
    c->rows_done = b->count;
    return ok;
}

static int cat_begin(const sel_host* host, const char* source_id) {
    sel_sync_ctx* c = ctx_of(host);

    if (c->batch != NULL || c->scfg.lib == NULL || source_id == NULL || strlen(source_id) > SEL_SOURCE_ID_MAX) {
        return 0;
    }
    c->batch = host->mem_alloc(host, sizeof *c->batch, SEL_MEM_FAST);
    if (c->batch == NULL) {
        return 0;
    }
    memset(c->batch, 0, sizeof *c->batch);
    strcpy(c->batch->source, source_id);
    c->batch->prunes = sel_source_find(source_id) != NULL && (sel_source_find(source_id)->flags & SEL_SOURCE_SYNC_PRUNES) != 0;
    return 1;
}

static const char* arena_copy(sel_cat_batch* b, const char* s) {
    size_t n;
    char* p;

    if (s == NULL) {
        s = "";
    }
    n = strlen(s) + 1u;
    if (n > BATCH_ARENA - b->used) {
        return NULL;
    }
    p = b->arena + b->used;
    memcpy(p, s, n);
    b->used += (uint32_t)n;
    return p;
}

static int fill_row(sel_cat_batch* b, sel_scan_row* r, const sel_catalogue_song* s) {
    char credit_artist[SEL_COMPOSER_MAX];
    char credit_group[SEL_COMPOSER_MAX];
    int32_t credit_year = 0;
    const char* artist = s->artist;
    const char* album = s->album;
    const char* group = s->group;

    r->year = s->year;
    /* I1443b: a SID's header author/released give the artist (only when the source named none: MUSICIANS/ folder wins), the
     * group (album) and the year. */
    if ((s->sid_author != NULL || s->sid_released != NULL) &&
        sel_sid_credit("SID", s->sid_author ? s->sid_author : "", s->sid_released ? s->sid_released : "", credit_artist,
                       sizeof credit_artist, credit_group, sizeof credit_group, &credit_year)) {
        if (artist == NULL || artist[0] == '\0') {
            artist = credit_artist;
        }
        if (album == NULL || album[0] == '\0') {
            album = credit_group;
        }
        if (group == NULL || group[0] == '\0') {
            group = credit_group;
        }
        if (r->year == 0) {
            r->year = credit_year;
        }
    }
    r->source = b->source;
    r->path = arena_copy(b, s->path);
    r->format = arena_copy(b, s->format);
    r->artist = arena_copy(b, artist);
    r->album = arena_copy(b, album);
    r->name = arena_copy(b, s->name);
    r->md5 = arena_copy(b, s->md5);
    r->size = s->size;
    r->duration_ms = s->duration_ms;
    r->genre = s->genre != NULL && s->genre[0] != '\0' ? arena_copy(b, s->genre) : NULL;
    r->publisher = group != NULL && group[0] != '\0' ? arena_copy(b, group) : NULL;
    r->genre = s->genre != NULL && s->genre[0] != '\0' ? arena_copy(b, s->genre) : NULL;
    return r->path && r->format && r->artist && r->album && r->name && r->md5 &&
           (group == NULL || group[0] == '\0' || r->publisher) && (s->genre == NULL || s->genre[0] == '\0' || r->genre);
}

/* RADIO-DBLCLICK-8C4F: remember one listed path (recorded before the row is written, so a row that fails to store is never pruned). */
static int seen_add(sel_cat_batch* b, const char* path) {
    size_t len = strlen(path) + 1u;
    char* p;

    if (b->seen_n == b->seen_cap) {
        uint32_t cap = b->seen_cap ? b->seen_cap * 2u : 256u;
        char** grown = (char**)realloc(b->seen, cap * sizeof *grown);

        if (grown == NULL) {
            return 0;
        }
        b->seen = grown;
        b->seen_cap = cap;
    }
    if ((p = (char*)malloc(len)) == NULL) {
        return 0;
    }
    memcpy(p, path, len);
    b->seen[b->seen_n++] = p;
    return 1;
}

static int cat_song(const sel_host* host, const sel_catalogue_song* s) {
    sel_sync_ctx* c = ctx_of(host);
    sel_cat_batch* b = c->batch;
    size_t need;

    if (b == NULL || s == NULL) {
        return 0;
    }
    if (b->prunes && s->path != NULL && !seen_add(b, s->path)) {
        b->failed = 1; /* an incomplete seen list must never prune */
        return 0;
    }
    need = 6u;
    need += (s->path ? strlen(s->path) : 0) + (s->format ? strlen(s->format) : 0) + (s->artist ? strlen(s->artist) : 0) +
            (s->album ? strlen(s->album) : 0) + (s->name ? strlen(s->name) : 0) + (s->md5 ? strlen(s->md5) : 0) +
            (s->group ? strlen(s->group) + 1u : 0) + (s->genre ? strlen(s->genre) + 1u : 0);
    if (s->sid_author != NULL || s->sid_released != NULL) {
        need += 3u * SEL_COMPOSER_MAX; /* I1443b: the split SID credit (I1521a: the group twice, album and publisher) */
    }
    if (need > BATCH_ARENA) {
        return 0;
    }
    if (b->count == BATCH_ROWS || need > BATCH_ARENA - b->used) {
        if (!cat_flush(c)) {
            return 0;
        }
    }
    if (s->cover_url != NULL && s->cover_url[0] != '\0' && s->path != NULL) {
        sel_library_cover_url_put(c->scfg.lib, b->source, s->path, s->cover_url);
    }
    return fill_row(b, &b->rows[b->count++], s);
}

static int cat_remove(const sel_host* host, const char* const* paths, uint32_t count) {
    sel_sync_ctx* c = ctx_of(host);
    sel_remove_batch rb;

    if (c->batch == NULL || !cat_flush(c)) {
        return 0;
    }
    if (count == 0) {
        return 1;
    }
    rb.source = c->batch->source;
    rb.paths = paths;
    rb.count = count;
    if (!sel_sync_request(&c->scfg, SEL_LIB_REQ_REMOVE, &rb)) {
        c->batch->failed = 1;
        return 0;
    }
    return 1;
}

static int cat_move(const sel_host* host, const char* from, const sel_catalogue_song* to) {
    sel_sync_ctx* c = ctx_of(host);
    sel_scan_row row;
    sel_move mv;

    if (c->batch == NULL || to == NULL || !cat_flush(c)) {
        return 0;
    }
    memset(&row, 0, sizeof row);
    row.source = c->batch->source;
    row.path = to->path ? to->path : "";
    row.format = to->format ? to->format : "";
    row.artist = to->artist ? to->artist : "";
    row.album = to->album ? to->album : "";
    row.name = to->name ? to->name : "";
    row.md5 = to->md5 ? to->md5 : "";
    row.size = to->size;
    row.duration_ms = to->duration_ms;
    row.year = to->year;
    mv.source = c->batch->source;
    mv.from = from;
    mv.to = &row;
    if (!sel_sync_request(&c->scfg, SEL_LIB_REQ_MOVE, &mv)) {
        c->batch->failed = 1;
        return 0;
    }
    return 1;
}

static void cat_end(const sel_host* host) {
    sel_sync_ctx* c = ctx_of(host);

    if (c->batch != NULL) {
        uint32_t i;

        for (i = 0; i < c->batch->seen_n; i++) {
            free(c->batch->seen[i]);
        }
        free(c->batch->seen);
        host->mem_free(host, c->batch);
        c->batch = NULL;
    }
}

static int cat_commit(const sel_host* host) {
    sel_sync_ctx* c = ctx_of(host);
    int ok;

    if (c->batch == NULL) {
        return 0;
    }
    ok = cat_flush(c) && !c->batch->failed;
    if (ok && c->batch->prunes && c->batch->seen_n != 0u) {
        /* RADIO-DBLCLICK-8C4F: only a complete, committed listing prunes; abort and every failure above skip this */
        sel_remove_batch keep;

        keep.source = c->batch->source;
        keep.paths = (const char* const*)c->batch->seen;
        keep.count = c->batch->seen_n;
        ok = sel_sync_request(&c->scfg, SEL_LIB_REQ_PRUNE, &keep);
    }
    cat_end(host);
    return ok;
}

static void cat_abort(const sel_host* host) {
    cat_end(host);
}

static int cat_cache_dir(const sel_host* host, const char* source_id, char* out, uint32_t n) {
    sel_cache cache;

    (void)host;
    sel_cache_init(&cache, NULL, sel_net_amiga_route());
    return snprintf(out, n, "%s/sync/%s", cache.dir, source_id) < (int)n && sel_config_mkdir(out);
}


static int cat_list_dir(const sel_host* host, const char* path, const sel_catalogue_dir_sink* sink) {
    sel_browse b;
    uint32_t i;
    int ok;

    if (sink == NULL || !sel_browse_init(&b, host, 4096u, 256u * 1024u)) {
        return 0;
    }
    ok = sel_browse_list(&b, path);
    for (i = 0; ok && i < b.count; i++) {
        if (sink->entry(sink->ctx, b.text + b.entries[i].name_offset, b.entries[i].is_dir != 0)) {
            break;
        }
    }
    sel_browse_free(&b, host);
    return ok;
}

static int64_t cat_now(const sel_host* host) {
    return ctx_of(host)->scfg.now;
}

static int32_t cat_annotate(const sel_host* host, const sel_catalogue_note* notes, uint32_t count) {
    sel_sync_ctx* c = ctx_of(host);
    sel_annotation* a;
    sel_sticker* st;
    sel_annotate_batch b;
    sel_message reply;
    uint32_t i, j, total = 0, used = 0;
    int32_t matched = -1;

    if (c->batch == NULL || notes == NULL || !cat_flush(c)) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        total += notes[i].sticker_n;
    }
    a = host->mem_alloc(host, (size_t)(count + 1u) * sizeof *a, SEL_MEM_FAST);
    st = host->mem_alloc(host, (size_t)(total + 1u) * sizeof *st, SEL_MEM_FAST);
    if (a != NULL && st != NULL) {
        for (i = 0; i < count; i++) {
            a[i].path = notes[i].path;
            a[i].md5 = notes[i].md5;
            a[i].duration_ms = notes[i].duration_ms;
            a[i].stickers = st + used;
            a[i].sticker_n = notes[i].sticker_n;
            for (j = 0; j < notes[i].sticker_n; j++, used++) {
                st[used].name = notes[i].stickers[j].name;
                st[used].value = notes[i].stickers[j].value;
            }
        }
        b.source = c->batch->source;
        b.items = a;
        b.count = count;
        memset(&reply, 0, sizeof reply);
        if (sel_library_request(c->scfg.lib, SEL_LIB_REQ_ANNOTATE, &b, &reply) && reply.args[1].v.i == 0) {
            matched = (int32_t)reply.args[0].v.i;
        } else {
            c->batch->failed = 1;
        }
    }
    if (a != NULL) {
        host->mem_free(host, a);
    }
    if (st != NULL) {
        host->mem_free(host, st);
    }
    return matched;
}

static int cat_state_get(const sel_host* host, const char* key, void* buf, uint32_t cap, uint32_t* len) {
    sel_sync_ctx* c = ctx_of(host);
    sel_srcstate_op op;
    sel_message reply;

    if (c->batch == NULL || key == NULL || len == NULL) {
        return 0;
    }
    memset(&op, 0, sizeof op);
    op.source = c->batch->source;
    op.key = key;
    op.data = buf;
    op.cap = cap;
    memset(&reply, 0, sizeof reply);
    if (!sel_library_request(c->scfg.lib, SEL_LIB_REQ_SRCSTATE, &op, &reply) || reply.args[1].v.i != 0) {
        return 0;
    }
    *len = op.len;
    return reply.args[0].v.i != 0;
}

static int cat_state_set(const sel_host* host, const char* key, const void* data, uint32_t len) {
    sel_sync_ctx* c = ctx_of(host);
    sel_srcstate_op op;
    sel_message reply;

    if (c->batch == NULL || key == NULL || !cat_flush(c)) {
        return 0;
    }
    memset(&op, 0, sizeof op);
    op.source = c->batch->source;
    op.key = key;
    op.data = (void*)data;
    op.len = len;
    op.set = 1;
    memset(&reply, 0, sizeof reply);
    return sel_library_request(c->scfg.lib, SEL_LIB_REQ_SRCSTATE, &op, &reply) && reply.args[1].v.i == 0;
}

static void cat_progress(const sel_host* host, uint32_t done, uint32_t total) {
    sel_sync_ctx* c = ctx_of(host);

    c->prog_done = done;
    c->prog_total = total;
}

/* I1053a: the catalogue search of every archive source. One query text, scoped to the source with the exact-match key
 * (source:=id), through sel_library_run: the same serialised call-lock path the sync's batches use, so the fan-out's job
 * thread never touches the database handle. The hits are the library search's own (FTS), not a second engine. */
#define CAT_SEARCH_HITS 40u
#define CAT_SEARCH_KEY_BYTES 256u
#define CAT_SEARCH_META_BYTES 512u

/* I1231: the catalogue search of several sources in ONE library request (SEL_LIB_REQ_SEARCH_SOURCES): one FTS5 query over
 * the synced rows, grouped by source, so a fan-out's catalogue sections fill at once instead of one LIKE scan of the whole
 * library per source behind the call lock. rc[i] gets the hits delivered to outs[i], or SEL_CATALOGUE_NOT_SYNCED when that
 * source has no rows yet. Returns 1 when it ran, 0 when the query needs each source's own search (not bare words with an
 * FTS term: cat_search's compiled path), -1 on a failure. */
static int cat_search_many(const sel_host* host, const char* const* source_ids, uint32_t n, const char* query,
                           sel_search_sink* outs, int* rc) {
    sel_sync_ctx* c = ctx_of(host);
    sel_library* lib = c->scfg.lib;
    sel_lib_job job;
    char ids[SEL_LIB_GROUP_SOURCES_MAX * (SEL_SOURCE_ID_MAX + 1u) + 1u];
    char* buf;
    const char* r;
    uint32_t i, cap, nq = 0;
    size_t o = 0;
    int ran = 1;

    if (lib == NULL || source_ids == NULL || query == NULL || outs == NULL || rc == NULL || n == 0u ||
        n > SEL_LIB_GROUP_SOURCES_MAX) {
        return -1;
    }
    ids[0] = '\0';
    for (i = 0; i < n; i++) {
        const sel_source* src = sel_source_find(source_ids[i]);
        rc[i] = 0;
        if (src != NULL && (src->flags & SEL_SOURCE_SYNCS) != 0u && sel_library_source_songs(lib, source_ids[i]) <= 0) {
            rc[i] = SEL_CATALOGUE_NOT_SYNCED; /* I1053b: nothing to search until the user syncs */
            continue;
        }
        o += (size_t)snprintf(ids + o, sizeof ids - o, "%s%s", nq > 0 ? " " : "", source_ids[i]);
        nq++;
    }
    if (nq == 0) {
        return 1;
    }
    cap = nq * CAT_SEARCH_HITS * (CAT_SEARCH_KEY_BYTES + CAT_SEARCH_META_BYTES);
    buf = host->mem_alloc(host, cap, SEL_MEM_FAST);
    if (buf == NULL) {
        return -1;
    }
    memset(&job, 0, sizeof job);
    job.text = query;
    job.text2 = ids;
    job.now = (long long)time(NULL);
    job.out = buf;
    job.out_cap = cap;
    job.scan_max = CAT_SEARCH_HITS;
    if (!sel_library_run(lib, SEL_LIB_REQ_SEARCH_SOURCES, &job)) {
        ran = -1;
    } else if (strcmp(job.error, "not_fts") == 0) {
        ran = 0;
    } else if (job.error[0] != '\0') {
        ran = -1;
    } else {
        /* records: source, key, title, artist, format; grouped by source */
        for (i = 0, r = buf; i < job.count; i++) {
            const char* src = r;
            const char* key = src + strlen(src) + 1u;
            const char* title = key + strlen(key) + 1u;
            const char* artist = title + strlen(title) + 1u;
            const char* format = artist + strlen(artist) + 1u;
            size_t idlen = strlen(src);
            const char* path = strncmp(key, src, idlen) == 0 && key[idlen] == ':' ? key + idlen + 1u : key;
            uint32_t s;

            r = format + strlen(format) + 1u;
            for (s = 0; s < n && strcmp(source_ids[s], src) != 0; s++) {
            }
            if (s < n && rc[s] >= 0 && outs[s].row != NULL && outs[s].row(outs[s].ctx, path, title, artist, format)) {
                rc[s]++;
            }
        }
    }
    host->mem_free(host, buf);
    return ran;
}

static int cat_search(const sel_host* host, const char* source_id, const char* query, sel_search_sink* out) {
    sel_sync_ctx* c = ctx_of(host);
    sel_library* lib = c->scfg.lib;
    const sel_source* src;
    sel_lib_job job;
    char text[SEL_QUERY_TEXT_MAX];
    char* keys;
    char* meta;
    const char* k;
    const char* m;
    int delivered = 0;
    uint32_t i;
    size_t idlen;

    if (lib == NULL || source_id == NULL || query == NULL || out == NULL || out->row == NULL) {
        return -1;
    }
    {
        /* I1231: bare words take the grouped FTS query (one source); anything else compiles `source:=id (query)` below */
        int one = 0, ran = cat_search_many(host, &source_id, 1u, query, out, &one);
        if (ran != 0) {
            return ran < 0 ? -1 : one;
        }
    }
    src = sel_source_find(source_id);
    if (src != NULL && (src->flags & SEL_SOURCE_SYNCS) != 0u && sel_library_source_songs(lib, source_id) <= 0) {
        return SEL_CATALOGUE_NOT_SYNCED; /* I1053b: nothing to search until the user syncs */
    }
    if (snprintf(text, sizeof text, "source:=%s (%s)", source_id, query) >= (int)sizeof text) {
        text[sizeof text - 1u] = '\0';
    }
    keys = host->mem_alloc(host, CAT_SEARCH_HITS * CAT_SEARCH_KEY_BYTES, SEL_MEM_FAST);
    meta = host->mem_alloc(host, CAT_SEARCH_HITS * CAT_SEARCH_META_BYTES, SEL_MEM_FAST);
    if (keys == NULL || meta == NULL) {
        if (keys != NULL) host->mem_free(host, keys);
        if (meta != NULL) host->mem_free(host, meta);
        return -1;
    }
    memset(&job, 0, sizeof job);
    job.text = text;
    job.now = (long long)time(NULL);
    job.out = keys;
    job.out_cap = CAT_SEARCH_HITS * CAT_SEARCH_KEY_BYTES;
    job.scan_max = CAT_SEARCH_HITS;
    job.meta = meta;
    job.meta_cap = CAT_SEARCH_HITS * CAT_SEARCH_META_BYTES;
    if (!sel_library_run(lib, SEL_LIB_REQ_SEARCH, &job)) {
        delivered = -1;
    } else if (job.error[0] == '\0') {
        idlen = strlen(source_id);
        for (i = 0, k = keys, m = meta; i < job.count && i < CAT_SEARCH_HITS; i++) {
            const char* title = m;
            const char* artist = title + strlen(title) + 1u;
            const char* format = artist + strlen(artist) + 1u;
            const char* path = strncmp(k, source_id, idlen) == 0 && k[idlen] == ':' ? k + idlen + 1u : k;

            if (!out->row(out->ctx, path, title, artist, format)) {
                break;
            }
            delivered++;
            m = format + strlen(format) + 1u; /* past the duration, album, copies and album id fields */
            m += strlen(m) + 1u;
            m += strlen(m) + 1u;
            m += strlen(m) + 1u;
            m += strlen(m) + 1u;
            k += strlen(k) + 1u;
        }
    }
    host->mem_free(host, keys);
    host->mem_free(host, meta);
    return delivered;
}

static const sel_catalogue g_catalogue = {cat_begin,    cat_song,      cat_remove,   cat_move,  cat_commit,
                                          cat_abort,    cat_cache_dir, cat_list_dir, cat_now, cat_annotate,
                                          cat_state_get, cat_state_set, cat_progress, cat_search, cat_search_many};

static const sel_catalogue* host_catalogue(const sel_host* host) {
    return ctx_of(host)->scfg.lib != NULL ? &g_catalogue : NULL;
}

/* A source's settings (sources.jamendo_client_id) come from the host the sync was bound to, not from the bound copy
 * (whose ctx is the sync context): base->config_get runs with base itself (I729). */
static const char* host_config_get(const sel_host* host, const char* key, const char* def) {
    const sel_host* base = ctx_of(host)->scfg.host;
    return base != NULL && base->config_get != NULL ? base->config_get(base, key, def) : def;
}

void sel_sync_host_bind(sel_host* out, const sel_host* base, sel_sync_ctx* ctx) {
    *out = *base;
    out->ctx = ctx;
    out->config_get = host_config_get;
    out->net = host_net;
    out->catalogue = host_catalogue;
}

void sel_sync_ctx_release(sel_sync_ctx* ctx) {
    if (ctx->batch != NULL) {
        sel_host h;
        const sel_host* base = ctx->scfg.host;

        sel_sync_host_bind(&h, base, ctx);
        cat_end(&h);
    }
}
