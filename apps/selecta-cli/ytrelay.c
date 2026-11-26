/* `selecta-cli ytrelay [--port N] [--login none|safari|chrome|firefox]` (rows I285i, I285p-P8, designs 2026-11-23-i285g-youtube-video
 * section 12 and 2026-11-24-i285p-ytdlp-sites section 6): the yt-dlp host relay for the Amiga, which has no yt-dlp or Python.
 * GET /s/<source>/<percent-encoded path>.mp3?key=<k>[&start=<s>] answers the song as MP3 over plain HTTP; GET /s/<source>/search?key=<k>&q=<query>
 * answers that source's search as text lines; <source> is youtube or any other streams source with the pipe seek. /yt/... stays as the
 * alias of /s/youtube/... so a deployed Amiga keeps working. The audio comes from the source's own play pipe (sel_source_stream_url on
 * "<source>:<path>[@<s>]"), piped through ffmpeg to MP3: there is no second yt-dlp invocation path. One forked child per
 * request; the child's process group is killed when the client goes away. Without ffmpeg (or under the SELECTA_YTDLP_DIRS
 * test hook) the pipe's bytes pass through unchanged. Listens on all interfaces;
 * every request needs the shared key (Johan 2026-11-24: LAN plus a shared key), else 403. */
#include "cli.h"
#include "net/net.h"
#include "source.h"

#include <selecta/host.h>
#include <selecta/registry.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __amigaos__
#include <ctype.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#define RELAY_PORT 8285u
#define USAGE "usage: selecta-cli ytrelay --key K [--port N (0: any free)] [--login none|safari|chrome|firefox]\n"

static const char* g_login = "none";
static const char* g_key = NULL;

static const char* relay_config(const sel_host* h, const char* key, const char* def) {
    (void)h;
    if (strcmp(key, "sources.youtube_login") == 0) {
        return g_login;
    }
    return strcmp(key, "sources.ytdlp_relay") == 0 || strcmp(key, "sources.youtube_relay") == 0 ? "" : def; /* never relay to ourselves */
}

static void reply(int h, const char* status) {
    char buf[160];
    int n = snprintf(buf, sizeof buf, "HTTP/1.0 %s\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n%s\n", status, status);

    (void)sel_net_send(h, buf, (size_t)n, 5000u);
}

/* The request target of "GET <target> HTTP/1.x" into `t`. 1 on success. */
static int request_target(const char* req, char* t, size_t n) {
    const char* e;

    if (strncmp(req, "GET ", 4) != 0 || (e = strchr(req + 4, ' ')) == NULL || (size_t)(e - req - 4) >= n) {
        return 0;
    }
    memcpy(t, req + 4, (size_t)(e - req - 4));
    t[e - req - 4] = '\0';
    return 1;
}

/* Query parameter `name` of the query string `q` ("a=1&b=2"), '+' and %XX decoded. 1 when present and it fits. */
static int param(const char* q, const char* name, char* out, size_t n) {
    size_t len = strlen(name), o = 0;

    for (; q != NULL; q = strchr(q, '&') != NULL ? strchr(q, '&') + 1 : NULL) {
        if (strncmp(q, name, len) != 0 || q[len] != '=') {
            continue;
        }
        for (q += len + 1; *q != '\0' && *q != '&'; q++) {
            int c = *q == '+' ? ' ' : (unsigned char)*q;

            if (c == '%' && isxdigit((unsigned char)q[1]) && isxdigit((unsigned char)q[2])) {
                char hex[3] = {q[1], q[2], '\0'};

                c = (int)strtol(hex, NULL, 16);
                q += 2;
            }
            if (o + 1 >= n) {
                return 0;
            }
            out[o++] = (char)c;
        }
        out[o] = '\0';
        return 1;
    }
    return 0;
}

/* Percent-decodes src[0..len) into out (no '+' rule: a path, not a form). 1 when it fits and holds no control byte. */
static int path_decode(const char* src, size_t len, char* out, size_t n) {
    size_t i, o = 0;

    for (i = 0; i < len; i++) {
        int c = (unsigned char)src[i];

        if (c == '%' && i + 2 < len && isxdigit((unsigned char)src[i + 1]) && isxdigit((unsigned char)src[i + 2])) {
            char hex[3] = {src[i + 1], src[i + 2], '\0'};

            c = (int)strtol(hex, NULL, 16);
            i += 2;
        }
        if (c < 0x20 || c == 0x7f || o + 1 >= n) {
            return 0;
        }
        out[o++] = (char)c;
    }
    out[o] = '\0';
    return o > 0;
}

/* The sources the relay serves: a streams source with the pipe seek (youtube and every site of the yt-dlp table), nothing else. */
static int relay_source_ok(const char* id) {
    const sel_source* s = sel_source_find(id);

    return s != NULL && sel_source_is_stream(id) && (s->flags & SEL_SOURCE_PIPE_SEEK) != 0;
}

/* The `/s/<source>/` (or the old `/yt/`, source youtube) prefix of `path`: the source id into src, the rest of the path returned. */
static const char* split_source(const char* path, char* src, size_t n) {
    const char* slash;
    size_t len;

    if (strncmp(path, "/yt/", 4) == 0) {
        strcpy(src, "youtube");
        return path + 4;
    }
    if (strncmp(path, "/s/", 3) != 0 || (slash = strchr(path + 3, '/')) == NULL) {
        return NULL;
    }
    len = (size_t)(slash - path - 3);
    if (len == 0 || len >= n || strspn(path + 3, "abcdefghijklmnopqrstuvwxyz0123456789_") < len) {
        return NULL;
    }
    memcpy(src, path + 3, len);
    src[len] = '\0';
    return slash + 1;
}

/* "/s/<source>/<encoded path>.mp3" (or "/yt/<id>.mp3") plus an optional start=<s> into the source key "<source>:<path>[@<s>]". 1 on success. */
static int song_key(const char* path, const char* q, char* key, size_t n) {
    char v[16], src[32], dec[900], *end;
    const char* rest = split_source(path, src, sizeof src);
    unsigned long start = 0;
    size_t len;

    if (rest == NULL || (len = strlen(rest)) <= 4u || strcmp(rest + len - 4, ".mp3") != 0 || !relay_source_ok(src) ||
        !path_decode(rest, len - 4u, dec, sizeof dec)) {
        return 0;
    }
    if (param(q, "start", v, sizeof v)) {
        start = strtoul(v, &end, 10);
        if (end == v || *end != '\0' || start > 86400ul) {
            return 0;
        }
    }
    return (start > 0ul ? snprintf(key, n, "%s:%s@%lu", src, dec, start) : snprintf(key, n, "%s:%s", src, dec)) < (int)n;
}

/* Search hits as text lines "path TAB title TAB artist TAB format TAB album TAB seconds" (the Amiga's relay_search reads them). */
typedef struct tsv {
    char buf[65536];
    size_t used;
} tsv;

static void tsv_field(tsv* t, const char* s, char end) {
    for (; s != NULL && *s != '\0' && t->used + 2u < sizeof t->buf; s++) {
        t->buf[t->used++] = *s == '\t' || *s == '\n' || *s == '\r' ? ' ' : *s;
    }
    t->buf[t->used++] = end;
}

static int tsv_row_ext(void* ctx, const char* path, const char* title, const char* artist, const char* format, const char* album,
                       uint32_t secs) {
    tsv* t = ctx;
    char d[16];

    if (t->used + 2048u > sizeof t->buf) {
        return 0; /* full: stop the search */
    }
    snprintf(d, sizeof d, "%lu", (unsigned long)secs);
    tsv_field(t, path, '\t');
    tsv_field(t, title, '\t');
    tsv_field(t, artist, '\t');
    tsv_field(t, format, '\t');
    tsv_field(t, album, '\t');
    tsv_field(t, d, '\n');
    return 1;
}

static int tsv_row(void* ctx, const char* path, const char* title, const char* artist, const char* format) {
    return tsv_row_ext(ctx, path, title, artist, format, "", 0u);
}

/* GET /s/<source>/search?q=<query>: that source's own search (no second yt-dlp path), 502 when it fails. */
static void search_reply(const sel_host* host, int h, const char* source, const char* q) {
    static tsv t;
    static const char head[] = "HTTP/1.0 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nConnection: close\r\n\r\n";
    const sel_source* src = sel_source_find(source);
    sel_search_sink sink;
    char query[400];

    if (!param(q, "q", query, sizeof query) || query[0] == '\0') {
        reply(h, "400 Bad Request");
        return;
    }
    sink.ctx = &t;
    sink.row = tsv_row;
    sink.row_ext = tsv_row_ext;
    sink.row_art = NULL;
    t.used = 0;
    if (src == NULL || src->search == NULL || src->search(host, query, &sink) < 0) {
        reply(h, "502 Bad Gateway");
        return;
    }
    if (sel_net_send(h, head, sizeof head - 1u, 5000u) == 0 && t.used > 0) {
        (void)sel_net_send(h, t.buf, t.used, 30000u);
    }
}

static void serve(const sel_host* host, int h) {
    char req[2048], tgt[2048], k[128], key[1000], url[4096], cmd[4600], buf[16384], *q;
    size_t used = 0, got;
    FILE* f;

    (void)setpgid(0, 0);
    signal(SIGCHLD, SIG_DFL); /* the pipe's shell waits for its own children */
    req[0] = '\0';
    while (strstr(req, "\r\n\r\n") == NULL) {
        int n = used + 1 < sizeof req ? sel_net_recv(h, req + used, sizeof req - 1 - used, 5000u) : -1;

        if (n <= 0) {
            return;
        }
        used += (size_t)n;
        req[used] = '\0';
    }
    if (!request_target(req, tgt, sizeof tgt)) {
        reply(h, "404 Not Found");
        return;
    }
    q = strchr(tgt, '?');
    if (q != NULL) {
        *q++ = '\0';
    }
    /* Johan 2026-11-24: LAN plus a shared key. The key is never logged or echoed. */
    if (!param(q, "key", k, sizeof k) || strcmp(k, g_key) != 0) {
        reply(h, "403 Forbidden");
        return;
    }
    {
        char src[32];
        const char* rest = split_source(tgt, src, sizeof src);

        if (rest != NULL && strcmp(rest, "search") == 0 && relay_source_ok(src)) {
            search_reply(host, h, src, q);
            return;
        }
    }
    if (!song_key(tgt, q, key, sizeof key)) {
        reply(h, "404 Not Found");
        return;
    }
    if (sel_source_stream_url(host, key, url, sizeof url) != 1 || strncmp(url, "pipe:", 5) != 0) {
        reply(h, "503 Service Unavailable");
        return;
    }
    snprintf(cmd, sizeof cmd,
             "{ %s; } | if [ -z \"${SELECTA_YTDLP_DIRS+x}\" ] && command -v ffmpeg >/dev/null 2>&1; then "
             "exec ffmpeg -loglevel error -i pipe:0 -vn -c:a libmp3lame -b:a 192k -f mp3 pipe:1; else exec cat; fi",
             url + 5);
    f = popen(cmd, "r");
    got = f != NULL ? fread(buf, 1, sizeof buf, f) : 0;
    if (got == 0) { /* yt-dlp failed before the first byte: an error status, not an empty 200 */
        reply(h, "502 Bad Gateway");
    } else {
        static const char head[] = "HTTP/1.0 200 OK\r\nContent-Type: audio/mpeg\r\nConnection: close\r\n\r\n";

        if (sel_net_send(h, head, sizeof head - 1u, 5000u) == 0) {
            while (got > 0 && sel_net_send(h, buf, got, 30000u) == 0) {
                got = fread(buf, 1, sizeof buf, f);
            }
        }
    }
    sel_net_close(h);
    (void)kill(0, SIGKILL); /* ends yt-dlp and ffmpeg too when the client left early; nothing after this runs */
}

int sel_cli_ytrelay(int argc, char** argv) {
    static sel_host host;
    unsigned port = RELAY_PORT;
    int i, lh;

    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = (unsigned)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--login") == 0 && i + 1 < argc) {
            g_login = argv[++i];
        } else if (strcmp(argv[i], "--key") == 0 && i + 1 < argc) {
            g_key = argv[++i];
        } else {
            fputs(USAGE, stderr);
            return 2;
        }
    }
    if (g_key == NULL) {
        g_key = getenv("SELECTA_YTRELAY_KEY");
    }
    if (g_key == NULL || g_key[0] == '\0') {
        fputs("ytrelay: set a shared key (--key or SELECTA_YTRELAY_KEY); the Amiga's sources.youtube_relay_key must match\n", stderr);
        return 2;
    }
    {
        /* Own spool (the youtube pipe spools under $TMPDIR): the Mac app's spool cleanup and this relay's never delete each other's files. */
        const char* t = getenv("TMPDIR");
        static char tmp[300];

        snprintf(tmp, sizeof tmp, "%s/selecta-ytrelay", t != NULL && t[0] == '/' && strlen(t) < 200u ? t : "/tmp");
        (void)mkdir(tmp, 0700);
        (void)setenv("TMPDIR", tmp, 1);
    }
    host = *sel_host_default(); /* plugins call the other host callbacks (log, query...) at init; a zeroed host jumps to NULL */
    host.config_get = relay_config;
    sel_cli_registry_init(&host);
    sel_source_set_plugins(sel_registry_count, sel_registry_get, &host);
    if (!sel_source_is_stream("youtube")) {
        fputs("ytrelay: the youtube source plugin is not loaded\n", stderr);
        return 1;
    }
    lh = sel_net_listen(&port);
    if (lh < 0) {
        fprintf(stderr, "ytrelay: cannot listen (%d)\n", lh);
        return 1;
    }
    signal(SIGCHLD, SIG_IGN); /* no zombies: nobody waits for a finished request */
    printf("ytrelay_port=%u\n", port);
    fflush(stdout);
    for (;;) {
        int h = sel_net_accept(lh, 1000u);

        if (h == SEL_NET_E_TIMEOUT) {
            continue;
        }
        if (h < 0) {
            fprintf(stderr, "ytrelay: accept failed (%d)\n", h);
            return 1;
        }
        if (fork() == 0) {
            serve(&host, h);
            _exit(0);
        }
        sel_net_close(h);
    }
}
#else
int sel_cli_ytrelay(int argc, char** argv) {
    (void)argc, (void)argv;
    fputs("ytrelay: the relay runs on the host (it needs yt-dlp)\n", stderr);
    return 2;
}
#endif
