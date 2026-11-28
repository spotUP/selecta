/* See sync_net.h. */
#include "sync_net.h"

#include "../net/backoff.h"
#include "../net/http.h"

#include <selecta/net.h>

#include <stdio.h>
#if defined(__unix__) || defined(__APPLE__)
#include <time.h>
#endif
#include <string.h>

typedef struct net_ctx {
    FILE* f;
    unsigned long bytes;
    const sel_http_res* res; /* the response being filled, for `only` */
    int only;                /* nonzero: refuse body bytes unless the status is this (a resume must answer 206) */
} net_ctx;

/* SYNC-AGAIN-D4F7: retries of a 429/503 answer (Retry-After, else SEL_BACKOFF_DEFAULT_S). */
#define BUSY_RETRIES 3u

/* I1413: resumes of a whole-file GET cut mid-body. Each resume gets a fresh total deadline, so a big listing
 * (aminet.net INDEX, 7.3 MB) passes on a slow link too; the loop stops as soon as a resume brings no bytes. */
#define RESUME_MAX 20

/* I1547: total deadline of one whole-file GET. The client default (30 s) cut uhc.megaburken.net/turran/filelist.zip
 * (22.8 MB at ~125 KB/s, ~3 min) and that server answers every Range with 503 (Accept-Ranges: none), so the I1413
 * resume cannot finish it. 20 min holds 22.8 MB down to ~20 KB/s.
 * shortcut: a socket that stalls silently holds the sync up to this long; add an idle cap in http.c if that bites. */
#define WHOLE_FILE_TOTAL_MS (20u * 60u * 1000u)

static int file_sink(void* ctx, const void* data, size_t len) {
    net_ctx* c = ctx;

    if (c->only != 0 && c->res->status != c->only) {
        return 0;
    }
    if (sel_http_busy(c->res)) {
        return 1; /* a refused try's body is not the file; the retry starts it */
    }
    c->bytes += (unsigned long)len;
    return fwrite(data, 1, len, c->f) == len;
}

/* GETs `url` into `path`, optionally one Range. `want` is the status that counts as success (200 for a whole file,
 * 206 for a range: a server that answers a range with 200 would send the whole file, which is refused). */
static int get_file(const char* url, const char* path, int has_range, unsigned long from, long to, int want,
                    unsigned first_byte_ms, uint32_t* requests, unsigned long* bytes) {
    sel_http_req req;
    sel_http_res res;
    net_ctx c;
    sel_http_err err;
    int resumes = 0;

    memset(&req, 0, sizeof req);
    memset(&res, 0, sizeof res);
    c.bytes = 0;
    c.res = &res;
    c.only = 0;
    c.f = fopen(path, "wb");
    if (c.f == NULL) {
        return 0;
    }
    req.url = url;
    req.has_range = has_range;
    req.range_from = from;
    req.range_to = to;
    req.first_byte_ms = first_byte_ms; /* 0: the client default */
    req.total_ms = has_range ? 0u : WHOLE_FILE_TOTAL_MS;
    /* shortcut: res.requests counts the last try only; the Amiga build makes no retry (backoff.c has no sleep there). */
    err = sel_http_request_retry(&req, file_sink, &c, &res, BUSY_RETRIES, NULL, NULL);
    *requests += res.requests;
    /* A 200 body cut by the server or the total deadline: ask for the rest with a Range from the bytes kept. */
    while (!has_range && want == 200 && (err == SEL_HTTP_E_IO || err == SEL_HTTP_E_TOTAL_TIMEOUT) &&
           (res.status == 200 || res.status == 206) && c.bytes > 0 && resumes < RESUME_MAX) {
        unsigned long before = c.bytes;

        resumes++;
        req.has_range = 1;
        req.range_from = c.bytes;
        req.range_to = -1;
        c.only = 206;
        err = sel_http_request(&req, file_sink, &c, &res);
        *requests += res.requests;
        if (err == SEL_HTTP_OK && res.status == 206) {
            res.status = 200; /* the whole file is now on disk */
        }
        if (c.bytes == before) {
            break;
        }
    }
    fclose(c.f);
    *bytes = c.bytes;
    if (err != SEL_HTTP_OK || res.status != want) {
        remove(path);
    }
    return err == SEL_HTTP_OK ? res.status : 0;
}

/* GETs `url` into `path` with a first-byte limit (0: the client default). Returns the HTTP status (0 on a transport
 * failure). Any result but 200 removes the file. */
int sel_sync_net_get_file_wait(const char* url, const char* path, unsigned first_byte_ms, uint32_t* requests,
                               unsigned long* bytes) {
    return get_file(url, path, 0, 0, -1, 200, first_byte_ms, requests, bytes);
}

int sel_sync_net_get_file(const char* url, const char* path, uint32_t* requests, unsigned long* bytes) {
    return sel_sync_net_get_file_wait(url, path, 0, requests, bytes);
}

int sel_sync_net_get_file_checked(const char* url, const char* path, int (*check)(const char* path),
                                  uint32_t* requests, unsigned long* bytes) {
    int status = get_file(url, path, 0, 0, -1, 200, 0, requests, bytes);

    if (status == 200 && check != NULL && !check(path)) {
        remove(path);
        return SEL_NET_CONTENT_REJECTED;
    }
    return status;
}

int sel_sync_net_get_range(const char* url, const char* path, unsigned long from, unsigned long to,
                           uint32_t* requests, unsigned long* bytes) {
    return get_file(url, path, 1, from, (long)to, 206, 0, requests, bytes);
}

static int null_sink(void* ctx, const void* data, size_t len) {
    (void)ctx;
    (void)data;
    (void)len;
    return 1;
}

int sel_sync_net_head_length(const char* url, uint32_t* requests, unsigned long* length) {
    sel_http_req req;
    sel_http_res res;
    sel_http_err err;

    memset(&req, 0, sizeof req);
    memset(&res, 0, sizeof res);
    req.method = "HEAD";
    req.url = url;
    err = sel_http_request(&req, null_sink, NULL, &res);
    *requests += res.requests;
    if (err != SEL_HTTP_OK || res.status != 200 || res.content_length < 0) {
        return 0;
    }
    *length = (unsigned long)res.content_length;
    return 1;
}

void sel_sync_net_pause(const sel_host* host, uint32_t ms) {
#if defined(__unix__) || defined(__APPLE__)
    struct timespec ts;

    (void)host;
    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
#else
    uint32_t start = host->clock_ms(host);

    while (host->clock_ms(host) - start < ms) {
    }
#endif
}
