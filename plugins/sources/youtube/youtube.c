/* The `youtube` source descriptor (row I285a; plan 2026-10-26-youtube-source sections 2, 3). Selecta never talks to YouTube
 * itself: it runs the user's `yt-dlp` (not bundled, desktop only) for the search list and for the stream URL, and plays that
 * URL through the one stream path (SEL_SOURCE_STREAMS, sel_live). A song key is `youtube:<11 character video id>`.
 * Defaults taken for the plan's open questions: Q-YT-1 Opus/WebM first (the resolve asks bestaudio[ext=webm]), Q-YT-2 songs
 * only (flat search entries, no playlist import), Q-YT-3 pinned rows are normal songs.
 * Missing yt-dlp: a search answers -1 with the line "youtube: yt-dlp not found" on stderr.
 * I285b: every helper spawn is counted and the last outcome kept (stats hook: helper_runs, state ok|missing|failed|idle); the helper
 * runs under a 60 s wall-clock alarm (perl, when installed) on top of yt-dlp's --socket-timeout.
 * shortcut: no YouTube Music chip yet; without perl the wall-clock alarm is skipped; plan rows I285c..f. */
#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/descriptor.h"
#include "source/json_scan.h"

#include <stdio.h>
#include <string.h>

#define ID_LEN 11u
#define SEARCH_ROWS "25"
#define HELPER_SECONDS "60"
/* A GUI started from Finder or a launcher has PATH=/usr/bin:/bin, without the Homebrew dirs where yt-dlp lives (I285c): append them,
 * after PATH so a system yt-dlp still wins; SELECTA_YTDLP_DIRS replaces the list (tests). Exit 127 when yt-dlp is absent. */
#define YTDLP_PATH_SETUP \
    "PATH=\"$PATH:${SELECTA_YTDLP_DIRS-/opt/homebrew/bin:/usr/local/bin}\"; export PATH; command -v yt-dlp >/dev/null 2>&1 || exit 127; "

static uint32_t g_runs;
static const char* g_state = "idle"; /* a string literal pointer: ok, missing, failed */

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

/* Appends `s` single-quoted to cmd (a quote inside becomes '\''). 0 when it does not fit. */
static int quote_into(char* cmd, size_t n, const char* s) {
    size_t o = strlen(cmd);

    if (o + 2u >= n) {
        return 0;
    }
    cmd[o++] = '\'';
    for (; *s != '\0'; s++) {
        if (*s == '\'') {
            if (o + 4u >= n) {
                return 0;
            }
            memcpy(cmd + o, "'\\''", 4u);
            o += 4u;
        } else {
            if (o + 1u >= n) {
                return 0;
            }
            cmd[o++] = *s;
        }
    }
    if (o + 2u > n) {
        return 0;
    }
    cmd[o++] = '\'';
    cmd[o] = '\0';
    return 1;
}

/* I285q: pref sources.youtube_login = none|safari|chrome|firefox adds `--cookies-from-browser <browser>` (Premium quality, private
 * playlists). Only a name from this fixed list ever reaches the shell string, and the cookies stay with yt-dlp: Selecta never reads,
 * stores or logs them. Anything else (a bad pref value) reads as none. */
static const char* login_flag(const sel_host* host) {
    static const char* const ok[] = {"safari", "chrome", "firefox"};
    static const char* const flag[] = {"--cookies-from-browser safari ", "--cookies-from-browser chrome ", "--cookies-from-browser firefox "};
    const char* v = host != NULL && host->config_get != NULL ? host->config_get(host, "sources.youtube_login", "none") : NULL;
    size_t i;

    for (i = 0; v != NULL && i < sizeof ok / sizeof ok[0]; i++) {
        if (strcmp(v, ok[i]) == 0) {
            return flag[i];
        }
    }
    return "";
}

/* Runs `yt-dlp <flags> <arg>` and returns its stdout stream (caller pclose). stderr is dropped: the exit status carries the failure. */
static FILE* helper_open(const sel_host* host, const char* flags, const char* arg) {
    char cmd[2048];

    /* t() ends a hung helper after HELPER_SECONDS (SIGALRM, so pclose reports a failure) */
    snprintf(cmd, sizeof cmd,
             YTDLP_PATH_SETUP "t() { if command -v perl >/dev/null 2>&1; then perl -e 'alarm shift; exec @ARGV' "
             HELPER_SECONDS " \"$@\"; else \"$@\"; fi; }; t yt-dlp --no-warnings --socket-timeout 15 %s%s ",
             login_flag(host), flags);
    if (!quote_into(cmd, sizeof cmd, arg) || strlen(cmd) + 12u > sizeof cmd) {
        return NULL;
    }
    strcat(cmd, " 2>/dev/null");
    __atomic_fetch_add(&g_runs, 1u, __ATOMIC_RELAXED);
    return popen(cmd, "r");
}

static int helper_close(FILE* f, const char* what) {
    int st = pclose(f);

    if (st != 0) {
        int missing = st == 127 << 8;

        __atomic_store_n(&g_state, missing ? "missing" : "failed", __ATOMIC_RELAXED);
        fprintf(stderr, "youtube: yt-dlp %s failed (%s)\n", what, missing ? "yt-dlp not found: install it, e.g. brew install yt-dlp" : "see yt-dlp");
        return 0;
    }
    __atomic_store_n(&g_state, "ok", __ATOMIC_RELAXED);
    return 1;
}

typedef struct entry {
    char id[ID_LEN + 8u];
    char title[160];
    char uploader[96];
    char channel[96];
} entry;

static char* field_of(entry* e, const char* key, size_t* n) {
    if (strcmp(key, "id") == 0) {
        *n = sizeof e->id;
        return e->id;
    }
    if (strcmp(key, "title") == 0) {
        *n = sizeof e->title;
        return e->title;
    }
    if (strcmp(key, "uploader") == 0) {
        *n = sizeof e->uploader;
        return e->uploader;
    }
    if (strcmp(key, "channel") == 0) {
        *n = sizeof e->channel;
        return e->channel;
    }
    return NULL;
}

/* One entry object, its '{' consumed. Strings are kept when named in field_of; every other value is skipped. */
static int read_entry(FILE* f, entry* e) {
    char key[24];
    int c;

    memset(e, 0, sizeof *e);
    for (;;) {
        c = sel_json_skip_ws(f);
        if (c == '}') {
            return 1;
        }
        if (c == ',') {
            continue;
        }
        if (c != '"' || !sel_json_read_string(f, key, sizeof key) || sel_json_skip_ws(f) != ':') {
            return 0;
        }
        c = sel_json_skip_ws(f);
        if (c == '"') {
            size_t n = 0;
            char* dst = field_of(e, key, &n);

            if (!sel_json_read_string(f, dst, dst != NULL ? n : 0)) {
                return 0;
            }
            c = sel_json_skip_ws(f);
            if (c == '}') {
                return 1;
            }
        } else {
            int end = 0;

            if (c == EOF || !sel_json_skip_value(f, c, &end)) {
                return 0;
            }
            if (end == '}') {
                return 1;
            }
        }
    }
}

static void clean(char* s) {
    for (; *s != '\0'; s++) {
        if ((unsigned char)*s < 32u) {
            *s = ' ';
        }
    }
}

/* The answer is {"entries":[{..}, ..], ..}: rows go to the sink; returns the row count. */
static int read_entries(FILE* f, sel_search_sink* out) {
    char key[24];
    entry e;
    int c, rows = 0;

    if (sel_json_skip_ws(f) != '{') {
        return 0;
    }
    for (;;) {
        c = sel_json_skip_ws(f);
        if (c == ',') {
            continue;
        }
        if (c != '"' || !sel_json_read_string(f, key, sizeof key) || sel_json_skip_ws(f) != ':') {
            return rows;
        }
        c = sel_json_skip_ws(f);
        if (strcmp(key, "entries") == 0 && c == '[') {
            while ((c = sel_json_skip_ws(f)) != EOF && c != ']') {
                if (c == ',') {
                    continue;
                }
                if (c != '{' || !read_entry(f, &e)) {
                    return rows;
                }
                if (!id_ok(e.id) || e.title[0] == '\0') {
                    continue; /* a channel or playlist entry: songs only (Q-YT-2) */
                }
                clean(e.title);
                clean(e.uploader);
                rows++;
                if (!out->row(out->ctx, e.id, e.title, e.uploader[0] != '\0' ? e.uploader : e.channel, "YouTube")) {
                    return rows;
                }
            }
            return rows;
        } else {
            int end = 0;

            if (c == EOF || !sel_json_skip_value(f, c, &end) || end == '}') {
                return rows;
            }
        }
    }
}

/* Search: `yt-dlp --dump-single-json --flat-playlist ytsearch25:<query>`. Returns the row count, -1 when the helper fails. */
static int yt_search(const sel_host* host, const char* query, sel_search_sink* out) {
    char arg[400];
    FILE* f;
    int rows;

    if (query == NULL || out == NULL || snprintf(arg, sizeof arg, "ytsearch" SEARCH_ROWS ":%s", query) >= (int)sizeof arg ||
        (f = helper_open(host, "--dump-single-json --flat-playlist", arg)) == NULL) {
        return -1;
    }
    rows = read_entries(f, out);
    return helper_close(f, "search") ? rows : -1;
}

/* Play (I285h): googlevideo URLs answer 403 to any client but yt-dlp's own, so Selecta does not fetch the URL: the stream is a
 * `pipe:` source, yt-dlp's stdout (webm/opus, transcoded to FLAC (lossless, no second lossy step) by ffmpeg when present (not under the SELECTA_YTDLP_DIRS test hook) because Selecta has no Opus decoder; no wall-clock alarm: a long song downloads for minutes). The engine's live stream
 * path reads the pipe and kills the child on STOP, cancel or a new OPEN. */
static int yt_play_url(const sel_host* host, const char* path, char* out, size_t n) {
    if (path == NULL || !id_ok(path)) {
        return 0;
    }
    __atomic_fetch_add(&g_runs, 1u, __ATOMIC_RELAXED);
    return snprintf(out, n, "pipe:" YTDLP_PATH_SETUP "set -o pipefail; yt-dlp --no-warnings --socket-timeout 15 %s-f 'bestaudio[ext=webm]/bestaudio' "
                            "--no-playlist -o - '%s' 2>/dev/null | if [ -z \"${SELECTA_YTDLP_DIRS+x}\" ] && command -v ffmpeg >/dev/null 2>&1; then "
                            "ffmpeg -loglevel error -i pipe:0 -vn -c:a flac -compression_level 0 -f flac pipe:1; else cat; fi", login_flag(host), path) < (int)n;
}

static void yt_stats(uint32_t* runs, const char** state) {
    *runs = __atomic_load_n(&g_runs, __ATOMIC_RELAXED);
    *state = __atomic_load_n(&g_state, __ATOMIC_RELAXED);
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

static const sel_source g_youtube = {
    "youtube", "YouTube", "https://www.youtube.com/",
    "Search and play YouTube audio through your own yt-dlp (not bundled; install it first).",
    g_tags, NULL, yt_parse, NULL, yt_url, yt_path_in, NULL, NULL, NULL, SEL_SOURCE_REMOTE | SEL_SOURCE_STREAMS | SEL_SOURCE_SLOW_SEARCH,
    NULL, yt_play_url,
    yt_search, NULL,
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor_stats("youtube", &g_youtube, (const void*)(uintptr_t)yt_stats);
}
