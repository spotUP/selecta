/* Jam party guest server; see jam_http.h. */
#include "jam/jam_http.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net/http_token.h"
#include "net/net.h"

#define REQ_MAX 2048
#define TARGET_MAX 1024
#define BODY_MAX 16384
#define ARG_MAX 256
#define QUEUE_ROWS_MAX 100 /* rows the guest list shows; the page has no paging */

/* ---- small JSON writer ------------------------------------------------ */

typedef struct jbuf {
    char* p;
    size_t cap, n;
} jbuf;

static void jb_raw(jbuf* b, const char* s) {
    size_t k = strlen(s);

    if (b->n + k + 1 > b->cap) {
        b->n = b->cap; /* overflow: the caller checks jb_ok */
        return;
    }
    memcpy(b->p + b->n, s, k + 1);
    b->n += k;
}

static int jb_ok(const jbuf* b) {
    return b->n < b->cap;
}

static void jb_str(jbuf* b, const char* s) {
    char e[8];

    jb_raw(b, "\"");
    for (; *s != '\0' && jb_ok(b); s++) {
        unsigned char c = (unsigned char)*s;

        if (c == '"' || c == '\\') {
            e[0] = '\\';
            e[1] = (char)c;
            e[2] = '\0';
        } else if (c < 0x20) {
            sprintf(e, "\\u%04x", (unsigned)c);
        } else {
            e[0] = (char)c;
            e[1] = '\0';
        }
        jb_raw(b, e);
    }
    jb_raw(b, "\"");
}

static void error_body(char* body, size_t cap, const char* code) {
    snprintf(body, cap, "{\"error\":\"%s\"}", code);
}

/* ---- request parsing -------------------------------------------------- */

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Percent-decodes s[0..len) into out (plus = '+' means space, query strings only). 0, or -1 when it does not fit or
 * decodes to a control byte (never valid in a name, query or song key). */
static int url_decode(const char* s, size_t len, char* out, size_t cap, int plus) {
    size_t i, n = 0;

    for (i = 0; i < len; i++) {
        int c = (unsigned char)s[i];

        if (c == '%' && i + 2 < len && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            c = hexval(s[i + 1]) * 16 + hexval(s[i + 2]);
            i += 2;
        } else if (c == '+' && plus) {
            c = ' ';
        }
        if (c < 0x20 || n + 1 >= cap) {
            return -1;
        }
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return 0;
}

/* Value of `name` in a query string ("a=1&b=2"). 1 found, 0 absent, -1 malformed or too long. */
static int query_arg(const char* query, const char* name, char* out, size_t cap) {
    size_t k = strlen(name);
    const char* p = query;

    while (p != NULL && *p != '\0') {
        const char* end = strchr(p, '&');
        size_t len = end != NULL ? (size_t)(end - p) : strlen(p);

        if (len > k && strncmp(p, name, k) == 0 && p[k] == '=') {
            return url_decode(p + k + 1, len - k - 1, out, cap, 1) == 0 ? 1 : -1;
        }
        p = end != NULL ? end + 1 : NULL;
    }
    return 0;
}

/* Raw value of cookie `name` in a Cookie header value. 1 found, 0 absent or too long. */
static int cookie_raw(const char* cookie, const char* name, char* out, size_t cap) {
    size_t k = strlen(name);
    const char* p = cookie;

    while (p != NULL && *p != '\0') {
        const char* end;
        size_t len;

        while (*p == ' ' || *p == ';') p++;
        end = strchr(p, ';');
        len = end != NULL ? (size_t)(end - p) : strlen(p);
        if (len > k && strncmp(p, name, k) == 0 && p[k] == '=') {
            len -= k + 1;
            if (len >= cap) return 0;
            memcpy(out, p + k + 1, len);
            out[len] = '\0';
            return 1;
        }
        p = end;
    }
    return 0;
}

/* ---- guests ----------------------------------------------------------- */

static sel_jam_http_guest* guest_slot(sel_jam_http* s, uint32_t id) {
    int i;

    for (i = 0; i < SEL_JAM_GUESTS_MAX; i++) {
        if (s->guests[i].id == id && id != 0) return &s->guests[i];
    }
    return NULL;
}

/* The guest behind the jam_gid cookie "<id>.<secret>", NULL when absent, forged or gone (kicked). */
static sel_jam_http_guest* guest_of(sel_jam_http* s, const char* cookie) {
    char raw[16 + SEL_HTTP_TOKEN_LEN];
    char* dot;
    sel_jam_http_guest* g;
    unsigned long id;

    if (cookie == NULL || !cookie_raw(cookie, "jam_gid", raw, sizeof raw)) return NULL;
    dot = strchr(raw, '.');
    if (dot == NULL || strlen(dot + 1) != SEL_HTTP_TOKEN_LEN) return NULL;
    *dot = '\0';
    id = strtoul(raw, NULL, 10);
    g = guest_slot(s, (uint32_t)id);
    if (g == NULL || !sel_http_token_equal(dot + 1, g->secret) || sel_jam_guest_find(s->jam, g->id) == NULL) return NULL;
    return g;
}

/* First API call with a jam_name cookie and no valid jam_gid: joins the session. NULL when unnamed or full. */
static sel_jam_http_guest* guest_join(sel_jam_http* s, const char* cookie, char* set_cookie, size_t set_cap, int* full) {
    char raw[3 * SEL_JAM_NAME_MAX], name[3 * SEL_JAM_NAME_MAX];
    sel_jam_http_guest* g = NULL;
    uint32_t id;
    int i;

    /* a free slot, or one whose guest was kicked (that browser then rejoins like a new one) */
    for (i = 0; i < SEL_JAM_GUESTS_MAX && g == NULL; i++) {
        if (s->guests[i].id == 0 || sel_jam_guest_find(s->jam, s->guests[i].id) == NULL) g = &s->guests[i];
    }
    if (cookie == NULL || !cookie_raw(cookie, "jam_name", raw, sizeof raw) ||
        url_decode(raw, strlen(raw), name, sizeof name, 0) != 0 || name[0] == '\0') {
        return NULL;
    }
    name[SEL_JAM_NAME_MAX - 1] = '\0'; /* sel_jam_join cuts too; a cut UTF-8 sequence only costs one glyph */
    if (g == NULL || sel_http_token_make(g->secret) != 0 || (id = sel_jam_join(s->jam, name)) == 0) {
        *full = 1;
        return NULL;
    }
    g->id = id;
    memset(g->adds, 0, sizeof g->adds);
    snprintf(set_cookie, set_cap, "jam_gid=%lu.%s; Path=/; SameSite=Strict; HttpOnly", (unsigned long)id, g->secret);
    return g;
}

/* ---- verbs ------------------------------------------------------------ */

static time_t now_s(sel_jam_http* s) {
    return s->ops->now != NULL ? s->ops->now(s->ctx) : time(NULL);
}

static void default_name(const char* path, char* title, size_t cap) {
    const char* a = strrchr(path, '/');
    const char* b = strrchr(path, ':');

    if (b != NULL && (a == NULL || b > a)) a = b;
    snprintf(title, cap, "%s", a != NULL ? a + 1 : path);
}

static void verb_queue(sel_jam_http* s, const char* query, char* body, size_t cap) {
    char arg[ARG_MAX], title[SEL_JAM_NAME_MAX * 4], artist[SEL_JAM_NAME_MAX * 4], num[32];
    jbuf b;
    uint32_t from = 0, i, rows = 0;
    sel_queue* q = s->ops->queue != NULL ? s->ops->queue(s->ctx, &from) : NULL;

    if (q == NULL) {
        error_body(body, cap, "unavailable");
        return;
    }
    if (query_arg(query, "since", arg, sizeof arg) == 1 && arg[0] != '\0' && strtoul(arg, NULL, 10) == q->version) {
        snprintf(body, cap, "{\"changed\":false}");
        return;
    }
    b.p = body;
    b.cap = cap;
    b.n = 0;
    body[0] = '\0';
    sprintf(num, "%lu", (unsigned long)q->version);
    jb_raw(&b, "{\"version\":");
    jb_raw(&b, num);
    jb_raw(&b, ",\"items\":[");
    for (i = from; i < q->count && rows < QUEUE_ROWS_MAX && b.n + 512 < cap; i++, rows++) {
        const char* path = sel_queue_path(q, i);
        const sel_jam_guest* g = sel_jam_guest_find(s->jam, sel_jam_added_by(s->jam, q->entries[i].id));

        title[0] = artist[0] = '\0';
        if (s->ops->name == NULL || s->ops->name(s->ctx, path, title, sizeof title, artist, sizeof artist) != 0) {
            default_name(path, title, sizeof title);
        }
        jb_raw(&b, rows > 0 ? ",{\"title\":" : "{\"title\":");
        jb_str(&b, title);
        jb_raw(&b, ",\"artist\":");
        jb_str(&b, artist);
        jb_raw(&b, ",\"by\":");
        jb_str(&b, g != NULL ? g->name : "");
        jb_raw(&b, "}");
    }
    jb_raw(&b, "]}");
    if (!jb_ok(&b)) error_body(body, cap, "full");
}

/* A guest key is a song key "<source id>:<path>" from an allowed source: never a bare path, never "..". */
static int key_ok(sel_jam_http* s, const char* key) {
    char src[64];
    const char* colon = strchr(key, ':');
    size_t n = colon != NULL ? (size_t)(colon - key) : 0;
    size_t i;

    if (n == 0 || n >= sizeof src || colon[1] == '\0' || strstr(key, "..") != NULL) return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)key[i];

        if (!isalnum(c) && c != '_' && c != '-' && c != '.') return 0;
        src[i] = (char)c;
    }
    src[n] = '\0';
    return s->ops->allowed != NULL && s->ops->allowed(s->ctx, src);
}

static void verb_add(sel_jam_http* s, sel_jam_http_guest* g, const char* query, char* body, size_t cap) {
    char key[ARG_MAX];
    uint32_t from = 0, id = 0;
    sel_queue* q;
    time_t now;
    int rc;

    if (g == NULL) {
        error_body(body, cap, "name");
        return;
    }
    if (query_arg(query, "key", key, sizeof key) != 1 || !key_ok(s, key)) {
        error_body(body, cap, "key");
        return;
    }
    now = now_s(s);
    if (g->adds[0] != 0 && now - g->adds[0] < SEL_JAM_HTTP_RATE_SECS) { /* adds[0] is the oldest of the last two */
        error_body(body, cap, "limit");
        return;
    }
    q = s->ops->queue != NULL ? s->ops->queue(s->ctx, &from) : NULL;
    if (q == NULL) {
        error_body(body, cap, "unavailable");
        return;
    }
    rc = sel_jam_add(s->jam, q, from, g->id, key, &id);
    if (rc == SEL_JAM_E_CAP) {
        error_body(body, cap, "limit");
    } else if (rc == SEL_JAM_E_QUEUED) {
        error_body(body, cap, "queued");
    } else if (rc != 0) {
        error_body(body, cap, rc == SEL_JAM_E_FULL ? "full" : "unavailable");
    } else {
        memmove(&g->adds[0], &g->adds[1], sizeof g->adds - sizeof g->adds[0]);
        g->adds[SEL_JAM_HTTP_RATE_ADDS - 1] = now;
        if (s->ops->changed != NULL) s->ops->changed(s->ctx);
        snprintf(body, cap, "{}");
    }
}

static void verb_search(sel_jam_http* s, const char* query, char* body, size_t cap) {
    char src[64], q[ARG_MAX];

    if (query_arg(query, "src", src, sizeof src) != 1 || query_arg(query, "q", q, sizeof q) != 1 || q[0] == '\0' ||
        s->ops->allowed == NULL || !s->ops->allowed(s->ctx, src)) {
        error_body(body, cap, "source");
        return;
    }
    if (s->ops->search == NULL || s->ops->search(s->ctx, src, q, body, cap) != 0) error_body(body, cap, "unavailable");
}

int sel_jam_http_answer(sel_jam_http* s, const char* target, const char* cookie, char* body, size_t cap,
                        char* set_cookie, size_t set_cap, int* page) {
    char tok[SEL_HTTP_TOKEN_LEN + 1], verb[16];
    const char *rest, *query;
    sel_jam_http_guest* g;
    size_t n;
    int full = 0;

    *page = 0;
    body[0] = '\0';
    set_cookie[0] = '\0';
    if (!s->jam->active || strncmp(target, "/j/", 3) != 0 || strlen(target + 3) < SEL_HTTP_TOKEN_LEN) {
        s->refused++;
        return 404;
    }
    memcpy(tok, target + 3, SEL_HTTP_TOKEN_LEN);
    tok[SEL_HTTP_TOKEN_LEN] = '\0';
    rest = target + 3 + SEL_HTTP_TOKEN_LEN;
    if (!sel_http_token_equal(tok, s->jam->token) || (*rest != '\0' && *rest != '/' && *rest != '?')) {
        s->refused++;
        return 404; /* wrong token: 404, never 401 (design section 8) */
    }
    if (*rest == '\0' || *rest == '?' || strcmp(rest, "/") == 0 || strncmp(rest, "/?", 2) == 0) {
        *page = 1;
        return 200;
    }
    if (strncmp(rest, "/api/", 5) != 0) {
        s->refused++;
        return 404;
    }
    rest += 5;
    query = strchr(rest, '?');
    n = query != NULL ? (size_t)(query - rest) : strlen(rest);
    query = query != NULL ? query + 1 : "";
    if (n >= sizeof verb) n = sizeof verb - 1; /* a longer verb is not on the list anyway */
    memcpy(verb, rest, n);
    verb[n] = '\0';

    g = guest_of(s, cookie);
    if (g == NULL && cookie != NULL) {
        char raw[16 + SEL_HTTP_TOKEN_LEN];

        if (cookie_raw(cookie, "jam_gid", raw, sizeof raw) && strchr(raw, '.') != NULL) {
            uint32_t id = (uint32_t)strtoul(raw, NULL, 10);
            sel_jam_http_guest* k = guest_slot(s, id);

            if (k != NULL && k->id != 0 && sel_jam_guest_find(s->jam, id) == NULL &&
                sel_http_token_equal(strchr(raw, '.') + 1, k->secret)) {
                error_body(body, cap, "kicked"); /* kicked cookie: no silent rejoin under the same browser */
                return 200;
            }
        }
        g = guest_join(s, cookie, set_cookie, set_cap, &full);
    }

    if (strcmp(verb, "status") == 0) {
        if (s->ops->status == NULL || s->ops->status(s->ctx, body, cap) != 0) error_body(body, cap, "unavailable");
    } else if (strcmp(verb, "queue") == 0) {
        verb_queue(s, query, body, cap);
    } else if (strcmp(verb, "sources") == 0) {
        if (s->ops->sources == NULL || s->ops->sources(s->ctx, body, cap) != 0) error_body(body, cap, "unavailable");
    } else if (strcmp(verb, "search") == 0) {
        verb_search(s, query, body, cap);
    } else if (strcmp(verb, "add") == 0) {
        if (g == NULL && full) {
            error_body(body, cap, "limit"); /* 32 guests */
        } else {
            verb_add(s, g, query, body, cap);
        }
    } else {
        s->refused++;
        error_body(body, cap, "verb"); /* off the whitelist: nothing is forwarded */
        return 404;
    }
    return 200;
}

/* ---- server ----------------------------------------------------------- */

int sel_jam_http_open(sel_jam_http* s, sel_jam* jam, const sel_jam_http_ops* ops, void* ctx) {
    unsigned port = 0;

    memset(s, 0, sizeof *s);
    s->lh = -1;
    s->jam = jam;
    s->ops = ops;
    s->ctx = ctx;
    if (!jam->active) return SEL_JAM_HTTP_E_SESSION;
    s->lh = sel_net_listen(&port);
    if (s->lh < 0) {
        int rc = s->lh;

        s->lh = -1;
        return rc;
    }
    s->port = port;
    return 0;
}

int sel_jam_http_url(const sel_jam_http* s, const char* ip, char* out, size_t cap) {
    int n = snprintf(out, cap, "http://%s:%u/j/%s", ip, s->port, s->jam->token);

    return n > 0 && (size_t)n < cap ? 0 : -1;
}

/* Value of header `name` (lower case, with the colon) in a header block, case-insensitive; NULL when absent. */
static const char* header_find(char* req, const char* name) {
    char* p = strstr(req, "\r\n");
    size_t k = strlen(name);

    while (p != NULL && p[2] != '\0') {
        size_t i;
        char* line = p + 2;
        char* eol = strstr(line, "\r\n");

        for (i = 0; i < k && line[i] != '\0' && tolower((unsigned char)line[i]) == name[i]; i++) {
        }
        if (i == k) {
            if (eol != NULL) *eol = '\0';
            line += k;
            while (*line == ' ') line++;
            return line;
        }
        p = eol;
    }
    return NULL;
}

static void send_str(int h, const char* text) {
    (void)sel_net_send(h, text, strlen(text), 5000u);
}

int sel_jam_http_poll(sel_jam_http* s, unsigned timeout_ms) {
    char req[REQ_MAX], method[8], target[TARGET_MAX], hdr[512], set_cookie[128];
    const char* cookie;
    char* body;
    char* end = NULL;
    size_t used = 0;
    int h, code, page = 0, head;

    if (s->lh < 0) return SEL_NET_E_IO;
    h = sel_net_accept(s->lh, timeout_ms);
    if (h == SEL_NET_E_TIMEOUT) return 0;
    if (h < 0) return h;
    while (end == NULL) {
        int n;

        if (used + 1 >= sizeof req) {
            send_str(h, "HTTP/1.1 431 Request Header Fields Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            sel_net_close(h);
            return 1;
        }
        n = sel_net_recv(h, req + used, sizeof req - 1 - used, 5000u);
        if (n <= 0) {
            sel_net_close(h);
            return 0;
        }
        used += (size_t)n;
        req[used] = '\0';
        end = strstr(req, "\r\n\r\n");
    }
    end[2] = '\0';
    s->requests++;
    body = (char*)malloc(BODY_MAX); /* 16 KB off the stack: the Amiga task stack is small */
    if (body == NULL || sscanf(req, "%7s %1023s", method, target) != 2) {
        send_str(h, "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        free(body);
        sel_net_close(h);
        return 1;
    }
    head = strcmp(method, "HEAD") == 0;
    if (!head && strcmp(method, "GET") != 0) {
        send_str(h, "HTTP/1.1 405 Method Not Allowed\r\nAllow: GET, HEAD\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        free(body);
        sel_net_close(h);
        return 1;
    }
    cookie = header_find(req, "cookie:");
    code = sel_jam_http_answer(s, target, cookie, body, BODY_MAX, set_cookie, sizeof set_cookie, &page);
    if (code != 200 && body[0] == '\0') {
        send_str(h, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    } else {
        const unsigned char* data = page ? sel_jam_guest_page : (const unsigned char*)body;
        unsigned long len = page ? sel_jam_guest_page_len : (unsigned long)strlen(body);

        snprintf(hdr, sizeof hdr,
                 "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\nCache-Control: no-store\r\n"
                 "%s%s%sConnection: close\r\n\r\n",
                 code == 200 ? "200 OK" : "404 Not Found", page ? "text/html; charset=utf-8" : "application/json", len,
                 set_cookie[0] != '\0' ? "Set-Cookie: " : "", set_cookie, set_cookie[0] != '\0' ? "\r\n" : "");
        send_str(h, hdr);
        if (!head && len > 0) (void)sel_net_send(h, data, (size_t)len, 10000u);
    }
    free(body);
    sel_net_close(h);
    return 1;
}

int sel_jam_http_kick(sel_jam_http* s, uint32_t guest_id) {
    uint32_t from = 0;
    sel_queue* q = s->ops->queue != NULL ? s->ops->queue(s->ctx, &from) : NULL;
    int rc;

    if (q == NULL) return SEL_JAM_E_FULL;
    rc = sel_jam_kick(s->jam, q, from, guest_id); /* the slot keeps id + secret so the cookie answers "kicked" */
    if (rc > 0 && s->ops->changed != NULL) s->ops->changed(s->ctx);
    return rc;
}

void sel_jam_http_close(sel_jam_http* s) {
    if (s->lh >= 0) {
        sel_net_close(s->lh);
        s->lh = -1;
    }
}
