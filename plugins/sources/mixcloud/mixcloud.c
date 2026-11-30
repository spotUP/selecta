/* The `mixcloud` source descriptor (row I285p-P3; design 2026-11-24-i285p-ytdlp-sites sections 2.3, 3.1). Search is one curl GET of the
 * public API (https://api.mixcloud.com/search/?q=<q>&type=cloudcast, JSON, no key); play and playlist import run through the user's
 * yt-dlp (plugins/shared/source/ytdlp.c). A song key is `mixcloud:<user>/<show>`; the path is checked against [A-Za-z0-9_-] and one
 * '/', because it reaches a single-quoted shell string. A playlist is `<user>/playlists/<slug>`; the search returns none (the API has
 * no playlist search), a pasted playlist link in the search box imports it.
 * shortcut: shows whose slug carries percent-encoded (non-Latin) characters are left out of the results; custom domains do not exist on
 * Mixcloud. Desktop only: on the Amiga the source stays out of searches and play answers 0 (no yt-dlp, no curl). */
#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/curlsite.h"
#include "source/descriptor.h"
#include "source/ytdlp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEARCH_ROWS "25"
#define BODY_MAX (2u << 20)

static const sel_tag g_tags[] = {
    {SEL_TAG_END, 0},
};

/* One path segment of [A-Za-z0-9_-], 1 to 80 bytes, at s; returns its length, 0 when none. */
static size_t seg_len(const char* s) {
    size_t i;

    for (i = 0; (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_' || s[i] == '-'; i++) {
    }
    return i <= 80u ? i : 0u;
}

/* "<user>/<show>", the show not a profile page. */
static int mx_path_ok(const char* p) {
    size_t u = seg_len(p), s;

    if (u == 0u || p[u] != '/') {
        return 0;
    }
    s = seg_len(p + u + 1u);
    return s > 0u && p[u + 1u + s] == '\0' && !(s == 9u && strncmp(p + u + 1u, "playlists", 9u) == 0) &&
           !(s == 9u && strncmp(p + u + 1u, "favorites", 9u) == 0) && !(s == 7u && strncmp(p + u + 1u, "listens", 7u) == 0) &&
           !(s == 7u && strncmp(p + u + 1u, "uploads", 7u) == 0) && !(s == 6u && strncmp(p + u + 1u, "stream", 6u) == 0);
}

/* "<user>/playlists/<slug>". */
static int mx_pl_ok(const char* p) {
    size_t u = seg_len(p), s;

    if (u == 0u || strncmp(p + u, "/playlists/", 11u) != 0) {
        return 0;
    }
    s = seg_len(p + u + 11u);
    return s > 0u && p[u + 11u + s] == '\0';
}

static int mx_play_arg(const char* path, char* out, size_t n) {
    return snprintf(out, n, "https://www.mixcloud.com/%s/", path) < (int)n;
}

/* The path of a mixcloud.com link: after the host, `want` segments then end, '/', '?' or '#'. Copies it to path; 0 when not that shape. */
static int link_path(const char* url, int want_playlist, char* path, size_t n) {
    static const char* const host[] = {"://www.mixcloud.com/", "://mixcloud.com/", "://m.mixcloud.com/"};
    size_t i, l;

    for (i = 0; url != NULL && i < sizeof host / sizeof host[0]; i++) {
        const char* p = strstr(url, host[i]);

        if (p == NULL || p - url > 5) {
            continue;
        }
        p += strlen(host[i]);
        l = strcspn(p, "?#");
        if (l > 0u && p[l - 1u] == '/') {
            l--;
        }
        if (l == 0u || l >= n || l > 200u) {
            continue;
        }
        memcpy(path, p, l);
        path[l] = '\0';
        if (want_playlist ? mx_pl_ok(path) : mx_path_ok(path)) {
            return 1;
        }
    }
    return 0;
}

static int mx_path_in(const char* url, char* path, size_t n) {
    return link_path(url, 0, path, n);
}

/* A flat entry of a playlist carries its link; the id is not the path. */
static int mx_from_url(const char* url, char* path, size_t n) {
    return link_path(url, 0, path, n);
}

static const ytdlp_site g_site = {"mixcloud", "Mixcloud", mx_path_ok, mx_play_arg, NULL, NULL, 0, mx_from_url};

#ifndef __amigaos__ /* host only: the Amiga goes through the relay */
/* One API item starts at its `"key":"/<user>/<show>/"`; a user object (one segment) is skipped. Returns the key's path in path and the
 * position of the value, NULL at the end. */
static char* next_item(char* p, char* path, size_t n) {
    static const char tag[] = "\"key\":\"/";

    while ((p = strstr(p, tag)) != NULL) {
        size_t u, s;

        p += sizeof tag - 1u;
        u = seg_len(p);
        if (u == 0u || p[u] != '/') {
            continue;
        }
        if (u == 6u && memcmp(p, "genres", 6) == 0) {
            continue; /* MAC-ONLINE-SEARCH-LIVE: a cloudcast's tags carry `"key":"/genres/<tag>/"`, the show shape; never a row */
        }
        s = seg_len(p + u + 1u);
        if (s > 0u && p[u + 1u + s] == '/' && p[u + 2u + s] == '"' && u + 1u + s < n) {
            memcpy(path, p, u + 1u + s);
            path[u + 1u + s] = '\0';
            return p;
        }
    }
    return NULL;
}

static int mx_rows(char* body, sel_search_sink* out) {
    char path[200], npath[200], title[160], artist[96], art[SEL_EXTRAS_URL_MAX], *next;
    char* item = next_item(body, path, sizeof path);
    int rows = 0;

    /* next_item answers a position past the key tag: the next item is carried forward, never searched for again from there */
    for (; item != NULL; item = next, memcpy(path, npath, sizeof path)) {
        char* nm = strstr(item, "\"name\":\"");
        char* user = strstr(item, "\"user\":{");
        char* un = user != NULL ? strstr(user, "\"name\":\"") : NULL;
        char* al = strstr(item, "\"audio_length\":");
        char* pics = strstr(item, "\"pictures\":{"); /* the cloudcast's own pictures come before the user's */
        char* pic = pics != NULL ? strstr(pics, "\"large\":\"") : NULL;
        uint32_t secs;

        next = next_item(item, npath, sizeof npath);
        secs = al != NULL && (next == NULL || al < next) ? (uint32_t)strtoul(al + 15, NULL, 10) : 0u;
        title[0] = artist[0] = '\0';
        if (nm != NULL && (next == NULL || nm < next)) {
            curlsite_json_text(nm + 8, title, sizeof title);
        }
        if (un != NULL && (next == NULL || un < next)) {
            curlsite_json_text(un + 8, artist, sizeof artist);
        }
        ytdlp_clean(title);
        ytdlp_clean(artist);
        if (title[0] != '\0' && mx_path_ok(path)) {
            rows++;
            if (!(out->row_ext != NULL ? out->row_ext(out->ctx, path, title, artist, "Mixcloud", "", secs)
                                       : out->row(out->ctx, path, title, artist, "Mixcloud"))) {
                break;
            }
            art[0] = '\0';
            if (out->row_art != NULL && pic != NULL && (next == NULL || pic < next)) {
                curlsite_json_text(pic + 9, art, sizeof art);
                if (art[0] != '\0') {
                    out->row_art(out->ctx, path, art);
                }
            }
        }
        if (next == NULL) {
            break;
        }
    }
    return rows;
}
#endif

static int mx_search_ready(const sel_host* host) {
#ifdef __amigaos__
    return ytdlp_relay_url(host) != NULL; /* I285p-P8: the Amiga searches and plays through the host relay; hidden without one */
#else
    (void)host;
    return 1;
#endif
}

/* Search: curl GET of the API. Rows delivered, -1 when curl or the answer fails. A pasted playlist link imports that playlist. */
static int mx_search(const sel_host* host, const char* query, sel_search_sink* out) {
    char url[700], q[400], pl[200], *body;
    int rows;

    if (query == NULL || out == NULL) {
        return -1;
    }
#ifdef __amigaos__
    (void)url, (void)q, (void)pl, (void)rows, (void)body;
    return ytdlp_relay_search(host, "mixcloud", query, out);
#else
    if (link_path(query, 1, pl, sizeof pl) && mx_play_arg(pl, url, sizeof url)) {
        return ytdlp_expand(host, &g_site, url, out);
    }
    if (!curlsite_pct(query, q, sizeof q) ||
        snprintf(url, sizeof url, "https://api.mixcloud.com/search/?q=%s&type=cloudcast&limit=" SEARCH_ROWS, q) >= (int)sizeof url ||
        (body = curlsite_get(url, BODY_MAX)) == NULL) {
        return -1;
    }
    curlsite_json_compact(body); /* 2026-11-30: the API answers pretty-printed JSON (`"key": "`) */
    rows = mx_rows(body, out);
    free(body);
    return rows;
#endif
}

static int mx_url(const char* path, char* out, size_t n) {
    return path != NULL && mx_path_ok(path) && mx_play_arg(path, out, n);
}

static int mx_parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    static const char fmt[] = "Mixcloud";

    if (path == NULL || !(mx_path_ok(path) || mx_pl_ok(path)) || n < sizeof fmt) {
        return 0;
    }
    memcpy(scratch, fmt, sizeof fmt);
    out[0].tag = SEL_SRC_FORMAT;
    out[0].value = (uintptr_t)scratch;
    out[1].tag = SEL_TAG_END;
    out[1].value = 0;
    return 1;
}

static int mx_play_url(const sel_host* host, const char* path, char* out, size_t n) {
#ifdef __amigaos__
    const char* relay = ytdlp_relay_url(host);

    return relay != NULL && ytdlp_relay_play_url(host, relay, "mixcloud", path, out, n); /* the Amiga has no yt-dlp: the host relay runs it */
#else
    return ytdlp_play_url(host, &g_site, path, out, n);
#endif
}

static int mx_expand(const sel_host* host, const char* path, sel_search_sink* out) {
    char url[260];

    return path != NULL && mx_pl_ok(path) && mx_play_arg(path, url, sizeof url) ? ytdlp_expand(host, &g_site, url, out) : -1;
}

static const sel_source g_mixcloud = {
    "mixcloud", "Mixcloud", "https://www.mixcloud.com/",
    "Search and play Mixcloud shows through your own yt-dlp (not bundled; install it first).",
    g_tags, mx_parse, NULL, mx_url, mx_path_in, NULL, NULL, NULL, SEL_SOURCE_REMOTE | SEL_SOURCE_STREAMS | SEL_SOURCE_SLOW_SEARCH | SEL_SOURCE_PIPE_SEEK,
    NULL, mx_play_url,
    mx_search, mx_search_ready, mx_expand, NULL, NULL,
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor_stats("mixcloud", &g_mixcloud, (const void*)(uintptr_t)ytdlp_stats);
}
