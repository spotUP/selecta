/* The `catrave` source descriptor (row I285r): the DJ mix index of https://thecatrave.com/selector, one public JSON file
 * (selector-data.min.json: robots.txt allows it, no terms found 2026-11-24). Shape:
 *   {"b":[channel names],"g":[genre names],"s":[[youtubeId, artist, channelIdx, year, seconds, views, likes (-1 none), [genreIdx...]]]}
 * The data is fetched live and kept as ONE cache file (re-fetched when older than a day, the old copy is used when the
 * fetch fails); it is never committed, bundled or mirrored. The parser fails soft: a body of another shape yields no rows
 * and one log line. A row is `<youtube id>` with artist, channel (album), year and duration; its label is
 * "artist, channel year" (the data has no titles). Playing it (SEL_SOURCE_STREAMS) resolves to the key "youtube:<id>",
 * which the engine hands to the YouTube source's own play path (src/library/source.c, sel_source_stream_url).
 *
 * Browse: a sync keeps every set, or only those matching `?q=<text>` (channel, artist, genre or year); the library
 * then browses them by artist, channel (album) and year. SOURCE_SEARCH matches the same text against the cached data
 * without a sync; the text `random` (or an empty one) returns 25 random sets. SELECTA_CATRAVE_BASE replaces the site. */
#include <selecta/catalogue.h>
#include <selecta/host.h>
#include <selecta/net.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/descriptor.h"
#include "source/json_scan.h"
#include "source/sync_stat.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define DEFAULT_BASE "https://thecatrave.com"
#define DATA_NAME "selector-data.min.json"
#define MAX_AGE_S (24 * 3600)
#define NAME_MAX_B 96u
#define MAX_NAMES 8192u
#define MAX_HITS 100u
#define RANDOM_HITS 25u
#define FORMAT "Cat Rave"

static const sel_tag g_tags[] = {
    {SEL_TAG_END, 0},
};

typedef struct set {
    char id[16];
    char artist[NAME_MAX_B];
    long channel, year, seconds;
    long genre[8];
    unsigned genres;
} set;

typedef struct names {
    char (*v)[NAME_MAX_B];
    unsigned n;
} names;

/* Receives each parsed set; 0 stops the walk. */
typedef int (*set_fn)(void* ctx, const set* s);

static const char* api_base(void) {
    const char* env = getenv("SELECTA_CATRAVE_BASE");

    return env != NULL && env[0] != '\0' ? env : DEFAULT_BASE;
}

/* A number whose first byte `c` is read; *end gets the delimiter. 0 on a non-number. */
static int read_long(FILE* f, int c, long* out, int* end) {
    int neg = 0, any = 0;
    long v = 0;

    if (c == '-') {
        neg = 1;
        c = fgetc(f);
    }
    for (; c >= '0' && c <= '9'; c = fgetc(f)) {
        v = v * 10 + (c - '0');
        any = 1;
        if (v > 100000000L) { /* long is 32 bit on the Amiga: v * 10 must not overflow */
            return 0;
        }
    }
    if (c == '.') { /* a fraction: skip it */
        while ((c = fgetc(f)) >= '0' && c <= '9') {
        }
    }
    while (c != EOF && isspace(c)) {
        c = fgetc(f);
    }
    *out = neg ? -v : v;
    *end = c;
    return any && c != EOF;
}

/* A `[` consumed: the strings of the array go to `nm` (up to MAX_NAMES, longer ones cut). */
static int read_names(FILE* f, names* nm) {
    int c;

    while ((c = sel_json_skip_ws(f)) != ']') {
        if (c == ',') {
            continue;
        }
        if (c != '"' || nm->n >= MAX_NAMES || !sel_json_read_string(f, nm->v[nm->n], NAME_MAX_B)) {
            return 0;
        }
        nm->n++;
    }
    return 1;
}

/* One set row, its `[` consumed. */
static int read_set(FILE* f, set* s) {
    long ignore;
    int c, end = 0;

    memset(s, 0, sizeof *s);
    if (sel_json_skip_ws(f) != '"' || !sel_json_read_string(f, s->id, sizeof s->id) || sel_json_skip_ws(f) != ',' ||
        sel_json_skip_ws(f) != '"' || !sel_json_read_string(f, s->artist, sizeof s->artist) || sel_json_skip_ws(f) != ',') {
        return 0;
    }
    if (!read_long(f, sel_json_skip_ws(f), &s->channel, &end) || end != ',' || !read_long(f, sel_json_skip_ws(f), &s->year, &end) ||
        end != ',' || !read_long(f, sel_json_skip_ws(f), &s->seconds, &end) || end != ',' ||
        !read_long(f, sel_json_skip_ws(f), &ignore, &end) || end != ',' || !read_long(f, sel_json_skip_ws(f), &ignore, &end)) {
        return 0;
    }
    if (end == ']') { /* I1555: a set with no genre list (seven fields; set 4462 of the live file) */
        return 1;
    }
    if (end != ',' || sel_json_skip_ws(f) != '[') {
        return 0;
    }
    while ((c = sel_json_skip_ws(f)) != ']') {
        long g;

        if (c == ',') {
            continue;
        }
        if (!read_long(f, c, &g, &end)) {
            return 0;
        }
        if (s->genres < sizeof s->genre / sizeof s->genre[0]) {
            s->genre[s->genres++] = g;
        }
        if (end == ']') {
            break;
        }
    }
    return sel_json_skip_ws(f) == ']';
}

/* Walks the file in two passes (b and g first, then s) so key order does not matter. 0 on a malformed file. */
static int walk(FILE* f, names* ch, names* ge, set_fn fn, void* ctx) {
    int pass;

    for (pass = 0; pass < 2; pass++) {
        rewind(f);
        if (sel_json_skip_ws(f) != '{') {
            return 0;
        }
        for (;;) {
            char key[8];
            int c, end = 0;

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
            if (pass == 0 && (strcmp(key, "b") == 0 || strcmp(key, "g") == 0) && c == '[') {
                if (!read_names(f, strcmp(key, "b") == 0 ? ch : ge)) {
                    return 0;
                }
            } else if (pass == 1 && strcmp(key, "s") == 0 && c == '[') {
                set s;

                while ((c = sel_json_skip_ws(f)) != ']') {
                    if (c == ',') {
                        continue;
                    }
                    if (c != '[' || !read_set(f, &s)) {
                        return 0;
                    }
                    if (!fn(ctx, &s)) {
                        return 1;
                    }
                }
            } else if (!sel_json_skip_value(f, c, &end)) { /* any other value, or the other pass's array */
                return 0;
            } else if (end == '}') {
                break;
            }
        }
    }
    return 1;
}

/* The cached data file, fetched when missing or old; a failed fetch keeps the old copy. 1 when `path` is usable. */
static int fetch_data(const sel_host* host, char* path, size_t n, uint32_t* requests, uint32_t* bytes) {
    const sel_net* net = host->net != NULL ? host->net(host) : NULL;
    const sel_catalogue* cat = host->catalogue != NULL ? host->catalogue(host) : NULL;
    char dir[900], url[1000], tmp[1000];
    struct stat sb;
    uint32_t rq = 0;
    unsigned long got = 0;
    int have;

    if (net == NULL || cat == NULL || !cat->cache_dir(host, "catrave", dir, sizeof dir)) {
        return 0;
    }
    snprintf(path, n, "%s/" DATA_NAME, dir);
    have = stat(path, &sb) == 0 && sb.st_size > 0;
    if (have && time(NULL) - sb.st_mtime < MAX_AGE_S) {
        return 1;
    }
    snprintf(url, sizeof url, "%s/" DATA_NAME, api_base());
    snprintf(tmp, sizeof tmp, "%s.part", path);
    if (net->get_file(host, url, tmp, &rq, &got) == 200 && rename(tmp, path) == 0) {
        have = 1;
        *bytes += (uint32_t)got;
    } else {
        remove(tmp);
    }
    *requests += rq;
    return have;
}

static void log_bad(const sel_host* host, const char* why) {
    if (host->log != NULL) {
        host->log(host, SEL_LOG_WARN, why);
    }
}

typedef struct run {
    const sel_host* host;
    const sel_catalogue* cat;
    const sel_search_sink* sink;
    names ch, ge;
    char needle[64];
    unsigned random; /* search `random`: keep RANDOM_HITS by reservoir sampling */
    set pick[RANDOM_HITS];
    uint32_t seen, rows, skipped;
} run;

static const char* name_of(const names* nm, long i) {
    return i >= 0 && (unsigned long)i < nm->n ? nm->v[i] : "";
}

/* "artist, channel year" */
static void label_of(const run* r, const set* s, char* out, size_t n) {
    char year[16] = "";

    if (s->year > 0) {
        snprintf(year, sizeof year, " %ld", s->year);
    }
    snprintf(out, n, "%s, %s%s", s->artist, name_of(&r->ch, s->channel), year);
}

static int contains_ci(const char* hay, const char* needle) {
    size_t i, j, nl = strlen(needle);

    for (i = 0; hay[i] != '\0'; i++) {
        for (j = 0; j < nl && hay[i + j] != '\0' && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j]); j++) {
        }
        if (j == nl) {
            return 1;
        }
    }
    return nl == 0;
}

static int matches(const run* r, const set* s) {
    char label[3 * NAME_MAX_B];
    unsigned g;

    if (r->needle[0] == '\0') {
        return 1;
    }
    label_of(r, s, label, sizeof label);
    if (contains_ci(label, r->needle)) {
        return 1;
    }
    for (g = 0; g < s->genres; g++) {
        if (contains_ci(name_of(&r->ge, s->genre[g]), r->needle)) {
            return 1;
        }
    }
    return 0;
}

static int id_ok(const char* id) {
    size_t i, n = strlen(id);

    for (i = 0; i < n; i++) {
        if (!isalnum((unsigned char)id[i]) && id[i] != '_' && id[i] != '-') {
            return 0;
        }
    }
    return n == 11u;
}

static void emit(run* r, const set* s) {
    char label[3 * NAME_MAX_B];

    label_of(r, s, label, sizeof label);
    if (r->sink != NULL) {
        r->rows++;
        r->sink->row(r->sink->ctx, s->id, label, s->artist, FORMAT);
    } else {
        sel_catalogue_song song;

        memset(&song, 0, sizeof song);
        song.path = s->id;
        song.format = FORMAT;
        song.artist = s->artist;
        song.album = name_of(&r->ch, s->channel);
        song.name = label;
        song.md5 = "";
        song.duration_ms = s->seconds > 0 && s->seconds < 2000000 ? (int32_t)(s->seconds * 1000L) : 0;
        song.year = s->year > 0 && s->year < 3000 ? (int32_t)s->year : 0;
        if (r->cat->song(r->host, &song)) {
            r->rows++;
        } else {
            r->skipped++;
        }
    }
}

static int on_set(void* ctx, const set* s) {
    run* r = ctx;

    if (!id_ok(s->id) || s->artist[0] == '\0') {
        r->skipped++;
        return 1;
    }
    if (!matches(r, s)) {
        return 1;
    }
    if (r->random > 0) {
        uint32_t k = r->seen++ < RANDOM_HITS ? r->seen - 1u : (uint32_t)rand() % r->seen;

        if (k < RANDOM_HITS) {
            r->pick[k] = *s;
        }
        return 1;
    }
    emit(r, s);
    return r->sink == NULL || r->rows < MAX_HITS;
}

static int run_open(run* r, const sel_host* host, FILE** f, uint32_t* requests, uint32_t* bytes) {
    char path[1000];

    memset(r, 0, sizeof *r);
    r->host = host;
    r->cat = host->catalogue != NULL ? host->catalogue(host) : NULL;
    r->ch.v = calloc(MAX_NAMES, NAME_MAX_B);
    r->ge.v = calloc(MAX_NAMES, NAME_MAX_B);
    if (r->cat == NULL || r->ch.v == NULL || r->ge.v == NULL || !fetch_data(host, path, sizeof path, requests, bytes) ||
        (*f = fopen(path, "rb")) == NULL) {
        free(r->ch.v);
        free(r->ge.v);
        return 0;
    }
    return 1;
}

static void run_close(run* r, FILE* f) {
    fclose(f);
    free(r->ch.v);
    free(r->ge.v);
}

static int cv_sync(const sel_host* host, const char* arg, int64_t now, sel_tag* stats, uint32_t cap) {
    run* r = calloc(1, sizeof *r);
    uint32_t requests = 0, bytes = 0;
    const char* q = arg != NULL ? strstr(arg, "?q=") : NULL;
    FILE* f = NULL;
    int ok = 0;

    (void)now;
    if (r == NULL || !run_open(r, host, &f, &requests, &bytes)) {
        free(r);
        return 0;
    }
    if (q != NULL) {
        snprintf(r->needle, sizeof r->needle, "%s", q + 3);
    }
    if (r->cat->begin(host, "catrave")) {
        ok = walk(f, &r->ch, &r->ge, on_set, r) && r->rows > 0;
        if (ok) {
            ok = r->cat->commit(host);
        } else {
            log_bad(host, "catrave: selector data has an unexpected shape or no matching sets; nothing synced");
            r->cat->abort(host);
        }
    }
    sel_sync_stat(stats, cap, SEL_SYNC_LISTING_ROWS, r->rows);
    sel_sync_stat(stats, cap, SEL_SYNC_SKIPPED_ROWS, r->skipped);
    sel_sync_stat(stats, cap, SEL_SYNC_NET_BYTES, bytes);
    sel_sync_stat(stats, cap, SEL_SYNC_NET_REQUESTS, requests);
    run_close(r, f);
    free(r);
    return ok;
}

static int cv_search(const sel_host* host, const char* query, sel_search_sink* out) {
    run* r = calloc(1, sizeof *r);
    uint32_t requests = 0, bytes = 0;
    FILE* f = NULL;
    int rows;

    if (r == NULL || query == NULL || out == NULL || !run_open(r, host, &f, &requests, &bytes)) {
        free(r);
        return -1;
    }
    r->sink = out;
    if (strcmp(query, "random") != 0 && query[0] != '\0') {
        snprintf(r->needle, sizeof r->needle, "%s", query);
    } else {
        r->random = 1;
        srand((unsigned)time(NULL));
    }
    if (walk(f, &r->ch, &r->ge, on_set, r)) {
        unsigned i;

        for (i = 0; r->random > 0 && i < r->seen && i < RANDOM_HITS; i++) {
            emit(r, &r->pick[i]);
        }
        rows = (int)r->rows;
    } else {
        log_bad(host, "catrave: selector data has an unexpected shape; empty result");
        rows = 0;
    }
    run_close(r, f);
    free(r);
    return rows;
}

/* The key the engine plays next: the YouTube source's own play path (sel_source_stream_url follows a "<source>:<path>" answer). */
static int cv_play_url(const sel_host* host, const char* path, char* out, size_t n) {
    (void)host;
    return path != NULL && id_ok(path) && snprintf(out, n, "youtube:%s", path) < (int)n;
}

static int cv_url(const char* path, char* out, size_t n) {
    return path != NULL && id_ok(path) && snprintf(out, n, "https://www.youtube.com/watch?v=%s", path) < (int)n;
}

static int cv_parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    static const char fmt[] = FORMAT;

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

static const sel_source g_catrave = {
    "catrave", "Cat Rave", "https://thecatrave.com/selector",
    "DJ mix index of thecatrave.com: browse by channel, artist, genre or year, or pick a random mix. Plays through YouTube (needs yt-dlp).",
    g_tags, cv_parse, NULL, cv_url, NULL, NULL, NULL, cv_sync,
    SEL_SOURCE_REMOTE | SEL_SOURCE_SYNCS | SEL_SOURCE_STREAMS,
    "https://thecatrave.com/selector", cv_play_url,
    cv_search, NULL, NULL, NULL, NULL,
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor("catrave", &g_catrave);
}
