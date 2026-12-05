/* Jam party host glue (I1544d). See jam_host.h. */
#include "jam_host.h"

#include <selecta/engine.h>
#include <selecta/source.h>
#include <selecta/tags.h>

#include <stdio.h>
#include <string.h>

#include "net/net.h"
#include "source.h" /* src/library registry: sel_source_count, sel_source_get */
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

/* --- session follow --- */
void sel_jam_host_init(sel_jam_host* h, sel_engine* e) {
    memset(h, 0, sizeof *h);
    h->http.lh = -1;
    h->engine = e;
}

void sel_jam_host_close(sel_jam_host* h) {
    if (h->open) {
        sel_jam_http_close(&h->http);
        h->open = 0;
    }
    h->token[0] = '\0';
}

void sel_jam_host_turn(sel_jam_host* h) {
    sel_jam* jam;
    char ip[64], url[128];

    if (h->engine == NULL) {
        return;
    }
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
