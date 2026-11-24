/* `selecta-cli ytrelay [--port N] [--login none|safari|chrome|firefox]` (row I285i, design 2026-11-23-i285g-youtube-video
 * section 12): the YouTube host relay for the Amiga, which has no yt-dlp or Python. GET /yt/<11 char id>.mp3[?start=<s>]
 * answers the song as MP3 over plain HTTP. The audio comes from the youtube source's own play pipe (sel_source_stream_url on
 * "youtube:<id>[@<s>]"), piped through ffmpeg to MP3: there is no second yt-dlp invocation path. One forked child per
 * request; the child's process group is killed when the client goes away. Without ffmpeg (or under the SELECTA_YTDLP_DIRS
 * test hook) the pipe's bytes pass through unchanged. Listens on all interfaces, no auth (LAN only, DEFAULT, Johan to confirm). */
#include "cli.h"
#include "net/net.h"
#include "source.h"

#include <selecta/host.h>
#include <selecta/registry.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __amigaos__
#include <signal.h>
#include <unistd.h>

#define RELAY_PORT 8285u

static const char* g_login = "none";

static const char* relay_config(const sel_host* h, const char* key, const char* def) {
    (void)h;
    if (strcmp(key, "sources.youtube_login") == 0) {
        return g_login;
    }
    return strcmp(key, "sources.youtube_relay") == 0 ? "" : def; /* never relay to ourselves */
}

static void reply(int h, const char* status) {
    char buf[160];
    int n = snprintf(buf, sizeof buf, "HTTP/1.0 %s\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n%s\n", status, status);

    (void)sel_net_send(h, buf, (size_t)n, 5000u);
}

/* Parses "GET /yt/<id>.mp3[?start=<s>] " into the source key "youtube:<id>[@<s>]". 1 on success. */
static int request_key(const char* req, char* key, size_t n) {
    const char* p;
    char* end;
    unsigned long start = 0;
    size_t i;

    if (strncmp(req, "GET /", 5) != 0) {
        return 0;
    }
    for (p = req + 4; p[1] == '/'; p++) {
    }
    if (strncmp(p, "/yt/", 4) != 0) {
        return 0;
    }
    p += 4;
    for (i = 0; i < 11u; i++) {
        char c = p[i];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return 0;
        }
    }
    if (strncmp(p + 11, ".mp3", 4) != 0) {
        return 0;
    }
    if (strncmp(p + 15, "?start=", 7) == 0) {
        start = strtoul(p + 22, &end, 10);
        if (end == p + 22 || *end != ' ' || start > 86400ul) {
            return 0;
        }
    } else if (p[15] != ' ') {
        return 0;
    }
    return (start > 0ul ? snprintf(key, n, "youtube:%.11s@%lu", p, start) : snprintf(key, n, "youtube:%.11s", p)) < (int)n;
}

static void serve(const sel_host* host, int h) {
    char req[2048], key[48], url[4096], cmd[4600], buf[16384];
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
    if (!request_key(req, key, sizeof key)) {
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
        } else {
            fputs("usage: selecta-cli ytrelay [--port N] [--login none|safari|chrome|firefox]\n", stderr);
            return 2;
        }
    }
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
