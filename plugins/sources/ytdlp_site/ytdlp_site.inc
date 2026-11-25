/* Template of one yt-dlp site source (row I285p-P2, design 2026-11-24-i285p-ytdlp-sites sections 2.3, 3.1, 4). A wrapper defines
 * SITE_ID, SITE_NAME, SITE_HOST, SITE_HOME, SITE_ABOUT, SITE_SEARCH (a yt-dlp search prefix or NULL) and site_is_collection(), then
 * includes this file. The song path is "<host>/<segment>[/<segment>[/<segment>]]" (no scheme); the page URL is "https://" + path.
 * Trust boundary: path_ok admits only [A-Za-z0-9._~-] segments, so the path may sit in single quotes in a shell string.
 * shortcut: a pasted single link becomes a row titled by its last segment (no yt-dlp call to learn the real title); the Amiga relay
 * serves YouTube only, so these sources hide there (search_ready 0). */
#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/descriptor.h"
#include "source/ytdlp.h"

#include <stdio.h>
#include <string.h>

#define SITE_MAX_PATH 200u

static const sel_tag g_tags[] = {
    {SEL_TAG_END, 0},
};

static int seg_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '~' || c == '-';
}

/* SITE_HOST "/" then 1 to 3 non-empty segments, none of them "." or "..". */
static int path_ok(const char* p) {
    size_t hl = strlen(SITE_HOST), segs = 0, seglen = 0, i;

    if (p == NULL || strncmp(p, SITE_HOST "/", hl + 1u) != 0 || strlen(p) >= SITE_MAX_PATH) {
        return 0;
    }
    p += hl + 1u;
    for (i = 0;; i++) {
        if (p[i] == '/' || p[i] == '\0') {
            if (seglen == 0u || strspn(p + i - seglen, ".") == seglen) {
                return 0;
            }
            segs++;
            seglen = 0;
            if (p[i] == '\0') {
                return segs <= 3u;
            }
        } else if (seg_char(p[i])) {
            seglen++;
        } else {
            return 0;
        }
    }
}

static int play_arg(const char* path, char* out, size_t n) {
    return snprintf(out, n, "https://%s", path) < (int)n;
}

/* A page URL (scheme optional, "www." or "m." optional, query and fragment dropped, trailing '/' dropped) to a valid path. */
static int url_to_path(const char* url, char* path, size_t n) {
    const char* p = url;
    size_t len, hl = strlen(SITE_HOST);

    if (url == NULL) {
        return 0;
    }
    if (strncmp(p, "https://", 8) == 0) {
        p += 8;
    } else if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    }
    if (strncmp(p, "www.", 4) == 0) {
        p += 4;
    } else if (strncmp(p, "m.", 2) == 0) {
        p += 2;
    }
    if (strncmp(p, SITE_HOST "/", hl + 1u) != 0) {
        return 0;
    }
    len = strcspn(p, "?#");
    while (len > hl + 1u && p[len - 1u] == '/') {
        len--;
    }
    if (len >= n || len >= SITE_MAX_PATH) {
        return 0;
    }
    memcpy(path, p, len);
    path[len] = '\0';
    return path_ok(path);
}

static const ytdlp_site g_site = {SITE_ID, SITE_NAME, path_ok, play_arg, NULL, url_to_path, 1, NULL};

static int site_search(const sel_host* host, const char* query, sel_search_sink* out) {
#ifdef __amigaos__
    return ytdlp_relay_search(host, SITE_ID, query, out); /* I285p-P8: the Amiga has no yt-dlp; the host relay runs this search */
#else
    char path[SITE_MAX_PATH + 1u], url[SITE_MAX_PATH + 16u], arg[400];
    const char* prefix = SITE_SEARCH;
    FILE* f;
    int rows;

    if (query == NULL || out == NULL) {
        return -1;
    }
    ytdlp_warm_once();
    if (url_to_path(query, path, sizeof path)) { /* a pasted link: a list is imported, one item becomes a row */
        if (site_is_collection(path)) {
            return snprintf(url, sizeof url, "https://%s", path) < (int)sizeof url ? ytdlp_expand(host, &g_site, url, out) : -1;
        }
        (void)out->row(out->ctx, path, strrchr(path, '/') + 1, "", SITE_NAME);
        return 1;
    }
    if (prefix == NULL) {
        return 0; /* no search on this site: only pasted links */
    }
    if (snprintf(arg, sizeof arg, "%s%s", prefix, query) >= (int)sizeof arg ||
        (f = ytdlp_open(host, "--dump-single-json --flat-playlist", arg)) == NULL) {
        return -1;
    }
    rows = ytdlp_read_entries(f, out, &g_site);
    return ytdlp_close(f, "search", SITE_ID) ? rows : -1;
#endif
}

/* Hidden where yt-dlp cannot run (the Amiga without a host relay set, I285p-P8). */
static int site_ready(const sel_host* host) {
#ifdef __amigaos__
    return ytdlp_relay_url(host) != NULL;
#else
    (void)host;
    return 1;
#endif
}

static int site_play_url(const sel_host* host, const char* path, char* out, size_t n) {
#ifdef __amigaos__
    const char* relay = ytdlp_relay_url(host);

    return relay != NULL && ytdlp_relay_play_url(host, relay, SITE_ID, path, out, n); /* the Amiga has no yt-dlp: the host relay runs it */
#else
    return ytdlp_play_url(host, &g_site, path, out, n);
#endif
}

static int site_url(const char* path, char* out, size_t n) {
    return path != NULL && path_ok(path) && play_arg(path, out, n);
}

static int site_parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    if (path == NULL || !path_ok(path) || n < sizeof SITE_NAME) {
        return 0;
    }
    memcpy(scratch, SITE_NAME, sizeof SITE_NAME);
    out[0].tag = SEL_SRC_FORMAT;
    out[0].value = (uintptr_t)scratch;
    out[1].tag = SEL_TAG_END;
    out[1].value = 0;
    return 1;
}

/* A pasted list: the rows of the page; the path is checked before it reaches the shell. */
static int site_expand(const sel_host* host, const char* path, sel_search_sink* out) {
#ifdef __amigaos__
    (void)host, (void)path, (void)out;
    return -1;
#else
    char url[SITE_MAX_PATH + 16u];

    return path != NULL && path_ok(path) && snprintf(url, sizeof url, "https://%s", path) < (int)sizeof url ? ytdlp_expand(host, &g_site, url, out)
                                                                                                               : -1;
#endif
}

static const sel_source g_source = {
    SITE_ID, SITE_NAME, SITE_HOME, SITE_ABOUT,
    g_tags, NULL, site_parse, NULL, site_url, url_to_path, NULL, NULL, NULL, SEL_SOURCE_REMOTE | SEL_SOURCE_STREAMS | SEL_SOURCE_PIPE_SEEK | SEL_SOURCE_SLOW_SEARCH,
    NULL, site_play_url,
    site_search, site_ready, site_expand, NULL, NULL,
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor_stats(SITE_ID, &g_source, (const void*)(uintptr_t)ytdlp_stats);
}
