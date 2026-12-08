/* Shared yt-dlp runner (I285p-P1, design 2026-11-24-i285p-ytdlp-sites section 2.2); moved out of youtube.c unchanged except
 * that the site row supplies the id check, the format label, the title tidy and yt-dlp's play argument. */
#include "source/ytdlp.h"
#include "source/json_scan.h"

#include <selecta/catalogue.h>
#include <selecta/net.h>

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HELPER_SECONDS "60"
#ifdef __amigaos__
/* I285i: the Amiga plays YouTube only through the relay, so it never starts a yt-dlp or curl child (popen fails at once and libc
 * needs none), and on its single CPU the stats counters are plain accesses (m68k gcc has no lock-free atomics: no libatomic link). */
#define popen(cmd, mode) ((void)(cmd), (void)(mode), (FILE*)NULL)
#define pclose(f) ((void)(f), -1)
#define YT_ADD(p, v) (*(p) += (v))
#define YT_STORE(p, v) (*(p) = (v))
#define YT_LOAD(p) (*(p))
#else
#define YT_ADD(p, v) __atomic_fetch_add(p, v, __ATOMIC_RELAXED)
#define YT_STORE(p, v) __atomic_store_n(p, v, __ATOMIC_RELAXED)
#define YT_LOAD(p) __atomic_load_n(p, __ATOMIC_RELAXED)
#endif

#ifndef __amigaos__
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>

/* CTFIX-D4F7 exit hang: popen's child shares the app's process group and a search thread blocked in fread on it ignores the
 * search cancel, so engine destroy joined it for up to the 20 s curl / 60 s yt-dlp limit. This child leads its own process
 * group, so sel_net_kill_children (engine destroy) ends it with its curl / perl / python grandchildren and the read sees EOF. */
#define YT_KIDS 32
static pthread_mutex_t g_kid_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    FILE* f;
    pid_t pid;
} g_kids[YT_KIDS];

FILE* ytdlp_popen(const char* cmd) {
    int fd[2];
    pid_t pid;
    FILE* f;
    size_t i;

    if (pipe(fd) != 0) {
        return NULL;
    }
    /* shortcut: no pipe2 on macOS, so a fork in another thread between pipe and fcntl can leak an end; window is tiny. */
    (void)fcntl(fd[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fd[1], F_SETFD, FD_CLOEXEC);
    if ((pid = fork()) < 0) {
        close(fd[0]);
        close(fd[1]);
        return NULL;
    }
    if (pid == 0) {
        (void)setpgid(0, 0);
        (void)dup2(fd[1], 1);
        execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
        _exit(127);
    }
    (void)setpgid(pid, pid);
    close(fd[1]);
    if ((f = fdopen(fd[0], "r")) == NULL) {
        close(fd[0]);
        (void)kill(-pid, SIGKILL);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
        }
        return NULL;
    }
    pthread_mutex_lock(&g_kid_lock);
    for (i = 0; i < YT_KIDS && g_kids[i].f != NULL; i++) {
    }
    if (i < YT_KIDS) {
        g_kids[i].f = f;
        g_kids[i].pid = pid;
    }
    pthread_mutex_unlock(&g_kid_lock);
    if (i == YT_KIDS) { /* table full: cannot reap later, so refuse rather than leak a zombie */
        fclose(f);
        (void)kill(-pid, SIGKILL);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
        }
        return NULL;
    }
    return f;
}

int ytdlp_pclose(FILE* f) {
    pid_t pid = -1;
    int st = -1;
    size_t i;

    pthread_mutex_lock(&g_kid_lock);
    for (i = 0; i < YT_KIDS; i++) {
        if (g_kids[i].f == f) {
            pid = g_kids[i].pid;
            g_kids[i].f = NULL;
            break;
        }
    }
    pthread_mutex_unlock(&g_kid_lock);
    fclose(f);
    if (pid > 0) {
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
        }
    }
    return st;
}
#endif

static uint32_t g_runs;
static const char* g_state = "idle"; /* a string literal pointer: ok, missing, failed */

int ytdlp_quote(char* cmd, size_t n, const char* s) {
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

void ytdlp_clean(char* s) {
    for (; *s != '\0'; s++) {
        if ((unsigned char)*s < 32u) {
            *s = ' ';
        }
    }
}

/* I285q: pref sources.youtube_login = none|safari|chrome|firefox adds `--cookies-from-browser <browser>` (Premium quality, private
 * playlists). Only a name from this fixed list ever reaches the shell string, and the cookies stay with yt-dlp: Selecta never reads,
 * stores or logs them. Anything else (a bad pref value) reads as none. */
static const char* const g_login_ok[] = {"safari", "chrome", "firefox"};

/* The checked login name (index into g_login_ok), -1 for none. */
static int login_index(const sel_host* host) {
    const char* v = host != NULL && host->config_get != NULL ? host->config_get(host, "sources.youtube_login", "none") : NULL;
    int i;

    for (i = 0; v != NULL && i < (int)(sizeof g_login_ok / sizeof g_login_ok[0]); i++) {
        if (strcmp(v, g_login_ok[i]) == 0) {
            return i;
        }
    }
    return -1;
}

const char* ytdlp_login_flag(const sel_host* host) {
    static const char* const flag[] = {"--cookies-from-browser safari ", "--cookies-from-browser chrome ", "--cookies-from-browser firefox "};
    int i = login_index(host);

    return i < 0 ? "" : flag[i];
}

/* stderr is dropped: the exit status carries the failure. `ask` (may be "") runs first and its `|| ` hands over to the one-shot. */
static int command_after(const sel_host* host, const char* ask, const char* flags, const char* arg, char* cmd, size_t n) {
    /* t() ends a hung helper after HELPER_SECONDS (SIGALRM, so the exit status reports a failure) */
    if (snprintf(cmd, n,
                 YTDLP_PATH_SETUP "t() { if command -v perl >/dev/null 2>&1; then perl -e 'alarm shift; exec @ARGV' "
                 HELPER_SECONDS " \"$@\"; else \"$@\"; fi; }; %st yt-dlp --no-warnings --socket-timeout 15 %s%s ",
                 ask, ytdlp_login_flag(host), flags) >= (int)n) {
        return 0;
    }
    if (!ytdlp_quote(cmd, n, arg) || strlen(cmd) + 12u > n) {
        return 0;
    }
    strcat(cmd, " 2>/dev/null");
    YT_ADD(&g_runs, 1u);
    return 1;
}

int ytdlp_command(const sel_host* host, const char* flags, const char* arg, char* cmd, size_t n) {
    return command_after(host, "", flags, arg, cmd, n);
}

FILE* ytdlp_open(const sel_host* host, const char* flags, const char* arg) {
    char cmd[2048];

    return ytdlp_command(host, flags, arg, cmd, sizeof cmd) ? ytdlp_popen(cmd) : NULL;
}

static char g_ytr_sock[128]; /* the resolver socket, see ytr_sock_init below */
static void ytr_start(void);

/* I285p-P6 (sites design section 5): `--dump-single-json --flat-playlist <arg>` through the warm resolver's "json" op, else the one-shot.
 * Like the play request, an argument with '"' or '\' (not JSON-escaped here) keeps the one-shot.
 * shortcut: a resolver that answers with no bytes (a yt-dlp failure there) gets one one-shot retry, so a dead link costs two runs;
 * pass the resolver's exit code back if that shows up as slow failures. */
FILE* ytdlp_open_json(const sel_host* host, const ytdlp_site* site, const char* arg) {
    char cmd[2048], ask[1024] = "";
#ifndef __amigaos__
    int li = login_index(host);

    ytr_start();
    if (arg != NULL && strpbrk(arg, "\"\\") == NULL &&
        snprintf(ask, sizeof ask, "r=$(printf '{\"op\":\"json\",\"source\":\"%s\",\"login\":\"%s\",\"url\":\"%%s\"}\\n' ", site->id,
                 li < 0 ? "none" : g_login_ok[li]) < (int)sizeof ask) {
        size_t l;

        if (!ytdlp_quote(ask, sizeof ask, arg) || (l = strlen(ask),
            snprintf(ask + l, sizeof ask - l, " | t nc -U '%s' 2>/dev/null) && [ -n \"$r\" ] && printf '%%s\\n' \"$r\" || ", g_ytr_sock) >=
                (int)(sizeof ask - l))) {
            ask[0] = '\0';
        }
    }
#else
    (void)site; /* Amiga has no warm resolver: always the one-shot */
#endif
    return arg != NULL && command_after(host, ask, "--dump-single-json --flat-playlist", arg, cmd, sizeof cmd) ? ytdlp_popen(cmd) : NULL;
}

int ytdlp_status(int st, const char* what, const char* tag) {
    if (st != 0) {
        int missing = st == 127 << 8;

        YT_STORE(&g_state, missing ? "missing" : "failed");
        fprintf(stderr, "%s: yt-dlp %s failed (%s)\n", tag, what, missing ? "yt-dlp not found: install it, e.g. brew install yt-dlp" : "see yt-dlp");
        return 0;
    }
    YT_STORE(&g_state, "ok");
    return 1;
}

int ytdlp_close(FILE* f, const char* what, const char* tag) {
    return ytdlp_status(ytdlp_pclose(f), what, tag);
}

/* YOUTUBE SLOW START (design 2026-11-23-i285g-youtube-video section 11, 2026-11-24-i285p-ytdlp-sites section 5): yt-dlp's Python
 * start-up costs 5-12 s per run. A resolver (ytdlp_resolver.py, embedded) imports yt_dlp once and serves each play on a Unix socket
 * owned by this app process; the play pipe asks it through `nc -U` and falls back to the one-shot yt-dlp when it does not answer. The
 * socket name is per app pid, so the yt-dlp site plugins (each with its own copy of this file) share one resolver. Started (idempotent:
 * a live one answers the ping) on every search and play, so a crashed or idle-ended resolver comes back on the next one. Runs with
 * yt-dlp's own interpreter (its shebang); a yt-dlp that is not a Python script (a frozen binary, the shell test fakes) never starts it.
 * g_ytr_sock is declared above ytdlp_open_json. */

#ifndef __amigaos__ /* host only: the Amiga goes through the relay */
static void ytr_sock_init(void) {
    const char* t = getenv("TMPDIR");

    if (g_ytr_sock[0] != '\0') {
        return;
    }
    if (t == NULL || t[0] != '/' || strchr(t, '\'') != NULL || strlen(t) > 70u) { /* a Unix socket path holds 104 bytes on macOS */
        t = "/tmp";
    }
    snprintf(g_ytr_sock, sizeof g_ytr_sock, "%s/selecta-ytr-%lu.sock", t, (unsigned long)getpid());
}
#endif

#ifndef __amigaos__ /* I285i: the Amiga plays through the relay, never a local yt-dlp */
#include "ytdlp_resolver_py.h" /* k_resolver_py: ytdlp_resolver.py as bytes, generated by plugins/shared/CMakeLists.txt */

/* CTFIX-D4F7: the resolver starter runs as our own child leading its own process group (was system("(...) &"), which handed the
 * python resolver to launchd), so sel_net_kill_children at engine destroy ends it with the app instead of leaving it to its
 * owner-pid poll. Each call forks one starter; a starter that only pinged a live resolver exits at once and is reaped here on the
 * next call (WNOHANG), the one that became the resolver stays a child until quit. */
#define YTR_KIDS 8
static pid_t g_ytr_kids[YTR_KIDS];
static pthread_mutex_t g_ytr_lock = PTHREAD_MUTEX_INITIALIZER;

static void ytr_spawn(const char* cmd) {
    pid_t pid;
    size_t i, slot = YTR_KIDS;

    pthread_mutex_lock(&g_ytr_lock);
    for (i = 0; i < YTR_KIDS; i++) {
        if (g_ytr_kids[i] > 0 && waitpid(g_ytr_kids[i], NULL, WNOHANG) == g_ytr_kids[i]) {
            g_ytr_kids[i] = 0;
        }
        if (g_ytr_kids[i] <= 0 && slot == YTR_KIDS) {
            slot = i;
        }
    }
    if (slot < YTR_KIDS && (pid = fork()) >= 0) {
        if (pid == 0) {
            (void)setpgid(0, 0);
            execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
            _exit(127);
        }
        (void)setpgid(pid, pid);
        g_ytr_kids[slot] = pid;
    }
    /* shortcut: all slots held by live children (8 starters alive at once) skips this start; the next search retries. */
    pthread_mutex_unlock(&g_ytr_lock);
}

static void ytr_start(void) {
    size_t n = sizeof k_resolver_py * 4u + 1024u; /* a quote in the script grows to 4 bytes */
    char* cmd = malloc(n);

    ytr_sock_init();
    if (cmd == NULL) {
        return;
    }
    snprintf(cmd, n, "(" YTDLP_PATH_SETUP "Y=$(command -v yt-dlp); P=$(sed -n '1s/^#! *//p' \"$Y\"); "
                     "case \"$P\" in *python*) printf '{\"op\":\"ping\"}\\n' | nc -U '%s' >/dev/null 2>&1 || exec $P -c ", g_ytr_sock);
    if (ytdlp_quote(cmd, n, (const char*)k_resolver_py) &&
        snprintf(cmd + strlen(cmd), n - strlen(cmd), " '%s' %lu \"$Y\";; esac) </dev/null >/dev/null 2>&1", g_ytr_sock,
                 (unsigned long)getpid()) < (int)(n - strlen(cmd))) {
        ytr_spawn(cmd);
    }
    free(cmd);
}
#else
static void ytr_start(void) {
}
#endif

/* I285z2b: yt-dlp's first run in a process costs seconds (Python import, extractor load, JS player fetch), paid inside the click path.
 * One background `--simulate` at the first search warms the disk cache and the player cache (skipped under the test hook); every call
 * also (re)starts the resolver. */
void ytdlp_warm_once(void) {
    static int done;

    ytr_start();
    if (done || getenv("SELECTA_YTDLP_DIRS") != NULL) return;
    done = 1;
    (void)system(YTDLP_PATH_SETUP "(yt-dlp --simulate -q --no-warnings -f bestaudio --no-playlist 'https://www.youtube.com/watch?v=jNQXAC9IVRw' >/dev/null 2>&1 &) ");
}

void ytdlp_stats(uint32_t* runs, const char** state) {
    *runs = YT_LOAD(&g_runs);
    *state = YT_LOAD(&g_state);
}

typedef struct entry {
    char id[256];
    char url[300];
    char title[160];
    char uploader[96];
    char channel[96];
    char webpage_url[300];
    char artist[96];
    char album[96];
    char track[160];
    char thumb[SEL_EXTRAS_URL_MAX];  /* `thumbnail` */
    char thumbs[SEL_EXTRAS_URL_MAX]; /* the last `thumbnails[].url` (yt-dlp lists them smallest first) */
    uint32_t duration; /* seconds, rounded; 0 = unknown */
} entry;

static char* field_of(entry* e, const char* key, size_t* n) {
    if (strcmp(key, "id") == 0) {
        *n = sizeof e->id;
        return e->id;
    }
    if (strcmp(key, "url") == 0) {
        *n = sizeof e->url;
        return e->url;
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
    if (strcmp(key, "webpage_url") == 0) {
        *n = sizeof e->webpage_url;
        return e->webpage_url;
    }
    if (strcmp(key, "artist") == 0) {
        *n = sizeof e->artist;
        return e->artist;
    }
    if (strcmp(key, "album") == 0) {
        *n = sizeof e->album;
        return e->album;
    }
    if (strcmp(key, "track") == 0) {
        *n = sizeof e->track;
        return e->track;
    }
    if (strcmp(key, "thumbnail") == 0) {
        *n = sizeof e->thumb;
        return e->thumb;
    }
    return NULL;
}

/* I285p-P4: the `thumbnails` array, its '[' consumed: the last entry's `url` lands in out. 0 on malformed JSON. */
static int read_thumbs(FILE* f, char* out, size_t n) {
    char key[24], url[SEL_EXTRAS_URL_MAX];
    int c, end;

    for (;;) {
        c = sel_json_skip_ws(f);
        if (c == ']') {
            return 1;
        }
        if (c == ',') {
            continue;
        }
        if (c != '{') {
            return 0;
        }
        for (;;) {
            c = sel_json_skip_ws(f);
            if (c == '}') {
                break;
            }
            if (c == ',') {
                continue;
            }
            if (c != '"' || !sel_json_read_string(f, key, sizeof key) || sel_json_skip_ws(f) != ':') {
                return 0;
            }
            c = sel_json_skip_ws(f);
            if (c == '"') {
                if (!sel_json_read_string(f, url, sizeof url)) {
                    return 0;
                }
                if (strcmp(key, "url") == 0) {
                    snprintf(out, n, "%s", url);
                }
                continue;
            }
            end = 0;
            if (c == EOF || !sel_json_skip_value(f, c, &end)) {
                return 0;
            }
            if (end == '}') {
                break;
            }
        }
    }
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
        } else if (c >= '0' && c <= '9' && strcmp(key, "duration") == 0) { /* seconds, maybe fractional: 308.313 */
            uint32_t v = 0;
            int frac = 0;

            for (; c >= '0' && c <= '9'; c = fgetc(f)) {
                v = v * 10u + (uint32_t)(c - '0');
            }
            if (c == '.') {
                c = fgetc(f);
                frac = c >= '5' && c <= '9';
                while (c >= '0' && c <= '9') {
                    c = fgetc(f);
                }
            }
            e->duration = v + (uint32_t)frac;
            if (c != '}' && c != ',') {
                c = sel_json_skip_ws(f);
            }
            if (c == '}') {
                return 1;
            }
            if (c != ',') {
                return 0;
            }
        } else if (c == '[' && strcmp(key, "thumbnails") == 0) {
            if (!read_thumbs(f, e->thumbs, sizeof e->thumbs)) {
                return 0;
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

/* The answer is {"entries":[{..}, ..], ..}: rows go to the sink; returns the row count. */
int ytdlp_read_entries(FILE* f, sel_search_sink* out, const ytdlp_site* site) {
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
                const char* path = e.id;
                char pbuf[256];

                if (site->ext && e.track[0] != '\0') {
                    memcpy(e.title, e.track, sizeof e.title);
                }
                if (site->from_url != NULL && !site->from_url(e.url, e.id, sizeof e.id)) {
                    continue; /* a site whose flat ids are not its paths (Bandcamp, Mixcloud): the path comes from the entry url */
                }
                if (site->entry_path != NULL) {
                    path = site->entry_path(e.webpage_url[0] != '\0' ? e.webpage_url : e.url, pbuf, sizeof pbuf) ? pbuf : NULL;
                } else if (!site->path_ok(e.id)) {
                    path = NULL;
                }
                if (path == NULL || e.title[0] == '\0') {
                    continue; /* a channel or playlist entry: songs only (Q-YT-2) */
                }
                ytdlp_clean(e.title);
                ytdlp_clean(e.uploader);
                if (site->ext && e.artist[0] != '\0') {
                    memcpy(e.uploader, e.artist, sizeof e.uploader);
                }
                if (e.uploader[0] == '\0') {
                    memcpy(e.uploader, e.channel, sizeof e.uploader);
                }
                if (site->tidy != NULL) {
                    site->tidy(e.title, e.uploader);
                }
                rows++;
                ytdlp_clean(e.album);
                /* YT-SEEK-D4F7: every site hands its duration on; without it a YouTube hit played at length 0 and the seek bar was dead.
                 * Only ext sites trust the album field. */
                if (!(out->row_ext != NULL
                          ? out->row_ext(out->ctx, path, e.title, e.uploader, site->format, site->ext ? e.album : "", e.duration)
                          : out->row(out->ctx, path, e.title, e.uploader, site->format))) {
                    return rows;
                }
                if (out->row_art != NULL && strcmp(site->id, "youtube") != 0) { /* a YouTube cover comes from its id (art_scrape yt_thumb) */
                    const char* art = e.thumb[0] != '\0' ? e.thumb : e.thumbs;

                    if (art[0] != '\0') {
                        out->row_art(out->ctx, path, art);
                    }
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

int ytdlp_expand(const sel_host* host, const ytdlp_site* site, const char* url, sel_search_sink* out) {
    FILE* f = ytdlp_open_json(host, site, url);
    int rows;

    if (f == NULL) {
        return -1;
    }
    rows = ytdlp_read_entries(f, out, site);
    return ytdlp_close(f, "playlist", site->id) ? rows : -1;
}

/* I285z3: the spool directory (see ytdlp_play_url); emptied at exit. */
static char g_spool[256];

static void spool_clean(void) {
    DIR* d = opendir(g_spool);
    struct dirent* de;
    char p[320];

    if (d == NULL) {
        return;
    }
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] != '.' && snprintf(p, sizeof p, "%s/%s", g_spool, de->d_name) < (int)sizeof p) {
            unlink(p);
        }
    }
    closedir(d);
    rmdir(g_spool);
}

static void spool_dir_init(void) {
    const char* t = getenv("TMPDIR");

    if (g_spool[0] != '\0') {
        return;
    }
    if (t == NULL || t[0] != '/' || strchr(t, '\'') != NULL || strlen(t) > 200u) {
        t = "/tmp";
    }
    snprintf(g_spool, sizeof g_spool, "%s/selecta-yt-spool-%lu", t, (unsigned long)getuid());
    atexit(spool_clean);
}

/* Spool file names: paths of other sites carry '/' and dots, so the name is a hash of the path. */
static uint64_t fnv1a64(const char* s) {
    uint64_t h = 14695981039346656037ull;

    for (; *s != '\0'; s++) {
        h = (h ^ (unsigned char)*s) * 1099511628211ull;
    }
    return h;
}

/* Play (I285h): googlevideo URLs answer 403 to any client but yt-dlp's own, so Selecta does not fetch the URL: the stream is a
 * `pipe:` source, yt-dlp's stdout (webm/opus, transcoded to FLAC (lossless, no second lossy step) by ffmpeg when present (not under the SELECTA_YTDLP_DIRS test hook) because Selecta has no Opus decoder; no wall-clock alarm: a long song downloads for minutes). The engine's live stream
 * path reads the pipe and kills the child on STOP, cancel or a new OPEN. */
int ytdlp_play_url(const sel_host* host, const ytdlp_site* site, const char* path, char* out, size_t n) {
    char base[256], arg[512], sect[48], ask[1024] = "";
    const char* at;
    const char* info;
    size_t len;
    unsigned long start = 0;

    if (path == NULL) {
        return 0;
    }
    at = strchr(path, '@');
    len = at != NULL ? (size_t)(at - path) : strlen(path);
    if (len >= sizeof base) {
        return 0;
    }
    memcpy(base, path, len);
    base[len] = '\0';
    /* the argument sits in single quotes below: the site's check and the no-quote test keep it inert */
    if (!site->path_ok(base) || !site->play_arg(base, arg, sizeof arg) || strchr(arg, '\'') != NULL) {
        return 0;
    }
    if (at != NULL) { /* I285l: "<path>@<seconds>" restarts the download at that time (a seek) */
        char* end;
        start = strtoul(at + 1, &end, 10);
        if (end == at + 1 || *end != '\0' || start > 86400ul) {
            return 0;
        }
    }
    sect[0] = '\0';
    if (start > 0ul) {
        snprintf(sect, sizeof sect, "--download-sections '*%lu-' ", start);
    }
    /* I285o3: a first play also writes yt-dlp's info JSON next to the spool (ytdlp_extras reads its chapters); a seek reuses it */
    info = start == 0ul ? "--write-info-json -o \"infojson:$H\" " : "";
    YT_ADD(&g_runs, 1u);
    spool_dir_init();
    ytr_start();
    /* y() is the media stream: the warm resolver when its socket answers, else the one-shot yt-dlp with the same arguments. The request is
     * a JSON line built by printf from shell values, so a '"' or '\' in the argument or the spool path (not JSON-escaped) keeps the one-shot.
     * shortcut: nc failing after some bytes (not seen: a dead resolver child closes cleanly) would append a one-shot stream; check bytes if seen. */
    if (strpbrk(arg, "\"\\") == NULL && strpbrk(g_spool, "\"\\") == NULL) {
        int li = login_index(host);

        /* I285p-P6 (sites design section 5): a page URL goes as "url" with its source (checked against the resolver's site table),
         * a YouTube id as "id" */
        if (snprintf(ask, sizeof ask, "printf '{\"op\":\"play\",\"source\":\"%s\",\"%s\":\"%%s\",\"login\":\"%s\",\"start\":%lu,\"info\":\"%%s\"}\\n' '%s' %s | "
                                  "nc -U '%s' 2>/dev/null || ",
                 site->id, strncmp(arg, "https://", 8) == 0 ? "url" : "id", li < 0 ? "none" : g_login_ok[li], start, arg,
                 start == 0ul ? "\"$H\"" : "''", g_ytr_sock) >= (int)sizeof ask) {
            ask[0] = '\0';
        }
    }
    /* I285z3: the FLAC of a whole play is spooled to <dir>/<site>-<hash>.flac (.part while it arrives, renamed only when the pipeline ends
     * cleanly, so a killed pipe leaves no half file). A seek with the finished spool present is `ffmpeg -ss` on that file: no yt-dlp restart,
     * no 10 s resolve. Without ffmpeg (or under the test hook) nothing is spooled and a seek restarts yt-dlp as before. Other songs' files are
     * removed first, except the 6 newest (I285m: a prewarm of the next song runs this while the current song still spools, so the current one
     * must survive; I285o3: a song has two files, <name>.flac and <name>.info.json, and every "$H".* file of this song is kept). */
    return snprintf(out, n, "pipe:" YTDLP_PATH_SETUP "set -o pipefail; S='%s'; H=\"$S/%s-%016llx\"; F=\"$H.flac\"; mkdir -p \"$S\"; "
                            "ls -t \"$S\" | tail -n +7 | while IFS= read -r f; do case \"$S/$f\" in \"$H\".*) ;; *) rm -f \"$S/$f\";; esac; done; "
                            "y() { %syt-dlp --no-warnings --socket-timeout 15 %s-f 'bestaudio[ext=webm]/bestaudio' --no-playlist %s%s-o - '%s' 2>/dev/null; }; "
                            "if [ -z \"${SELECTA_YTDLP_DIRS+x}\" ] && command -v ffmpeg >/dev/null 2>&1; then "
                            "if [ -s \"$F\" ]; then exec ffmpeg -loglevel error -ss %lu -i \"$F\" -c copy -f flac pipe:1; fi; "
                            "y | ffmpeg -loglevel error -i pipe:0 -vn -c:a flac -compression_level 0 -f flac pipe:1%s; "
                            "else y | cat; fi",
                    g_spool, site->id, (unsigned long long)fnv1a64(base), ask, ytdlp_login_flag(host), sect, info, arg, start,
                    start == 0ul ? " | tee \"$F.part\" && mv \"$F.part\" \"$F\"" : "") < (int)n;
}

/* I285o3: a JSON number at `c` as milliseconds (integer part and up to 3 decimals, no floating point for 68k). Returns the first
 * byte after the number with white space skipped. */
static int read_ms(FILE* f, int c, uint32_t* ms) {
    uint32_t v = 0, frac = 0, scale = 1000u;

    for (; c >= '0' && c <= '9'; c = getc(f)) {
        if (v < 4000000u) {
            v = v * 10u + (uint32_t)(c - '0');
        }
    }
    if (c == '.') {
        for (c = getc(f); c >= '0' && c <= '9'; c = getc(f)) {
            if (scale > 1u) {
                scale /= 10u;
                frac += (uint32_t)(c - '0') * scale;
            }
        }
    }
    *ms = v * 1000u + frac;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        c = sel_json_skip_ws(f);
    }
    return c;
}

/* Cuts a UTF-8 sequence the 64-byte title cap split in half. */
static void utf8_trim(char* s) {
    size_t n = strlen(s), i = n, need;

    while (i > 0 && ((unsigned char)s[i - 1] & 0xC0u) == 0x80u) {
        i--;
    }
    if (i == 0 || ((unsigned char)s[i - 1] & 0x80u) == 0) {
        return;
    }
    need = ((unsigned char)s[i - 1] & 0xE0u) == 0xC0u ? 2 : ((unsigned char)s[i - 1] & 0xF0u) == 0xE0u ? 3 : 4;
    if (n - (i - 1) < need) {
        s[i - 1] = '\0';
    }
}

/* One chapter object {"start_time": 314.0, "title": "..", ..}, its '{' consumed. */
static int read_chapter(FILE* f, uint32_t* ms, char* title, size_t tn) {
    char key[24];
    int c, end;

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
            if (!sel_json_read_string(f, strcmp(key, "title") == 0 ? title : NULL, strcmp(key, "title") == 0 ? tn : 0)) {
                return 0;
            }
            continue;
        }
        if (strcmp(key, "start_time") == 0 && c >= '0' && c <= '9') {
            end = read_ms(f, c, ms);
        } else if (c == EOF || !sel_json_skip_value(f, c, &end)) {
            return 0;
        }
        if (end == '}') {
            return 1;
        }
        if (end != ',') {
            return 0;
        }
    }
}

/* I285o3: the "chapters" array of the info JSON the play pipe wrote for `path` (<spool>/<site>-<hash>.info.json). 1 read (no
 * chapters is a read with chapter_count 0), 0 while the file is missing or not complete. */
int ytdlp_extras(const ytdlp_site* site, const char* path, sel_song_extras* out) {
    char base[256], p[400], key[24];
    const char* at;
    size_t len;
    FILE* f;
    int c, end, ok = 0;

    if (path == NULL || out == NULL) {
        return 0;
    }
    at = strchr(path, '@');
    len = at != NULL ? (size_t)(at - path) : strlen(path);
    if (len >= sizeof base) {
        return 0;
    }
    memcpy(base, path, len);
    base[len] = '\0';
    spool_dir_init();
    if (snprintf(p, sizeof p, "%s/%s-%016llx.info.json", g_spool, site->id, (unsigned long long)fnv1a64(base)) >= (int)sizeof p ||
        (f = fopen(p, "rb")) == NULL) {
        return 0;
    }
    out->chapter_count = 0;
    out->title[0] = out->artist[0] = out->cover_url[0] = '\0';
    out->duration_ms = 0;
    if (sel_json_skip_ws(f) == '{') {
        for (;;) {
            c = sel_json_skip_ws(f);
            if (c == ',') {
                continue;
            }
            if (c == '}') {
                ok = 1;
                break;
            }
            if (c != '"' || !sel_json_read_string(f, key, sizeof key) || sel_json_skip_ws(f) != ':') {
                break;
            }
            c = sel_json_skip_ws(f);
            /* the stream carries no tags: title, artist (else uploader, else channel) and length come from here */
            if (c == '"' && (strcmp(key, "title") == 0 || strcmp(key, "artist") == 0 ||
                             ((strcmp(key, "uploader") == 0 || strcmp(key, "channel") == 0) && out->artist[0] == '\0'))) {
                char* dst = key[0] == 't' ? out->title : out->artist;

                if (!sel_json_read_string(f, dst, SEL_EXTRAS_TEXT_MAX)) {
                    break;
                }
                utf8_trim(dst);
                continue;
            }
            if (c == '"' && strcmp(key, "thumbnail") == 0) { /* I285p-P4: the cover of a pasted or first-played song */
                if (!sel_json_read_string(f, out->cover_url, sizeof out->cover_url)) {
                    break;
                }
                continue;
            }
            if (strcmp(key, "duration") == 0 && c >= '0' && c <= '9') {
                end = read_ms(f, c, &out->duration_ms);
                if (end == '}') {
                    ok = 1;
                    break;
                }
                if (end != ',') {
                    break;
                }
                continue;
            }
            if (strcmp(key, "chapters") != 0 || c != '[') {
                if (c == EOF || !sel_json_skip_value(f, c, &end)) {
                    break;
                }
                if (end == '}') {
                    ok = 1;
                    break;
                }
                continue;
            }
            for (;;) { /* the chapters array */
                uint32_t ms = 0;
                char title[SEL_EXTRAS_TITLE_MAX];

                c = sel_json_skip_ws(f);
                if (c == ',') {
                    continue;
                }
                if (c == ']') {
                    ok = 1;
                    break;
                }
                title[0] = '\0';
                if (c != '{' || !read_chapter(f, &ms, title, sizeof title)) {
                    out->chapter_count = 0;
                    break;
                }
                if (out->chapter_count < SEL_EXTRAS_CHAPTERS_MAX) {
                    utf8_trim(title);
                    out->chapters[out->chapter_count].start_ms = ms;
                    memcpy(out->chapters[out->chapter_count].title, title, sizeof title);
                    out->chapter_count++;
                }
            }
            if (c != ']') {
                break;
            }
            ok = 0; /* the closing '}' of the file says the read is complete */
        }
    }
    fclose(f);
    return ok;
}

/* I285p-P8: the host relay client, shared by every yt-dlp source plugin (moved from youtube.c, I285i). The key travels as a query
 * parameter, not a header: the engine's HTTP stream path opens the play URL and sends no custom headers. */
const char* ytdlp_relay_url(const sel_host* host) {
    const char* r = NULL;

    if (host != NULL && host->config_get != NULL) {
        r = host->config_get(host, "sources.ytdlp_relay", "");
        if (r == NULL || r[0] == '\0') {
            r = host->config_get(host, "sources.youtube_relay", ""); /* the pre-P8 key: saved configs keep working */
        }
    }
    if (r != NULL && strncmp(r, "http://", 7) == 0) {
        return r;
    }
    /* I1530e plan C1: no relay of its own, but the Raspberry Pi helper runs one (selecta-ytrelay unit, port 8285,
     * key pi.key). Only when Settings turn Pi sources on; off keeps the no-relay path (shortcut: no /health check
     * here, a Pi that is down fails the stream like a down Mac relay; the plugin has no reach to sel_pi_available). */
    if (host != NULL && host->config_get != NULL) {
        static char pi_relay[96];
        const char* on = host->config_get(host, "pi.sources", "off");
        const char* addr = host->config_get(host, "pi.address", "");

        if (on != NULL && strcmp(on, "on") == 0 && addr != NULL && addr[0] != '\0' && strchr(addr, '/') == NULL &&
            snprintf(pi_relay, sizeof pi_relay, "http://%s:8285", addr) < (int)sizeof pi_relay) {
            return pi_relay;
        }
    }
    return NULL;
}

/* The relay key: sources.youtube_relay_key, or pi.key when the relay is the Pi helper's (I1530e). */
static const char* relay_key(const sel_host* host, const char* relay) {
    const char* k = host->config_get(host, "sources.youtube_relay_key", "");
    const char* own = host->config_get(host, "sources.ytdlp_relay", "");
    const char* old = host->config_get(host, "sources.youtube_relay", "");
    int is_pi = (own == NULL || strcmp(own, relay) != 0) && (old == NULL || strcmp(old, relay) != 0);

    return is_pi ? host->config_get(host, "pi.key", "") : k;
}

/* Percent-encodes `s` into `out` (unreserved characters kept); 1 when it fits. */
static int relay_pct(const char* s, char* out, size_t n) {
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

/* "<relay>/s/<source>/<what>?key=<key>": the start of every relay URL. 1 when it fits. */
static int relay_base(const sel_host* host, const char* relay, const char* source, const char* what, char* out, size_t n) {
    char k[200];

    return relay_pct(relay_key(host, relay), k, sizeof k) &&
           snprintf(out, n, "%s/s/%s/%s?key=%s", relay, source, what, k) < (int)n;
}

int ytdlp_relay_play_url(const sel_host* host, const char* relay, const char* source, const char* path, char* out, size_t n) {
    char p[600], what[700];
    const char* at = path != NULL ? strrchr(path, '@') : NULL;
    unsigned long start = 0;
    size_t o, len;

    if (path == NULL || path[0] == '\0' || host == NULL || relay == NULL) {
        return 0;
    }
    if (at != NULL) { /* I285l: "<path>@<seconds>" restarts the download at that time (a seek) */
        char* end;
        start = strtoul(at + 1, &end, 10);
        if (end == at + 1 || *end != '\0' || start > 86400ul) {
            at = NULL; /* an '@' inside the path itself, not a seek */
            start = 0;
        }
    }
    len = at != NULL ? (size_t)(at - path) : strlen(path);
    if (len == 0 || len >= sizeof p) {
        return 0;
    }
    memcpy(p, path, len);
    p[len] = '\0';
    if (!relay_pct(p, what, sizeof what - 5u)) {
        return 0;
    }
    strcat(what, ".mp3");
    if (!relay_base(host, relay, source, what, out, n)) {
        return 0;
    }
    o = strlen(out);
    return start == 0ul || snprintf(out + o, n - o, "&start=%lu", start) < (int)(n - o);
}

/* Search = GET <relay>/s/<source>/search?key=<k>&q=<query>; the relay answers one hit per line,
 * "path TAB title TAB artist TAB format TAB album TAB seconds". The file sits in the source's cache dir. */
int ytdlp_relay_search(const sel_host* host, const char* source, const char* query, sel_search_sink* out) {
    const char* relay = ytdlp_relay_url(host);
    const sel_net* net = host != NULL && host->net != NULL ? host->net(host) : NULL;
    const sel_catalogue* cat = host != NULL && host->catalogue != NULL ? host->catalogue(host) : NULL;
    char url[1400], q[800], path[600], line[1200], *fld[6];
    uint32_t rq = 0;
    unsigned long got = 0;
    int rows = 0, i;
    FILE* f;

    if (relay == NULL || net == NULL || cat == NULL || query == NULL || out == NULL || !relay_pct(query, q, sizeof q) ||
        !relay_base(host, relay, source, "search", url, sizeof url) || strlen(url) + strlen(q) + 4u > sizeof url ||
        !cat->cache_dir(host, source, path, sizeof path - 16u)) {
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
