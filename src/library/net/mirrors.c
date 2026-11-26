/* Mirrors transport, see mirrors.h. Portable C over the HTTP and FTP clients. */
#include "mirrors.h"

#include "ftp.h"
#include "http.h"
#include "net.h"
#include "../source.h"
#include "../../core/pal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pi_helper.h"
#include "tls.h"

/* https wherever TLS is usable (always on desktop; on the Amiga once AmiSSL opened, I899g); the login sends a password. */
#define DEVILBOX_HTTPS "https://hippoplayer.se"
#define DEVILBOX_HTTP "http://hippoplayer.se"
#define ENV_PREFIX "SELECTA_MIRRORS_"

const char* sel_devilbox_base(void) {
    const char* dev = getenv("SELECTA_DEVILBOX_URL");

    return dev != NULL && dev[0] != '\0' ? dev : sel_tls_available() || sel_pi_tls_usable() ? DEVILBOX_HTTPS : DEVILBOX_HTTP;
}

/* Built-in lists (research 2026-10-25-m3-external-endpoints.md). HTTP mirrors first, FTP last. Each base is the root
 * the source's song paths are relative to: Modland keys are `pub/modules/<format>/...` (sources/modland.c), so its
 * bases are Modland roots, never .../pub/modules/ (I853). */
typedef struct builtin {
    const char* source;
    const char* bases;
} builtin;

static const builtin BUILTIN[] = {
    {"modland", "http://ftp.amigascne.org/mirrors/ftp.modland.com/,ftp://ftp.modland.com/"},
    {"asma", "https://asma.atari.org/asma/"},
    {"sndh", "https://sndh.atari.org/sndh/sndh_lf/"},
    {"keygenmusic", "https://keygenmusic.tk/kgm/"},
    {"modulespl", "https://www.modules.pl/modules/"},
    {"aminet", "https://aminet.net/"},
    {"turran", "https://uhc.megaburken.net/turran/"},
    {"uadedata", "https://hippoplayer.se/uadedata/"}, /* I774o: Selecta's UADE data set, static files + manifest.txt */
};

static int add_base(sel_mirror_set* s, const char* base, size_t n) {
    char* dst;
    if (n == 0 || s->count >= SEL_MIRROR_MAX || n + 2 > SEL_MIRROR_URL_MAX) {
        return 0;
    }
    /* I899g: without a usable TLS library (Amiga without AmiSSL) an https base is skipped, never tried and never
     * downgraded to http. */
    if (n >= 8 && strncmp(base, "https://", 8) == 0 && !sel_tls_available() && !sel_pi_tls_usable()) { /* I1530e: or via the Pi */
        return 0;
    }
    dst = s->base[s->count];
    memcpy(dst, base, n);
    if (dst[n - 1] != '/') {
        dst[n++] = '/';
    }
    dst[n] = '\0';
    s->ttfb_ms[s->count] = 0;
    s->failures[s->count] = 0;
    s->count++;
    return 1;
}

static void add_list(sel_mirror_set* s, const char* list) {
    const char* p = list;
    while (*p != '\0') {
        const char* e = strchr(p, ',');
        size_t n = e != NULL ? (size_t)(e - p) : strlen(p);
        add_base(s, p, n);
        p += n;
        if (*p == ',') {
            p++;
        }
    }
}

int sel_net_amiga_route(void) {
#if defined(__amigaos__) || defined(AMIGA)
    return 1;
#else
    const char* v = getenv("SELECTA_AMIGA_ROUTE");
    return v != NULL && v[0] == '1';
#endif
}

unsigned sel_mirrors_init(sel_mirror_set* s, const char* source, int amiga_route) {
    char envname[48];
    const char* v;
    size_t i, n;
    memset(s, 0, sizeof *s);
    snprintf(s->source, sizeof s->source, "%s", source);
    {
        /* I1218: a hosted source (hvsc, SEL_SRC_HOSTED_BY = modland) has no tree of its own: its files are the host's, so
         * the host's mirrors, env list and DEViLBOX route serve them, under the host path (see sel_mirrors_fetch_opts). */
        const sel_source* own = sel_source_find(source);
        const char* host_id = own != NULL && own->url != NULL ? (const char*)sel_tag_find(own->tags, SEL_SRC_HOSTED_BY, 0) : NULL;
        const sel_source* host = host_id != NULL ? sel_source_find(host_id) : NULL;

        if (host != NULL && host->path_in != NULL) {
            s->via = own;
            s->host = host;
            source = host_id;
        }
    }
    v = getenv("SELECTA_MIRROR");
    if (v != NULL && v[0] != '\0' && add_base(s, v, strlen(v))) {
        s->home = 1;
    }
    if (amiga_route) {
        char base[SEL_MIRROR_URL_MAX];
        if (strcmp(source, "uadedata") == 0) { /* I774o: static files on the server itself (plain http there), not a proxied upstream */
            snprintf(base, sizeof base, "%s/uadedata/", sel_devilbox_base());
        } else {
            snprintf(base, sizeof base, "%s/api/mirror/%s/", sel_devilbox_base(), source);
        }
        add_base(s, base, strlen(base));
        return s->count;
    }
    n = strlen(ENV_PREFIX);
    memcpy(envname, ENV_PREFIX, n);
    for (i = 0; source[i] != '\0' && n + 1 < sizeof envname; i++) {
        char c = source[i];
        envname[n++] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
    }
    envname[n] = '\0';
    v = getenv(envname);
    if (v != NULL && v[0] != '\0') {
        add_list(s, v);
        return s->count;
    }
    for (i = 0; i < sizeof BUILTIN / sizeof BUILTIN[0]; i++) {
        if (strcmp(BUILTIN[i].source, source) == 0) {
            add_list(s, BUILTIN[i].bases);
        }
    }
    if (s->count == 0) {
        /* I1057: a source with no mirror list but a canonical-URL hook (zxart, plugin kind 7) downloads from that URL. */
        const sel_source* src;
        const char* label;

        src = sel_source_find(source);
        label = src != NULL && src->home != NULL && src->home[0] != '\0' ? src->home : source;
        if (src != NULL && src->url != NULL && add_base(s, label, strlen(label))) {
            s->url = src->url; /* the entry's base is only a label: fetch URLs come from the hook */
        }
    }
    return s->count;
}

/* Rank class: home 0; measured 1 (by ttfb); unmeasured 2 (list order); failed 3 (list order). */
static unsigned klass(const sel_mirror_set* s, unsigned i) {
    if (i == 0 && s->home) {
        return 0;
    }
    if (s->failures[i] > 0) {
        return 3;
    }
    return s->ttfb_ms[i] > 0 ? 1u : 2u;
}

static int before(const sel_mirror_set* s, unsigned a, unsigned b) {
    unsigned ka = klass(s, a), kb = klass(s, b);
    if (ka != kb) {
        return ka < kb;
    }
    if (ka == 1 && s->ttfb_ms[a] != s->ttfb_ms[b]) {
        return s->ttfb_ms[a] < s->ttfb_ms[b];
    }
    return a < b;
}

void sel_mirrors_rank(const sel_mirror_set* s, unsigned* order) {
    unsigned i, j;
    for (i = 0; i < s->count; i++) {
        order[i] = i;
    }
    for (i = 1; i < s->count; i++) { /* insertion sort, stable, at most 8 entries */
        unsigned v = order[i];
        for (j = i; j > 0 && before(s, v, order[j - 1]); j--) {
            order[j] = order[j - 1];
        }
        order[j] = v;
    }
}

typedef struct attempt {
    sel_mirror_sink sink;
    void* ctx;
    unsigned long start;
    unsigned ttfb;
    unsigned long bytes;
    unsigned long from;          /* resume offset of this attempt, 0 = whole body */
    sel_mirror_restart restart;
    void* rctx;
    const sel_http_res* hr;      /* final status, readable once the body flows */
    int checked;                 /* the resume answer was looked at */
    int status;                  /* HTTP status of this attempt, 0 when no response came (ftp or a refused connect) */
    volatile long* length;       /* I1415: where the body length goes, or NULL */
} attempt;

static int on_body(void* c, const void* data, size_t len) {
    attempt* a = c;
    if (!a->checked && a->from > 0 && len > 0) {
        a->checked = 1;
        if ((a->hr == NULL || a->hr->status != 206) && a->restart != NULL) {
            a->restart(a->rctx); /* the server (or FTP) sent the whole body: start over */
        }
    }
    if (a->bytes == 0 && len > 0) {
        unsigned long d = sel_net_now_ms() - a->start;
        a->ttfb = d > 0 ? (unsigned)d : 1u;
    }
    if (a->bytes == 0 && len > 0 && a->length != NULL) {
        *a->length = a->hr != NULL ? a->hr->content_length : -1;
    }
    a->bytes += len;
    return a->sink(a->ctx, data, len);
}

static int try_one(const char* url, attempt* a, const sel_mirror_opts* o) {
    if (strncmp(url, "ftp://", 6) == 0) {
        sel_ftp_res fr;
        if (o != NULL && o->resumable != NULL) {
            *o->resumable = 0;
        }
        return sel_ftp_get(url, 0, on_body, a, &fr) == SEL_FTP_OK;
    } else {
        sel_http_req req;
        sel_http_res hr;
        int ok;
        memset(&req, 0, sizeof req);
        memset(&hr, 0, sizeof hr);
        req.url = url;
        if (o != NULL && o->resumable != NULL) {
            *o->resumable = 1;
        }
        if (o != NULL && o->stall_ms > 0) {
            req.connect_ms = o->stall_ms;
            req.first_byte_ms = o->stall_ms;
        }
        if (a->from > 0) {
            req.has_range = 1;
            req.range_from = a->from;
            req.range_to = -1;
        }
        a->hr = &hr;
        ok = sel_http_request(&req, on_body, a, &hr) == SEL_HTTP_OK;
        a->status = hr.status;
        return ok && hr.status >= 200 && hr.status < 300;
    }
}

/* A 503 from one base is retried this many times in all (waits of 1 s, then 2 s). */
#define SEL_MIRROR_503_TRIES 3u

int sel_mirrors_fetch_opts(sel_mirror_set* s, const char* path, const sel_mirror_opts* o, sel_mirror_sink sink,
                           sel_mirror_restart restart, sel_mirror_verify verify, void* ctx, sel_mirror_res* res) {
    char enc[SEL_MIRROR_PATH_MAX];
    char hosted[SEL_MIRROR_PATH_MAX];
    unsigned k;
    memset(res, 0, sizeof *res);
    res->served = -1;
    while (*path == '/') {
        path++;
    }
    if (s->via != NULL) {
        /* I1218: the hosted source's song path becomes the host's root-relative path (hvsc MUSICIANS/H/x.sid ->
         * pub/modules/HVSC/MUSICIANS/H/x.sid) before it is appended to a host mirror base. */
        char hurl[SEL_MIRROR_URL_MAX + SEL_MIRROR_PATH_MAX];

        if (!s->via->url(path, hurl, sizeof hurl) || !s->host->path_in(hurl, hosted, sizeof hosted)) {
            return 0;
        }
        path = hosted;
    }
    if (s->count == 0 || !sel_url_escape(path, enc, sizeof enc, SEL_URL_ESC_NAME)) {
        return 0;
    }
    sel_mirrors_rank(s, res->order);
    for (k = 0; k < s->count && (o == NULL || o->max_tries == 0 || k < o->max_tries); k++) {
        unsigned i = res->order[k];
        attempt a;
        int ok;
        unsigned wait;
        if (k > 0 && restart != NULL) {
            restart(ctx);
        }
        if (s->url != NULL) {
            if (!s->url(path, res->url, sizeof res->url)) {
                return 0;
            }
        } else {
            snprintf(res->url, sizeof res->url, "%s%s", s->base[i], enc);
        }
        a.sink = sink;
        a.ctx = ctx;
        a.start = sel_net_now_ms();
        a.ttfb = 0;
        a.bytes = 0;
        a.from = (k == 0 && o != NULL) ? o->from : 0;
        a.restart = restart;
        a.rctx = ctx;
        a.hr = NULL;
        a.checked = 0;
        a.status = 0;
        a.length = o != NULL ? o->length : NULL;
        res->tries++;
        ok = try_one(res->url, &a, o);
        /* 503 means "fetching from the upstream, try again" (hippoplayer.se mirror fill, row I1059): retry the same
         * base after a short wait; every other error moves on to the next entry. */
        for (wait = 0; !ok && a.status == 503 && wait < SEL_MIRROR_503_TRIES - 1u &&
                       !(o != NULL && o->yielded != NULL && *o->yielded);
             wait++) {
            sel_pal_sleep_ms(1000u << wait);
            if (restart != NULL) {
                restart(ctx);
            }
            a.start = sel_net_now_ms();
            a.ttfb = 0;
            a.bytes = 0;
            a.hr = NULL;
            a.checked = 0;
            a.status = 0;
            res->tries++;
            ok = try_one(res->url, &a, o);
        }
        if (ok && (verify == NULL || verify(ctx) || (res->rejected++, 0))) {
            if (a.ttfb > 0) {
                s->ttfb_ms[i] = a.ttfb;
            }
            s->failures[i] = 0;
            res->served = (int)i;
            res->body_bytes = a.bytes;
            res->retries = res->tries - 1u;
            return 1;
        }
        if (o != NULL && o->yielded != NULL && *o->yielded) {
            break; /* the sink stopped on purpose: not a failure of the mirror */
        }
        res->status = a.status;
        s->failures[i]++;
    }
    res->retries = res->tries > 0 ? res->tries - 1u : 0u;
    return 0;
}

int sel_mirrors_fetch_verified(sel_mirror_set* s, const char* path, sel_mirror_sink sink, sel_mirror_restart restart,
                               sel_mirror_verify verify, void* ctx, sel_mirror_res* res) {
    return sel_mirrors_fetch_opts(s, path, NULL, sink, restart, verify, ctx, res);
}

int sel_mirrors_fetch(sel_mirror_set* s, const char* path, sel_mirror_sink sink, sel_mirror_restart restart,
                      void* ctx, sel_mirror_res* res) {
    return sel_mirrors_fetch_verified(s, path, sink, restart, NULL, ctx, res);
}
