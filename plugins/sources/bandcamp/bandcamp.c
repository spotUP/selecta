/* The `bandcamp` source descriptor (row I285p-P3; design 2026-11-24-i285p-ytdlp-sites sections 2.3, 3.1). Search is one curl GET of
 * https://bandcamp.com/search?q=<q> and a scan of the result list HTML; play and album import run through the user's yt-dlp
 * (plugins/shared/source/ytdlp.c). A song key is `bandcamp:<label>.bandcamp.com/track/<slug>`; the path is checked against
 * [a-z0-9-] and [a-z0-9_-] because it reaches a single-quoted shell string. An album is a playlist hit (format "Bandcamp playlist")
 * imported through expand; a pasted album link in the search box imports it too.
 * shortcut: artists on a custom domain (not *.bandcamp.com) are left out of the results; the page scan follows the markup of 2026-11
 * and finds no rows (search_failed is not raised, the list is empty) when Bandcamp changes it. Desktop only: on the Amiga search_ready
 * is 0 and play answers 0 (no yt-dlp, no curl). */
#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/curlsite.h"
#include "source/descriptor.h"
#include "source/ytdlp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BODY_MAX (2u << 20)
#define ROWS_MAX 40

static const sel_tag g_tags[] = {
    {SEL_TAG_END, 0},
};

/* Length of the run of chars from set at s (1 to 80), 0 when empty or longer. */
static size_t run_len(const char* s, int slug) {
    size_t i;

    for (i = 0; (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-' || (slug && s[i] == '_'); i++) {
    }
    return i <= 80u ? i : 0u;
}

/* "<label>.bandcamp.com/<kind>/<slug>" with kind "track" (want 't') or "album" (want 'a'). */
static int shape_ok(const char* p, char want) {
    static const char dom[] = ".bandcamp.com/";
    size_t l = run_len(p, 0), s;
    const char* kind = want == 't' ? "track/" : "album/";

    if (l == 0u || strncmp(p + l, dom, sizeof dom - 1u) != 0) {
        return 0;
    }
    p += l + sizeof dom - 1u;
    if (strncmp(p, kind, strlen(kind)) != 0) {
        return 0;
    }
    p += strlen(kind);
    s = run_len(p, 1);
    return s > 0u && p[s] == '\0';
}

static int bc_path_ok(const char* p) {
    return shape_ok(p, 't');
}

static int bc_album_ok(const char* p) {
    return shape_ok(p, 'a');
}

static int bc_play_arg(const char* path, char* out, size_t n) {
    return snprintf(out, n, "https://%s", path) < (int)n;
}

/* A bandcamp link: scheme, then the path up to '?' or '#'; copies the path when it has the wanted shape. */
static int link_path(const char* url, char want, char* path, size_t n) {
    const char* p = url != NULL ? strstr(url, "://") : NULL;
    size_t l;

    if (p == NULL || p - url > 5) {
        return 0;
    }
    p += 3;
    l = strcspn(p, "?#");
    if (l > 0u && p[l - 1u] == '/') {
        l--;
    }
    if (l == 0u || l >= n || l > 200u) {
        return 0;
    }
    memcpy(path, p, l);
    path[l] = '\0';
    return shape_ok(path, want);
}

static int bc_path_in(const char* url, char* path, size_t n) {
    return link_path(url, 't', path, n);
}

/* A flat entry of an album carries its track link; the id is not the path. */
static int bc_from_url(const char* url, char* path, size_t n) {
    return link_path(url, 't', path, n);
}

static const ytdlp_site g_site = {"bandcamp", "Bandcamp", bc_path_ok, bc_play_arg, NULL, NULL, 0, bc_from_url};

#ifndef __amigaos__ /* host only: the Amiga goes through the relay */
/* Reads the text between `open` (found after from) and the next '<' into dst; returns the position after it, NULL when absent. */
static char* text_after(char* from, const char* open, char* dst, size_t n) {
    char* p = strstr(from, open);
    size_t l;

    if (p == NULL) {
        return NULL;
    }
    p += strlen(open);
    l = strcspn(p, "<");
    if (l >= n) {
        l = n - 1u;
    }
    memcpy(dst, p, l);
    dst[l] = '\0';
    curlsite_html_text(dst);
    return p + strcspn(p, "<");
}

/* Splits the subhead text "by X", "from Album by X" or "Album by X" into album and artist. */
static void split_sub(char* sub, char* album, size_t an, char* artist, size_t rn) {
    char* by = strstr(sub, " by ");
    char* from = strncmp(sub, "from ", 5) == 0 ? sub + 5 : sub;

    album[0] = '\0';
    if (strncmp(sub, "by ", 3) == 0) {
        snprintf(artist, rn, "%s", sub + 3);
    } else if (by != NULL) {
        snprintf(artist, rn, "%s", by + 4);
        *by = '\0';
        snprintf(album, an, "%s", from);
    } else {
        snprintf(artist, rn, "%s", sub);
    }
}

/* I285p-P4 (design 4): the block's `<img src="https://...">` is the row's cover (album art). bc_rows bounds the block with a NUL. */
static void img_art(const char* blk, const char* path, sel_search_sink* out) {
    const char* s = strstr(blk, "<img src=\"");
    char art[SEL_EXTRAS_URL_MAX];
    size_t l;

    if (out->row_art == NULL || s == NULL) {
        return;
    }
    s += 10;
    l = strcspn(s, "\"");
    if (s[l] == '"' && l < sizeof art && strncmp(s, "https://", 8) == 0) {
        memcpy(art, s, l);
        art[l] = '\0';
        out->row_art(out->ctx, path, art);
    }
}

/* One result block: heading link, title, subhead. A track is a song row, an album a playlist row. */
static int bc_rows(char* body, sel_search_sink* out) {
    static const char blk[] = "class=\"searchresult";
    char *p = body, *next;
    int rows = 0;

    while (rows < ROWS_MAX && (p = strstr(p, blk)) != NULL) {
        char path[200], title[160], sub[200], album[120], artist[96], *href, *end;
        size_t l;
        int is_album;

        p += sizeof blk - 1u;
        next = strstr(p, blk);
        if (next != NULL) {
            *next = '\0'; /* bound the block; the body is ours */
        }
        href = strstr(p, "href=\"");
        sub[0] = title[0] = '\0';
        if (href != NULL) {
            href += 6;
            end = strchr(href, '"');
            l = end != NULL ? strcspn(href, "\"?") : 0u;
            if (end != NULL && l > 8u && l < sizeof path && strncmp(href, "https://", 8u) == 0) {
                char* nm;

                memcpy(path, href + 8, l - 8u);
                path[l - 8u] = '\0';
                if (l > 9u && path[l - 9u] == '/') {
                    path[l - 9u] = '\0';
                }
                is_album = bc_album_ok(path);
                nm = strchr(end, '>');
                if ((is_album || bc_path_ok(path)) && nm != NULL) {
                    char* after = text_after(nm - 1, ">", title, sizeof title);
                    char* sp = strstr(after != NULL ? after : nm, "class=\"subhead\"");

                    if (sp != NULL) {
                        text_after(sp, ">", sub, sizeof sub);
                    }
                    split_sub(sub, album, sizeof album, artist, sizeof artist);
                    ytdlp_clean(title);
                    ytdlp_clean(artist);
                    ytdlp_clean(album);
                    if (title[0] != '\0') {
                        int more;

                        rows++;
                        more = out->row_ext != NULL
                                   ? out->row_ext(out->ctx, path, title, artist, is_album ? "Bandcamp playlist" : "Bandcamp", is_album ? "" : album, 0u)
                                   : out->row(out->ctx, path, title, artist, is_album ? "Bandcamp playlist" : "Bandcamp");
                        if (!more) {
                            return rows;
                        }
                        img_art(p, path, out);
                    }
                }
            }
        }
        if (next == NULL) {
            break;
        }
        *next = 'c'; /* restore the 'c' of the next block marker */
        p = next;
    }
    return rows;
}
#endif

static int bc_search_ready(const sel_host* host) {
#ifdef __amigaos__
    return ytdlp_relay_url(host) != NULL; /* I285p-P8: the Amiga searches and plays through the host relay; hidden without one */
#else
    (void)host;
    return 1;
#endif
}

/* Search: curl GET of the search page. Rows delivered, -1 when curl fails. A pasted album link imports that album. */
static int bc_search(const sel_host* host, const char* query, sel_search_sink* out) {
    char url[700], q[400], al[200], *body;
    int rows;

    if (query == NULL || out == NULL) {
        return -1;
    }
#ifdef __amigaos__
    (void)url, (void)q, (void)al, (void)rows, (void)body;
    return ytdlp_relay_search(host, "bandcamp", query, out);
#else
    if (link_path(query, 'a', al, sizeof al) && bc_play_arg(al, url, sizeof url)) {
        return ytdlp_expand(host, &g_site, url, out);
    }
    if (!curlsite_pct(query, q, sizeof q) || snprintf(url, sizeof url, "https://bandcamp.com/search?q=%s", q) >= (int)sizeof url ||
        (body = curlsite_get(url, BODY_MAX)) == NULL) {
        return -1;
    }
    rows = bc_rows(body, out);
    free(body);
    return rows;
#endif
}

static int bc_url(const char* path, char* out, size_t n) {
    return path != NULL && bc_path_ok(path) && bc_play_arg(path, out, n);
}

static int bc_parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    static const char fmt[] = "Bandcamp";

    if (path == NULL || !(bc_path_ok(path) || bc_album_ok(path)) || n < sizeof fmt) {
        return 0;
    }
    memcpy(scratch, fmt, sizeof fmt);
    out[0].tag = SEL_SRC_FORMAT;
    out[0].value = (uintptr_t)scratch;
    out[1].tag = SEL_TAG_END;
    out[1].value = 0;
    return 1;
}

static int bc_play_url(const sel_host* host, const char* path, char* out, size_t n) {
#ifdef __amigaos__
    const char* relay = ytdlp_relay_url(host);

    return relay != NULL && ytdlp_relay_play_url(host, relay, "bandcamp", path, out, n); /* the Amiga has no yt-dlp: the host relay runs it */
#else
    return ytdlp_play_url(host, &g_site, path, out, n);
#endif
}

static int bc_expand(const sel_host* host, const char* path, sel_search_sink* out) {
    char url[260];

    return path != NULL && bc_album_ok(path) && bc_play_arg(path, url, sizeof url) ? ytdlp_expand(host, &g_site, url, out) : -1;
}

static const sel_source g_bandcamp = {
    "bandcamp", "Bandcamp", "https://bandcamp.com/",
    "Search and play Bandcamp tracks and albums through your own yt-dlp (not bundled; install it first).",
    g_tags, bc_parse, NULL, bc_url, bc_path_in, NULL, NULL, NULL, SEL_SOURCE_REMOTE | SEL_SOURCE_STREAMS | SEL_SOURCE_SLOW_SEARCH | SEL_SOURCE_PIPE_SEEK,
    NULL, bc_play_url,
    bc_search, bc_search_ready, bc_expand, NULL, NULL,
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor_stats("bandcamp", &g_bandcamp, (const void*)(uintptr_t)ytdlp_stats);
}
