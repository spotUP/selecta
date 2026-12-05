/* Jam party host glue (I1544d). See jam_host.h. */
#include "jam_host.h"

#include <selecta/engine.h>
#include <selecta/source.h>
#include <selecta/tags.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net/net.h"
#include "queue.h"
#include "source.h"
#include "song_key.h"
#include "qrcodegen.h"

#define JAM_SEARCH_HITS 30u

/* --- small JSON writer: an overflow marks the buffer so the hook answers unavailable, never a cut value --- */
typedef struct jam_json {
    char* p;
    size_t cap, n;
    int over;
} jam_json;

static void jj_raw(jam_json* b, const char* s) {
    size_t l = strlen(s);
    if (b->over || b->n + l + 1u > b->cap) {
        b->over = 1;
        return;
    }
    memcpy(b->p + b->n, s, l + 1u);
    b->n += l;
}

static void jj_str(jam_json* b, const char* s) {
    char one[8];
    jj_raw(b, "\"");
    for (; s != NULL && *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            one[0] = '\\';
            one[1] = (char)c;
            one[2] = '\0';
        } else if (c < 0x20u) {
            sprintf(one, "\\u%04x", (unsigned)c);
        } else {
            one[0] = (char)c;
            one[1] = '\0';
        }
        jj_raw(b, one);
    }
    jj_raw(b, "\"");
}

static void jj_uint(jam_json* b, unsigned long v) {
    char t[24];
    sprintf(t, "%lu", v);
    jj_raw(b, t);
}

static int jj_done(jam_json* b) {
    return b->over ? -1 : 0;
}

/* --- hooks (ctx = sel_engine) --- */
static sel_queue* h_queue(void* ctx, uint32_t* from) {
    return sel_engine_jam_queue((sel_engine*)ctx, from);
}

static void h_changed(void* ctx) {
    sel_engine_jam_changed((sel_engine*)ctx);
}

static int h_allowed(void* ctx, const char* source_id) {
    return sel_engine_jam_allowed((sel_engine*)ctx, source_id);
}

/* Title and artist of a song path: the read title (the file name until it lands), the first metadata name as artist. */
static int h_name(void* ctx, const char* path, char* title, size_t title_cap, char* artist, size_t artist_cap) {
    sel_engine* e = ctx;
    char meta[256];

    (void)sel_engine_queue_name(e, path, title, title_cap);
    if (artist_cap > 0u) {
        artist[0] = '\0';
        if (sel_engine_song_text(e, SEL_SONG_TEXT_META, path, meta, sizeof meta) == 1) {
            meta[sizeof meta - 1u] = '\0';
            strncpy(artist, meta, artist_cap - 1u);
            artist[artist_cap - 1u] = '\0';
        }
    }
    return 0;
}

static int h_status(void* ctx, char* out, size_t cap) {
    sel_engine* e = ctx;
    const sel_song_state* song = &sel_engine_state(e)->song;
    const char* t = NULL;
    const char* a = NULL;
    char title[128], artist[128];
    jam_json b;

    b.p = out;
    b.cap = cap;
    b.n = 0u;
    b.over = 0;
    title[0] = artist[0] = '\0';
    if (song->path != NULL) {
        if (song->meta != NULL) {
            t = (const char*)sel_tag_find(song->meta, SEL_META_TITLE, 0);
            a = (const char*)sel_tag_find(song->meta, SEL_META_AUTHOR, 0);
        }
        if (t == NULL || *t == '\0' || a == NULL || *a == '\0') {
            (void)h_name(ctx, song->path, title, sizeof title, artist, sizeof artist);
            if (t == NULL || *t == '\0') {
                t = title;
            }
            if (a == NULL || *a == '\0') {
                a = artist;
            }
        }
    }
    jj_raw(&b, "{\"title\":");
    jj_str(&b, t != NULL ? t : "");
    jj_raw(&b, ",\"artist\":");
    jj_str(&b, a != NULL ? a : "");
    jj_raw(&b, ",\"position\":");
    jj_uint(&b, song->path != NULL ? song->position_ms / 1000u : 0u);
    jj_raw(&b, ",\"duration\":");
    jj_uint(&b, song->path != NULL ? song->duration_ms / 1000u : 0u);
    jj_raw(&b, "}");
    return jj_done(&b);
}

static int h_sources(void* ctx, char* out, size_t cap) {
    uint32_t i, n = sel_source_count();
    int first = 1;
    jam_json b;

    b.p = out;
    b.cap = cap;
    b.n = 0u;
    b.over = 0;
    jj_raw(&b, "[");
    for (i = 0u; i < n; i++) {
        const sel_source* src = sel_source_get(i);
        if (src == NULL || !h_allowed(ctx, src->id)) {
            continue;
        }
        jj_raw(&b, first ? "{\"id\":" : ",{\"id\":");
        jj_str(&b, src->id);
        jj_raw(&b, ",\"name\":");
        jj_str(&b, src->name != NULL ? src->name : src->id);
        jj_raw(&b, "}");
        first = 0;
    }
    jj_raw(&b, "]");
    return jj_done(&b);
}

typedef struct jam_hits {
    jam_json b;
    const char* source;
    unsigned count;
} jam_hits;

static int hit_row(void* ctx, const char* path, const char* title, const char* artist, const char* format) {
    jam_hits* h = ctx;
    size_t keep = h->b.n;
    char key[1024];

    (void)format;
    if (path == NULL || strlen(h->source) + strlen(path) + 2u > sizeof key) {
        return 1; /* a key too long to add back: skip the hit */
    }
    sprintf(key, "%s:%s", h->source, path); /* song key "<source id>:<path>" */
    jj_raw(&h->b, h->count ? ",{\"key\":" : "{\"key\":");
    jj_str(&h->b, key);
    jj_raw(&h->b, ",\"title\":");
    jj_str(&h->b, title != NULL ? title : "");
    jj_raw(&h->b, ",\"artist\":");
    jj_str(&h->b, artist != NULL ? artist : "");
    jj_raw(&h->b, "}");
    if (h->b.over) { /* no room for this hit: keep the ones before it and stop */
        h->b.over = 0;
        h->b.n = keep;
        h->b.p[keep] = '\0';
        return 0;
    }
    h->count++;
    return h->count < JAM_SEARCH_HITS;
}

static int h_search(void* ctx, const char* source_id, const char* query, char* out, size_t cap) {
    sel_search_sink sink;
    jam_hits h;

    if (cap < 16u) {
        return -1;
    }
    h.b.p = out;
    h.b.cap = cap - 2u; /* room for the closing "]}" */
    h.b.n = 0u;
    h.b.over = 0;
    h.source = source_id;
    h.count = 0u;
    jj_raw(&h.b, "{\"hits\":[");
    sink.ctx = &h;
    sink.row = hit_row;
    sink.row_ext = NULL;
    sink.row_art = NULL;
    if (sel_engine_jam_search((sel_engine*)ctx, source_id, query, &sink) < 0) {
        return -1;
    }
    h.b.cap = cap;
    jj_raw(&h.b, "]}");
    return jj_done(&h.b);
}

static const sel_jam_http_ops k_ops = {h_queue, h_changed, h_allowed, h_status, h_sources, h_search, h_name, NULL};

const sel_jam_http_ops* sel_jam_host_ops(void) {
    return &k_ops;
}

/* --- I1543b Synced Jam: the sync rule bound to the engine (ctx = sel_engine) --- */
/* The playing song's key: the slot holds what OPEN got (a queue path or a key), so it goes through the canonical key. */
static int f_now(void* ctx, char* key, size_t cap, uint32_t* sub, uint32_t* pos_ms) {
    const sel_state* st = sel_engine_state((sel_engine*)ctx);
    const sel_song_state* song = &st->song;
    if (song->path == NULL || !sel_song_key_of(song->path, key, cap)) {
        return 0;
    }
    *sub = song->subsong;
    *pos_ms = song->position_ms;
    return st->play == SEL_PAUSED ? 2 : 1;
}

/* Followers play only what they can reach themselves: a key of a remote source. local: files and unknown sources are
 * "Not available here". shortcut: a remote key whose format has no player here still opens and fails in the engine (the
 * UI shows the open error); report UNAVAILABLE from the engine's open result when the engine exposes it. */
static int f_open(void* ctx, const char* key, uint32_t sub) {
    char source[64], path[SEL_JAM_KEY_MAX];
    sel_engine* e = ctx;
    if (!sel_song_key_split(key, source, sizeof source, path, sizeof path) || !sel_source_is_remote(source)) {
        return -1;
    }
    sel_engine_jam_follow_open(e, key);
    if (sub != 0u) {
        sel_engine_jam_follow_subsong(e, sub);
    }
    return 0;
}

static void f_seek(void* ctx, uint32_t pos_ms) {
    sel_engine_jam_follow_seek((sel_engine*)ctx, pos_ms);
}

static void f_stop(void* ctx) {
    sel_engine_jam_follow_stop((sel_engine*)ctx);
}

static void f_mirror(void* ctx, const char* paths, uint32_t n) {
    (void)sel_engine_jam_queue_replace((sel_engine*)ctx, paths, n);
}

static void f_pause(void* ctx, int on) {
    sel_engine_jam_follow_pause((sel_engine*)ctx, on);
}

static const sel_jam_ops k_follow_ops = {f_now, f_open, f_seek, f_stop, f_mirror, f_pause};

const sel_jam_ops* sel_jam_host_follow_ops(void) {
    return &k_follow_ops;
}

/* Saves the own queue on join ("p\0p\0..."); NULL when it does not fit in memory (then leave clears the mirror only). */
static void own_queue_save(sel_jam_host* h) {
    uint32_t from = 0, i;
    sel_queue* q = sel_engine_jam_queue(h->engine, &from);
    size_t len = 0, n;

    h->own_n = 0;
    for (i = 0; q != NULL && i < q->count; i++) {
        len += strlen(sel_queue_path(q, i)) + 1u;
    }
    h->own_queue = (char*)malloc(len + 1u);
    if (h->own_queue == NULL) {
        return;
    }
    for (i = 0, len = 0; q != NULL && i < q->count; i++) {
        n = strlen(sel_queue_path(q, i)) + 1u;
        memcpy(h->own_queue + len, sel_queue_path(q, i), n);
        len += n;
    }
    h->own_n = q != NULL ? q->count : 0u;
}

static void own_queue_restore(sel_jam_host* h) {
    (void)sel_engine_jam_queue_replace(h->engine, h->own_queue != NULL ? h->own_queue : "", h->own_n);
    free(h->own_queue);
    h->own_queue = NULL;
    h->own_n = 0;
}

static void follow_end(sel_jam_host* h, int state) {
    if (!h->following) {
        return;
    }
    sel_jam_follow_leave(&h->follower);
    own_queue_restore(h);
    h->following = 0;
    sel_engine_jam_follow_set_state(h->engine, state, "");
}

/* Join/leave requests from the UIs, then one follower turn. */
static void follow_turn(sel_jam_host* h) {
    char link[192];

    if (sel_engine_jam_follow_take(h->engine, link, sizeof link)) {
        follow_end(h, SEL_JAM_FOLLOW_OFF);
        if (link[0] != '\0') {
            own_queue_save(h);
            /* starts the connect only; the join steps run in the turns below, so the engine never waits on the host */
            if (sel_jam_follow_join(&h->follower, link, &k_follow_ops, h->engine) != 0) {
                own_queue_restore(h);
                sel_engine_jam_follow_set_state(h->engine, SEL_JAM_FOLLOW_FAILED, "");
            } else {
                h->following = 1;
            }
        }
    }
    if (!h->following) {
        return;
    }
    if (sel_jam_follow_turn(&h->follower) != 0) {
        follow_end(h, SEL_JAM_FOLLOW_FAILED); /* the join failed or the host went away: own queue back */
        return;
    }
    if (h->follower.step != SEL_JAM_STEP_FOLLOW) {
        return; /* still joining: the state stays as it was until the host answers */
    }
    sel_engine_jam_follow_set_state(h->engine, h->follower.unavailable ? SEL_JAM_FOLLOW_UNAVAILABLE : SEL_JAM_FOLLOW_ON,
                                    h->follower.host);
}

static void remote_close(sel_jam_host* h) {
    if (h->remote_open == 1) {
        sel_remote_close(&h->remote);
        sel_engine_jam_set_link(h->engine, "");
    }
    h->remote_open = 0;
}

/* Host side while the jam is open: the follower link, queue wakes for parked followers, `jam now` pushes. */
static void remote_turn(sel_jam_host* h, const char* token) {
    uint32_t from = 0;
    sel_queue* q;
    unsigned port = 0;
    char ip[64], link[192];

    if (h->remote_open == 0) {
        if (h->exec == NULL || sel_remote_open(&h->remote, &port, token, h->exec, h->exec_ctx) != 0) {
            h->remote_open = -1; /* no retry every turn; the next session tries again (sel_jam_host_close resets it) */
            return;
        }
        h->remote_open = 1;
        memset(&h->pusher, 0, sizeof h->pusher);
        if (sel_net_lan_ip(ip, sizeof ip) == 0) {
            sprintf(link, "selecta://jam/%.60s:%u/%s", ip, port, token);
            sel_engine_jam_set_link(h->engine, link);
        }
        sel_engine_jam_changed(h->engine);
    }
    if (h->remote_open != 1) {
        return;
    }
    q = sel_engine_jam_queue(h->engine, &from);
    if (q != NULL && q->version != h->qversion) { /* every shell turn passes here, so every UI's edit wakes followers */
        h->qversion = q->version;
        sel_remote_notify(&h->remote, SEL_EVT_QUEUE_CHANGED);
    }
    (void)sel_remote_poll(&h->remote, 0u);
    sel_jam_pusher_tick(&h->pusher, &h->remote, &k_follow_ops, h->engine);
}

/* --- session follow --- */
void sel_jam_host_init(sel_jam_host* h, sel_engine* e) {
    memset(h, 0, sizeof *h);
    h->http.lh = -1;
    h->remote.lh = -1;
    h->follower.h = -1;
    h->engine = e;
}

void sel_jam_host_set_exec(sel_jam_host* h, sel_remote_exec exec, void* ctx) {
    h->exec = exec;
    h->exec_ctx = ctx;
}

void sel_jam_host_close(sel_jam_host* h) {
    if (h->open) {
        sel_jam_http_close(&h->http);
        h->open = 0;
    }
    remote_close(h);
    h->token[0] = '\0';
}

void sel_jam_host_turn(sel_jam_host* h) {
    sel_jam* jam;
    char ip[64], url[128];

    if (h->engine == NULL) {
        return;
    }
    follow_turn(h);
    jam = sel_engine_jam(h->engine);
    if (!jam->active) {
        sel_jam_host_close(h);
        h->failed = 0;
        return;
    }
    if (strcmp(h->token, jam->token) != 0) { /* a new session: fresh server, so no old guest cookie maps to a new id */
        sel_jam_host_close(h);
        h->failed = 0;
        strcpy(h->token, jam->token);
        if (sel_jam_http_open(&h->http, jam, &k_ops, h->engine) != 0) {
            h->failed = 1;
            sel_engine_jam_set_url(h->engine, "");
        } else {
            h->open = 1;
            if (sel_net_lan_ip(ip, sizeof ip) != 0 || sel_jam_http_url(&h->http, ip, url, sizeof url) != 0) {
                url[0] = '\0'; /* the UI shows "No network address" */
            }
            sel_engine_jam_set_url(h->engine, url);
        }
        sel_engine_jam_changed(h->engine); /* the UIs re-read the jam panel */
    }
    if (h->open) {
        (void)sel_jam_http_poll(&h->http, 0u);
    }
    remote_turn(h, jam->token);
}

/* --- QR --- */
int sel_jam_qr(const char* text, unsigned char* qr) {
    unsigned char tmp[SEL_JAM_QR_BUFFER];
    if (text == NULL || *text == '\0' ||
        !qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                              qrcodegen_Mask_AUTO, true)) {
        return 0;
    }
    return qrcodegen_getSize(qr);
}

int sel_jam_qr_dark(const unsigned char* qr, int x, int y) {
    return qrcodegen_getModule(qr, x, y) ? 1 : 0;
}
