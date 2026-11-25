/* The `youtube` source descriptor (row I285a; plan 2026-10-26-youtube-source sections 2, 3). Selecta never talks to YouTube
 * itself: it runs the user's `yt-dlp` (not bundled, desktop only) for the search list and for the stream URL, and plays that
 * URL through the one stream path (SEL_SOURCE_STREAMS, sel_live). A song key is `youtube:<11 character video id>`.
 * Defaults taken for the plan's open questions: Q-YT-1 Opus/WebM first (the resolve asks bestaudio[ext=webm]), Q-YT-2 songs
 * only per search hit (flat entries); I285k: a pasted playlist URL is imported as rows (step 1); playlist hits of a search carry the format "YouTube playlist" and expand through yt_expand (step 2), Q-YT-3 pinned rows are normal songs.
 * Missing yt-dlp: a search answers -1 with the line "youtube: yt-dlp not found" on stderr.
 * I285b: every helper spawn is counted and the last outcome kept (stats hook: helper_runs, state ok|missing|failed|idle); the helper
 * runs under a 60 s wall-clock alarm (perl, when installed) on top of yt-dlp's --socket-timeout.
 * shortcut: no YouTube Music chip yet; without perl the wall-clock alarm is skipped; plan rows I285c..f. */
#include <selecta/catalogue.h>
#include <selecta/host.h>
#include <selecta/net.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/descriptor.h"
#include "source/ytdlp.h"

#include <ctype.h>
#ifndef __amigaos__
#include <pthread.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define ID_LEN 11u
#define SEARCH_ROWS "25"
#define VIDEO_URL_MAX 2048u /* the engine's SEL_STREAM_URL_MAX (I285e): a longer line is truncated */

static const sel_tag g_tags[] = {
    {SEL_TAG_END, 0},
};

static int id_ok(const char* s) {
    size_t i;

    for (i = 0; i < ID_LEN; i++) {
        char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return 0;
        }
    }
    return s[ID_LEN] == '\0';
}

/* Removes the first "(...)" or "[...]" group whose text names video-site noise ("Official Video", "HD", "Lyrics"); 1 when one went. */
static int strip_noise_group(char* s) {
    static const char* const noise[] = {"official", "video", "audio", "lyric", "hd", "hq", "4k", "visualizer", "remaster"};
    char* o;

    for (o = s; *o != '\0'; o++) {
        char close = *o == '(' ? ')' : *o == '[' ? ']' : '\0';
        char* e = close != '\0' ? strchr(o + 1, close) : NULL;
        size_t i;

        for (i = 0; e != NULL && i < sizeof noise / sizeof noise[0]; i++) {
            size_t k, nl = strlen(noise[i]);

            for (k = 1; o + k + nl <= e; k++) {
                if (strncasecmp(o + k, noise[i], nl) == 0) {
                    while (e[1] == ' ') {
                        e++;
                    }
                    memmove(o, e + 1, strlen(e + 1) + 1u);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void trim_ends(char* s) {
    size_t n = strlen(s), a = 0;

    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '-')) {
        s[--n] = '\0';
    }
    while (s[a] == ' ') {
        a++;
    }
    memmove(s, s + a, n - a + 1u);
}

/* Fallback (ytsearch) cleanup: noise groups out of the title, "Artist - Title" split when the uploader is only a channel,
 * " - Topic" dropped from auto-generated channels. shortcut: only the first " - " splits, no "feat." handling. */
static void tidy_entry(char* title, char* artist) {
    char* sep;
    size_t n = strlen(artist);

    while (strip_noise_group(title)) {
    }
    trim_ends(title);
    if (n > 8u && strcmp(artist + n - 8u, " - Topic") == 0) {
        artist[n - 8u] = '\0';
    } else if ((sep = strstr(title, " - ")) != NULL && sep != title && sep[3] != '\0') {
        size_t l = (size_t)(sep - title);

        if (l < 96u) {
            memcpy(artist, title, l);
            artist[l] = '\0';
            memmove(title, sep + 3, strlen(sep + 3) + 1u);
        }
    }
}

/* yt-dlp is handed the bare 11 character id, as before the I285p-P1 extraction. */
static int id_arg(const char* path, char* out, size_t n) {
    return snprintf(out, n, "%s", path) < (int)n;
}

static const ytdlp_site g_site = {"youtube", "YouTube", id_ok, id_arg, tidy_entry};

/* JSON string at s (after the opening quote) into dst; decodes \\uXXXX (BMP) to UTF-8. Returns the pointer past the closing quote. */
static const char* json_text(const char* s, char* dst, size_t n) {
    size_t o = 0;

    for (; *s != '\0' && *s != '"'; s++) {
        unsigned cp = (unsigned char)*s;

        if (*s == '\\' && s[1] != '\0') {
            s++;
            cp = (unsigned char)*s;
            if (*s == 'n' || *s == 't') {
                cp = ' ';
            } else if (*s == 'u' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2]) && isxdigit((unsigned char)s[3]) &&
                       isxdigit((unsigned char)s[4])) {
                char h[5] = {s[1], s[2], s[3], s[4], '\0'};

                cp = (unsigned)strtoul(h, NULL, 16);
                s += 4;
            }
        }
        if (cp < 0x80u ? o + 1u >= n : cp < 0x800u ? o + 2u >= n : o + 3u >= n) {
            continue;
        }
        if (cp < 0x80u) {
            dst[o++] = (char)cp;
        } else if (cp < 0x800u) {
            dst[o++] = (char)(0xC0u | (cp >> 6));
            dst[o++] = (char)(0x80u | (cp & 0x3Fu));
        } else {
            dst[o++] = (char)(0xE0u | (cp >> 12));
            dst[o++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
            dst[o++] = (char)(0x80u | (cp & 0x3Fu));
        }
    }
    dst[o] = '\0';
    return *s == '"' ? s + 1 : s;
}

/* I285k step 2: a playlist id (PL..., OLAK5uy_..., 2 to 48 of [A-Za-z0-9_-]) as the playlists search returns it; never a song id. */
static int pl_ok(const char* s) {
    size_t i;

    for (i = 0; s[i] != '\0'; i++) {
        char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return 0;
        }
    }
    return i >= 2u && i <= 48u;
}

/* I285j: YouTube Music songs search (InnerTube WEB_REMIX). Each musicResponsiveListItemRenderer holds the video id and the
 * flexColumns "text" runs: title, then artist, separator, album, separator, duration (plays may follow). Own scan, no parser
 * library. shortcut: artist is the first run only (a "A & B" credit keeps "A"); the album is the run right after the first
 * separator, the duration the first later run shaped like m:ss or h:mm:ss (I285j2; both go out through the sink's row_ext). */
static uint32_t clock_secs(const char* s) {
    uint32_t total = 0, part = 0;
    int digits = 0, colons = 0;

    for (; *s != '\0'; s++) {
        if (*s >= '0' && *s <= '9') {
            part = part * 10u + (uint32_t)(*s - '0');
            digits++;
        } else if (*s == ':' && digits > 0 && colons < 2) {
            total = total * 60u + part;
            part = 0;
            digits = 0;
            colons++;
        } else {
            return 0;
        }
    }
    return colons > 0 && digits > 0 ? total * 60u + part : 0u;
}

static int music_rows(char* body, sel_search_sink* out, int pl) {
    static const char tag[] = "\"musicResponsiveListItemRenderer\"";
    const char* idtag = pl ? "\"browseId\":\"VL" : "\"videoId\":\""; /* I285k step 2: pl = the playlists answer, hits flagged by format */
    char* p = strstr(body, tag);
    int rows = 0;

    while (p != NULL) {
        char* next = strstr(p + sizeof tag - 1u, tag);
        char* vid = strstr(p, idtag);
        char* fx = strstr(p, "\"flexColumns\"");
        char* menu = fx != NULL ? strstr(fx, "\"menu\"") : NULL;
        char id[64], title[160], artist[96], album[96], run[96];
        int n = 0;
        uint32_t secs = 0;

        title[0] = artist[0] = album[0] = '\0';
        if (vid != NULL && fx != NULL && (next == NULL || (vid < next && fx < next))) {
            char* t = fx;

            json_text(vid + strlen(idtag), id, sizeof id);
            if (menu == NULL || (next != NULL && menu > next)) {
                menu = next;
            }
            while ((t = strstr(t, "\"text\":\"")) != NULL && (menu == NULL || t < menu)) {
                t = (char*)json_text(t + 8, run, sizeof run);
                if (pl) { /* title, then the first run that is not the "Playlist" label, a separator or the song count */
                    if (n == 0) {
                        memcpy(title, run, sizeof title < sizeof run ? sizeof title : sizeof run);
                    } else if (artist[0] == '\0' && strcmp(run, "Playlist") != 0 && strstr(run, "\xe2\x80\xa2") == NULL && strstr(run, "song") == NULL) {
                        memcpy(artist, run, sizeof artist);
                    }
                    n++;
                    continue;
                }
                if (n == 0) {
                    memcpy(title, run, sizeof title < sizeof run ? sizeof title : sizeof run);
                } else if (n == 1) {
                    memcpy(artist, run, sizeof artist);
                } else if (n >= 2 && (secs = clock_secs(run)) != 0u) {
                    break;
                } else if (n == 3) {
                    memcpy(album, run, sizeof album);
                }
                n++;
            }
            ytdlp_clean(title);
            ytdlp_clean(artist);
            ytdlp_clean(album);
            if ((pl ? pl_ok(id) : id_ok(id)) && title[0] != '\0') {
                const char* fmt = pl ? "YouTube playlist" : "YouTube";

                rows++;
                if (!(out->row_ext != NULL ? out->row_ext(out->ctx, id, title, artist, fmt, album, secs)
                                           : out->row(out->ctx, id, title, artist, fmt))) {
                    return rows;
                }
            }
        }
        p = next;
    }
    return rows;
}

/* POSTs the search; returns the rows delivered, -1 when curl or the answer fails. SELECTA_YTMUSIC=0 turns it off (tests). */
static int music_search(const char* query, sel_search_sink* out, int pl) {
    static const char head[] = "{\"context\":{\"client\":{\"clientName\":\"WEB_REMIX\",\"clientVersion\":\"1.20250101.01.00\",\"hl\":\"en\"}},"
                               "\"params\":\"";
    /* songs filter, then (I285k step 2) the community playlists filter */
    const char* params = pl ? "EgeKAQQoAEABagwQDhAKEAMQBBAJEAU=" : "EgWKAQIIAWoMEA4QChADEAQQCRAF";
    char body[700], cmd[1400], *buf;
    size_t o = sizeof head - 1u, got = 0, cap = 3u << 20;
    const char* off = getenv("SELECTA_YTMUSIC");
    FILE* f;
    int rows, st;

    if (off != NULL && off[0] == '0') {
        return -1;
    }
    memcpy(body, head, o);
    o += (size_t)snprintf(body + o, sizeof body - o, "%s\",\"query\":\"", params);
    for (; *query != '\0' && o + 8u < sizeof body; query++) {
        unsigned char c = (unsigned char)*query;

        if (c == '"' || c == '\\') {
            body[o++] = '\\';
        }
        if (c >= 32u) {
            body[o++] = (char)c;
        }
    }
    memcpy(body + o, "\"}", 3u);
    snprintf(cmd, sizeof cmd,
             "curl -s -f --max-time 20 -H 'Content-Type: application/json' -H 'Origin: https://music.youtube.com' --data-binary ");
    if (!ytdlp_quote(cmd, sizeof cmd, body) || strlen(cmd) + 90u > sizeof cmd) {
        return -1;
    }
    strcat(cmd, " 'https://music.youtube.com/youtubei/v1/search?prettyPrint=false' 2>/dev/null");
    if ((buf = malloc(cap)) == NULL || (f = popen(cmd, "r")) == NULL) {
        free(buf);
        return -1;
    }
    while (got + 1u < cap && (o = fread(buf + got, 1, cap - 1u - got, f)) > 0) {
        got += o;
    }
    buf[got] = '\0';
    st = pclose(f);
    rows = st == 0 ? music_rows(buf, out, pl) : -1;
    free(buf);
    return rows;
}

/* I285k: a pasted youtube.com / music.youtube.com / youtu.be link carrying list=<id> becomes the canonical playlist URL in url
 * (only [A-Za-z0-9_-] of the id reach the shell). Returns 0 for any other query. */
static int playlist_url(const char* q, char* url, size_t n) {
    const char* p = strstr(q, "list=");
    size_t len = 0;

    if (strstr(q, "youtube.com/") == NULL && strstr(q, "youtu.be/") == NULL) {
        return 0;
    }
    if (p == NULL || p == q || (p[-1] != '?' && p[-1] != '&')) {
        return 0;
    }
    p += 5;
    while (isalnum((unsigned char)p[len]) || p[len] == '_' || p[len] == '-') {
        len++;
    }
    return len > 0 && snprintf(url, n, "https://www.youtube.com/playlist?list=%.*s", (int)len, p) < (int)n;
}

/* I285i: the host relay (`selecta-cli ytrelay`, design 2026-11-23-i285g-youtube-video section 12): its "http://<host>:<port>" from
 * sources.youtube_relay, NULL when unset. Every request carries sources.youtube_relay_key as the `key` query parameter (a query
 * parameter, not a header: the engine's HTTP stream path opens the play URL and sends no custom headers). */
static const char* relay_url(const sel_host* host) {
    const char* r = host != NULL && host->config_get != NULL ? host->config_get(host, "sources.youtube_relay", "") : NULL;

    return r != NULL && strncmp(r, "http://", 7) == 0 ? r : NULL;
}

/* Percent-encodes `s` into `out` (unreserved characters kept); 1 when it fits. */
static int pct(const char* s, char* out, size_t n) {
    size_t o = 0;

    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;

        if (o + 4 > n) {
            return 0;
        }
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            o += (size_t)snprintf(out + o, n - o, "%%%02X", c);
        }
    }
    out[o] = '\0';
    return 1;
}

/* "<relay>/yt/<what>?key=<key>": the start of every relay URL. 1 when it fits. */
static int relay_base(const sel_host* host, const char* relay, const char* what, char* out, size_t n) {
    char k[200];

    return pct(host->config_get(host, "sources.youtube_relay_key", ""), k, sizeof k) &&
           snprintf(out, n, "%s/yt/%s?key=%s", relay, what, k) < (int)n;
}

#ifdef __amigaos__
/* I285i: search on the Amiga = GET <relay>/yt/search?key=<k>&q=<query>; the relay answers one hit per line,
 * "path TAB title TAB artist TAB format TAB album TAB seconds". The file sits in the source's cache dir. Returns the rows, -1 on failure. */
static int relay_search(const sel_host* host, const char* query, sel_search_sink* out) {
    const char* relay = relay_url(host);
    const sel_net* net = host != NULL && host->net != NULL ? host->net(host) : NULL;
    const sel_catalogue* cat = host != NULL && host->catalogue != NULL ? host->catalogue(host) : NULL;
    char url[1400], q[800], path[600], line[1200], *fld[6];
    uint32_t rq = 0;
    unsigned long got = 0;
    int rows = 0, i;
    FILE* f;

    if (relay == NULL || net == NULL || cat == NULL || query == NULL || out == NULL || !pct(query, q, sizeof q) ||
        !relay_base(host, relay, "search", url, sizeof url) || strlen(url) + strlen(q) + 4u > sizeof url ||
        !cat->cache_dir(host, "youtube", path, sizeof path - 16u)) {
        return -1;
    }
    strcat(url, "&q=");
    strcat(url, q);
    strcat(path, "/search.tsv");
    if (net->get_file_wait(host, url, path, 30000u, &rq, &got) != 200 || (f = fopen(path, "r")) == NULL) { /* yt-dlp takes seconds */
        return -1;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        char* nl = strchr(line, '\n');

        if (nl == NULL) {
            continue; /* cut by the buffer: not a whole hit */
        }
        *nl = '\0';
        for (i = 0, fld[0] = line; i < 5 && (fld[i + 1] = strchr(fld[i], '\t')) != NULL; i++) {
            *fld[i + 1]++ = '\0';
        }
        if (i < 5) {
            continue;
        }
        if (!(out->row_ext != NULL ? out->row_ext(out->ctx, fld[0], fld[1], fld[2], fld[3], fld[4], (uint32_t)strtoul(fld[5], NULL, 10))
                                   : out->row(out->ctx, fld[0], fld[1], fld[2], fld[3]))) {
            break;
        }
        rows++;
    }
    fclose(f);
    remove(path);
    return rows;
}
#endif

/* I285i: on the Amiga YouTube exists only through a relay; with none set the source stays out of searches (Johan: hide, not fail on play). */
static int yt_search_ready(const sel_host* host) {
#ifdef __amigaos__
    return relay_url(host) != NULL;
#else
    (void)host;
    return 1;
#endif
}

/* Search: `yt-dlp --dump-single-json --flat-playlist ytsearch25:<query>`. Returns the row count, -1 when the helper fails. */
static int yt_search(const sel_host* host, const char* query, sel_search_sink* out) {
    char arg[400];
    FILE* f;
    char purl[96];
    int rows;

#ifdef __amigaos__
    (void)arg, (void)f, (void)purl, (void)rows;
    return relay_search(host, query, out); /* I285i: the Amiga has no yt-dlp; the host relay runs this same search */
#endif
    ytdlp_warm_once();
    if (query != NULL && out != NULL && playlist_url(query, purl, sizeof purl)) {
        return ytdlp_expand(host, &g_site, purl, out);
    }
    if (query != NULL && out != NULL && (rows = music_search(query, out, 0)) > 0) {
        int more = music_search(query, out, 1); /* I285k step 2: one more request, the playlists, rows flagged by their format */

        return more > 0 ? rows + more : rows;
    }
    if (query == NULL || out == NULL || snprintf(arg, sizeof arg, "ytsearch" SEARCH_ROWS ":%s", query) >= (int)sizeof arg ||
        (f = ytdlp_open(host, "--dump-single-json --flat-playlist", arg)) == NULL) {
        return -1;
    }
    rows = ytdlp_read_entries(f, out, &g_site);
    return ytdlp_close(f, "search", "youtube") ? rows : -1;
}

/* Play: the shared yt-dlp -> ffmpeg FLAC pipe with its spool and "<id>@<seconds>" seek (ytdlp_play_url, I285h/I285l/I285z3). */
static int yt_play_url(const sel_host* host, const char* path, char* out, size_t n) {
    /* I285i: with sources.youtube_relay = "http://<host>:<port>" the song plays as plain MP3 over HTTP from the host relay
     * (`selecta-cli ytrelay`, which runs this same pipe), so the Amiga, which has no yt-dlp, plays YouTube with its HTTP + MP3 path. */
    const char* relay = relay_url(host);

    if (relay != NULL) {
        char id[ID_LEN + 1], what[24];
        unsigned long start = 0;
        size_t o;

        if (path == NULL || strlen(path) < ID_LEN) {
            return 0;
        }
        memcpy(id, path, ID_LEN);
        id[ID_LEN] = '\0';
        if (!id_ok(id)) {
            return 0;
        }
        if (path[ID_LEN] == '@') { /* I285l: "<id>@<seconds>" restarts the download at that time (a seek) */
            char* end;
            start = strtoul(path + ID_LEN + 1, &end, 10);
            if (end == path + ID_LEN + 1 || *end != '\0' || start > 86400ul) {
                return 0;
            }
        } else if (path[ID_LEN] != '\0') {
            return 0;
        }
        snprintf(what, sizeof what, "%s.mp3", id);
        if (!relay_base(host, relay, what, out, n)) {
            return 0;
        }
        o = strlen(out);
        return start == 0ul || snprintf(out + o, n - o, "&start=%lu", start) < (int)(n - o);
    }
#ifdef __amigaos__
    return 0; /* no relay set: the Amiga has no yt-dlp to run */
#endif
    return ytdlp_play_url(host, &g_site, path, out, n);
}

#ifndef __amigaos__
/* I285g-2: the picture track of a song for the desktop video (the audio is the pipe above). On unless pref sources.youtube_video = off (default on, I285g-4):
 * the resolve is a 2-5 s yt-dlp run on the read thread, only worth it once a surface draws the video. `quality` snaps down the ladder
 * 360/480/720/1080 (below 360 is 360, unknown 0 is 720). avc1 only, because AVFoundation plays H.264 and not VP9/AV1. The answer is
 * cached for the last song and height (a replay, a second surface, the retry after an expiry within the same minute costs no spawn). */
static pthread_mutex_t g_vid_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    char id[ID_LEN + 1];
    uint32_t height;
    char url[VIDEO_URL_MAX];
} g_vid;

static int yt_video_url(const sel_host* host, const char* path, uint32_t quality, char* out, size_t n) {
    static const uint32_t ladder[] = {360u, 480u, 720u, 1080u};
    const char* on = host != NULL && host->config_get != NULL ? host->config_get(host, "sources.youtube_video", "on") : NULL;
    uint32_t h = quality == 0u ? 720u : ladder[0];
    char flags[96], line[VIDEO_URL_MAX];
    size_t i, len;
    int ok = 0;
    FILE* f;

    if (on == NULL || strcmp(on, "on") != 0 || path == NULL || strlen(path) != ID_LEN || !id_ok(path)) {
        return 0;
    }
    for (i = 0; i < sizeof ladder / sizeof ladder[0]; i++) {
        h = quality >= ladder[i] ? ladder[i] : h;
    }
    pthread_mutex_lock(&g_vid_lock);
    if (strcmp(g_vid.id, path) == 0 && g_vid.height == h && strlen(g_vid.url) < n) {
        memcpy(out, g_vid.url, strlen(g_vid.url) + 1u);
        pthread_mutex_unlock(&g_vid_lock);
        return 1;
    }
    pthread_mutex_unlock(&g_vid_lock);
    snprintf(flags, sizeof flags, "--no-playlist -g -f 'bestvideo[vcodec^=avc1][height<=%u]' ", (unsigned)h);
    f = ytdlp_open(host, flags, path);
    if (f == NULL) {
        return 0;
    }
    /* a line that fills the buffer is a truncated URL (googlevideo answers 403 to it): rejected, as the audio side does */
    if (fgets(line, sizeof line, f) != NULL && (len = strlen(line)) > 0u && line[len - 1u] == '\n') {
        line[len - 1u] = '\0';
        ok = strncmp(line, "http", 4) == 0 && len < n;
    }
    while (fgetc(f) != EOF) {
    }
    if (!ytdlp_close(f, "video url", "youtube") || !ok) {
        return 0;
    }
    memcpy(out, line, strlen(line) + 1u);
    pthread_mutex_lock(&g_vid_lock);
    memcpy(g_vid.id, path, ID_LEN + 1u);
    g_vid.height = h;
    memcpy(g_vid.url, line, strlen(line) + 1u);
    pthread_mutex_unlock(&g_vid_lock);
    return 1;
}
#else
#define yt_video_url NULL /* the Amiga has no yt-dlp and no video surface */
#endif
/* I285o3: chapters from the info JSON the local play pipe wrote. With a relay set there is no local file: 0 (the relay's /yt/<id>.json
 * is row I285o9). */
static int yt_extras(const sel_host* host, const char* path, sel_song_extras* out) {
    if (relay_url(host) != NULL) {
        return 0;
    }
    return path != NULL && id_ok(path) ? ytdlp_extras(&g_site, path, out) : 0;
}

static int yt_url(const char* path, char* out, size_t n) {
    return path != NULL && id_ok(path) && snprintf(out, n, "https://www.youtube.com/watch?v=%s", path) < (int)n;
}

/* youtube.com/watch?v=<id>, music.youtube.com/watch?v=<id> and youtu.be/<id> (query tail after the id is ignored). */
static int yt_path_in(const char* url, char* path, size_t n) {
    static const char* const pre[] = {"://www.youtube.com/watch?v=", "://music.youtube.com/watch?v=", "://youtube.com/watch?v=",
                                      "://youtu.be/"};
    size_t i;

    for (i = 0; url != NULL && i < sizeof pre / sizeof pre[0]; i++) {
        const char* p = strstr(url, pre[i]);
        char id[ID_LEN + 1u];

        if (p == NULL || p - url > 5) {
            continue;
        }
        p += strlen(pre[i]);
        if (strlen(p) < ID_LEN) {
            continue;
        }
        memcpy(id, p, ID_LEN);
        id[ID_LEN] = '\0';
        if (id_ok(id) && n > ID_LEN && (p[ID_LEN] == '\0' || strchr("&?#", p[ID_LEN]) != NULL)) {
            memcpy(path, id, ID_LEN + 1u);
            return 1;
        }
    }
    return 0;
}

static int yt_parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    static const char fmt[] = "YouTube";

    if (path == NULL || !id_ok(path) || n < sizeof fmt) {
        return 0;
    }
    memcpy(scratch, fmt, sizeof fmt);
    out[0].tag = SEL_SRC_FORMAT;
    out[0].value = (uintptr_t)scratch;
    out[1].tag = SEL_TAG_END;
    out[1].value = 0;
    return 1;
}

/* I285k step 2: the rows of a playlist hit; the id is checked before it reaches the shell. */
static int yt_expand(const sel_host* host, const char* path, sel_search_sink* out) {
    char url[96];

    return path != NULL && pl_ok(path) && snprintf(url, sizeof url, "https://www.youtube.com/playlist?list=%s", path) < (int)sizeof url
               ? ytdlp_expand(host, &g_site, url, out)
               : -1;
}

static const sel_source g_youtube = {
    "youtube", "YouTube", "https://www.youtube.com/",
    "Search and play YouTube audio through your own yt-dlp (not bundled; install it first).",
    g_tags, NULL, yt_parse, NULL, yt_url, yt_path_in, NULL, NULL, NULL, SEL_SOURCE_REMOTE | SEL_SOURCE_STREAMS | SEL_SOURCE_SLOW_SEARCH | SEL_SOURCE_PIPE_SEEK,
    NULL, yt_play_url,
    yt_search, yt_search_ready, yt_expand, yt_video_url, yt_extras,
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor_stats("youtube", &g_youtube, (const void*)(uintptr_t)ytdlp_stats);
}
