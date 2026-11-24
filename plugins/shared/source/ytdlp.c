/* Shared yt-dlp runner (I285p-P1, design 2026-11-24-i285p-ytdlp-sites section 2.2); moved out of youtube.c unchanged except
 * that the site row supplies the id check, the format label, the title tidy and yt-dlp's play argument. */
#include "source/ytdlp.h"
#include "source/json_scan.h"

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
const char* ytdlp_login_flag(const sel_host* host) {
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

/* stderr is dropped: the exit status carries the failure. */
FILE* ytdlp_open(const sel_host* host, const char* flags, const char* arg) {
    char cmd[2048];

    /* t() ends a hung helper after HELPER_SECONDS (SIGALRM, so pclose reports a failure) */
    snprintf(cmd, sizeof cmd,
             YTDLP_PATH_SETUP "t() { if command -v perl >/dev/null 2>&1; then perl -e 'alarm shift; exec @ARGV' "
             HELPER_SECONDS " \"$@\"; else \"$@\"; fi; }; t yt-dlp --no-warnings --socket-timeout 15 %s%s ",
             ytdlp_login_flag(host), flags);
    if (!ytdlp_quote(cmd, sizeof cmd, arg) || strlen(cmd) + 12u > sizeof cmd) {
        return NULL;
    }
    strcat(cmd, " 2>/dev/null");
    YT_ADD(&g_runs, 1u);
    return popen(cmd, "r");
}

int ytdlp_close(FILE* f, const char* what, const char* tag) {
    int st = pclose(f);

    if (st != 0) {
        int missing = st == 127 << 8;

        YT_STORE(&g_state, missing ? "missing" : "failed");
        fprintf(stderr, "%s: yt-dlp %s failed (%s)\n", tag, what, missing ? "yt-dlp not found: install it, e.g. brew install yt-dlp" : "see yt-dlp");
        return 0;
    }
    YT_STORE(&g_state, "ok");
    return 1;
}

/* I285z2b: yt-dlp's first run in a process costs seconds (Python import, extractor load, JS player fetch), paid inside the click path.
 * One background `--simulate` at the first search warms the disk cache and the player cache. Skipped under the test hook. */
void ytdlp_warm_once(void) {
    static int done;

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
                if (!site->path_ok(e.id) || e.title[0] == '\0') {
                    continue; /* a channel or playlist entry: songs only (Q-YT-2) */
                }
                ytdlp_clean(e.title);
                ytdlp_clean(e.uploader);
                if (e.uploader[0] == '\0') {
                    memcpy(e.uploader, e.channel, sizeof e.uploader);
                }
                if (site->tidy != NULL) {
                    site->tidy(e.title, e.uploader);
                }
                rows++;
                if (!out->row(out->ctx, e.id, e.title, e.uploader, site->format)) {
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

int ytdlp_expand(const sel_host* host, const ytdlp_site* site, const char* url, sel_search_sink* out) {
    FILE* f = ytdlp_open(host, "--dump-single-json --flat-playlist", url);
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
    char base[256], arg[512], sect[48];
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
    /* I285z3: the FLAC of a whole play is spooled to <dir>/<site>-<hash>.flac (.part while it arrives, renamed only when the pipeline ends
     * cleanly, so a killed pipe leaves no half file). A seek with the finished spool present is `ffmpeg -ss` on that file: no yt-dlp restart,
     * no 10 s resolve. Without ffmpeg (or under the test hook) nothing is spooled and a seek restarts yt-dlp as before. Other songs' files are
     * removed first, except the 6 newest (I285m: a prewarm of the next song runs this while the current song still spools, so the current one
     * must survive; I285o3: a song has two files, <name>.flac and <name>.info.json, and every "$H".* file of this song is kept). */
    return snprintf(out, n, "pipe:" YTDLP_PATH_SETUP "set -o pipefail; S='%s'; H=\"$S/%s-%016llx\"; F=\"$H.flac\"; mkdir -p \"$S\"; "
                            "ls -t \"$S\" | tail -n +7 | while IFS= read -r f; do case \"$S/$f\" in \"$H\".*) ;; *) rm -f \"$S/$f\";; esac; done; "
                            "if [ -z \"${SELECTA_YTDLP_DIRS+x}\" ] && command -v ffmpeg >/dev/null 2>&1; then "
                            "if [ -s \"$F\" ]; then exec ffmpeg -loglevel error -ss %lu -i \"$F\" -c copy -f flac pipe:1; fi; "
                            "yt-dlp --no-warnings --socket-timeout 15 %s-f 'bestaudio[ext=webm]/bestaudio' --no-playlist %s%s-o - '%s' 2>/dev/null | "
                            "ffmpeg -loglevel error -i pipe:0 -vn -c:a flac -compression_level 0 -f flac pipe:1%s; "
                            "else yt-dlp --no-warnings --socket-timeout 15 %s-f 'bestaudio[ext=webm]/bestaudio' --no-playlist %s%s-o - '%s' 2>/dev/null | cat; fi",
                    g_spool, site->id, (unsigned long long)fnv1a64(base), start, ytdlp_login_flag(host), sect, info, arg,
                    start == 0ul ? " | tee \"$F.part\" && mv \"$F.part\" \"$F\"" : "", ytdlp_login_flag(host), sect, info, arg) < (int)n;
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
            for (;;) { /* the chapters array; the rest of the file is not needed */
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
            break;
        }
    }
    fclose(f);
    return ok;
}
