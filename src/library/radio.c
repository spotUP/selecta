/* RADIO steering (design doc: queue "radio mode appends from a seed query"; plan 2026-10-25-m3-library.md,
 * Phase 8, I186, D-M3-10). The next song is drawn from two existing queries, never from a new SQL path:
 *   - sel_library_similar(seed): rows with a genre match, or a rating of 4 or more, are candidates;
 *   - sel_library_also_by(seed): the seed composer's other songs are candidates.
 * Weights steer the draw: a genre match and a composer match add 1 each, a rating of 4 or 5 adds 1 or 2 on
 * top of the base 1. Skip-flagged songs (sel_library_flag_skipped, I171) are never candidates. The caller
 * supplies the draw (the engine steps sel_xorshift32), so one seed gives one sequence. Two passes over the same queries
 * (total weight, then the pick) keep the function free of any candidate array. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "db.h"
#include "db_internal.h"
#include "source.h"
#include "stream_open.h"

#define SEL_RADIO_MIN_RATING 4

typedef struct radio_pass {
    sel_library* lib;
    const char* avoid; /* queue path of the previous pick, left out unless nothing else is left */
    uint32_t total;    /* pass 1: sum of the weights */
    uint32_t target;   /* pass 2: weight offset of the pick */
    char* out;         /* pass 2: queue path of the pick */
    size_t cap;
    int picked;
} radio_pass;

/* The form the queue holds for a library key: the plain path of a local song, the key of any other. */
static void queue_form(const char* key, char* out, size_t cap) {
    char src[32], path[512];

    if (sel_song_key_split(key, src, sizeof src, path, sizeof path) && strcmp(src, "local") == 0) {
        snprintf(out, cap, "%s", path);
    } else {
        snprintf(out, cap, "%s", key);
    }
}

/* Weight of one candidate, 0 when it is excluded (skip flag, or the avoided previous pick). */
static uint32_t admit(radio_pass* p, const char* key, uint32_t weight, char* form, size_t cap) {
    queue_form(key, form, cap);
    if (weight == 0 || (p->avoid != NULL && strcmp(p->avoid, form) == 0)) return 0;
    if (sel_library_flag_skipped(p->lib, key) || sel_library_key_source_off(p->lib, key) ||
        sel_library_key_hidden_duplicate(p->lib, key)) return 0;
    return weight;
}

static void take(radio_pass* p, const char* key, uint32_t weight) {
    char form[512];

    weight = admit(p, key, weight, form, sizeof form);
    if (weight == 0) return;
    if (p->out == NULL) {
        p->total += weight;
    } else if (!p->picked) {
        if (p->target < weight) {
            snprintf(p->out, p->cap, "%s", form);
            p->picked = 1;
        } else {
            p->target -= weight;
        }
    }
}

static void on_similar(void* ctx, const char* key, const char* name, const char* genre, int rating, int match) {
    uint32_t w = 0;

    (void)name;
    (void)genre;
    if (match || rating >= SEL_RADIO_MIN_RATING) {
        w = 1u + (match ? 1u : 0u) + (rating >= SEL_RADIO_MIN_RATING ? (uint32_t)(rating - SEL_RADIO_MIN_RATING + 1) : 0u);
    }
    take((radio_pass*)ctx, key, w);
}

static void on_composer(void* ctx, const char* key, const char* name, const char* display) {
    (void)name;
    (void)display;
    take((radio_pass*)ctx, key, 2u);
}

static int run_pass(radio_pass* p, const char* seed) {
    int a = sel_library_similar(p->lib, seed, on_similar, p);
    int b = sel_library_also_by(p->lib, seed, on_composer, p);

    return a > 0 || b > 0;
}

int sel_library_radio_next(sel_library* lib, const char* seed, uint32_t draw, const char* avoid, char* out, size_t cap) {
    radio_pass p;
    char use[SEL_SONG_KEY_MAX];
    int attempt;

    if (lib == NULL || seed == NULL || out == NULL || cap < 2u || !sel_song_key_of(seed, use, sizeof use)) return 0;
    sel_library_test_slow("SELECTA_LIB_RADIO_SLOW_MS"); /* I906g test knob: a radio draw on a busy worker */
    for (attempt = 0; attempt < 2; attempt++) {
        memset(&p, 0, sizeof p);
        p.lib = lib;
        p.avoid = attempt == 0 ? avoid : NULL;
        run_pass(&p, use);
        if (p.total > 0) break;
    }
    if (p.total == 0) return 0;
    p.target = draw % p.total;
    p.out = out;
    p.cap = cap;
    run_pass(&p, use);
    return p.picked;
}

/* I1397: the station table behind every UI's Radios list (Johan 2026-11-15: Modules.pl Radio first). The Modules.pl
 * station used to be a button on that source's page (plan 2026-10-26-online-sources 5.2); it lives here now. */
static const sel_radio_station radio_stations[] = {
    {"Modules.pl Radio", "http://radio.modules.pl:8500/listen.pls", "modulespl"}, /* 8C4F: also Modules.pl > Radio (Johan 2026-12-05 "Both places") */
};

const sel_radio_station* sel_radio_stations(uint32_t* count) {
    if (count != NULL) *count = (uint32_t)(sizeof radio_stations / sizeof radio_stations[0]);
    return radio_stations;
}

/* RADIO-UNDER-SOURCE-8C4F: Play Random on Modules.pl > Radio plays one of the source's stations, picked by `draw`; NULL when
 * the source owns none. Without it DRILL_RADIO asked the songs table for kind "radio", found nothing and the click did nothing. */
int sel_radio_station_in(const sel_radio_station* st, const char* source) {
    return st != NULL && source != NULL &&
           (strcmp(source, "radiobrowser") == 0 || (st->source != NULL && strcmp(st->source, source) == 0));
}

const char* sel_radio_station_pick(const char* source, uint32_t draw) {
    uint32_t i, n = 0u;
    const uint32_t all = (uint32_t)(sizeof radio_stations / sizeof radio_stations[0]);

    if (source == NULL) return NULL;
    for (i = 0u; i < all; i++) n += (uint32_t)sel_radio_station_in(&radio_stations[i], source);
    if (n == 0u) return NULL;
    draw %= n;
    for (i = 0u; i < all; i++) {
        if (!sel_radio_station_in(&radio_stations[i], source)) continue;
        if (draw-- == 0u) return radio_stations[i].url;
    }
    return NULL;
}

/* RADIOLIST-D4F7: the row title of a stream URL that has no songs row (song_briefs): the station name of the table, else the
 * URL's host. Without it every UI fell back to the URL's file name, so Radios and Streams both read "listen.pls". */
int sel_radio_stream_title(const char* url, char* out, size_t cap) {
    const char *h, *e;
    uint32_t i;

    if (url == NULL || out == NULL || cap == 0u) return 0;
    for (i = 0; i < sizeof radio_stations / sizeof radio_stations[0]; i++) {
        if (strcmp(url, radio_stations[i].url) == 0) return snprintf(out, cap, "%s", radio_stations[i].name) > 0;
    }
    if (!sel_stream_is_url(url) || (h = strstr(url, "://")) == NULL) return 0;
    h += 3;
    for (e = h; *e != '\0' && *e != ':' && *e != '/' && *e != '?'; e++) {}
    if (e == h) return 0;
    return snprintf(out, cap, "%.*s", (int)(e - h), h) > 0;
}

/* The Radios list is an ordinary saved playlist, so Your Library on the desktop, text and MUI UIs lists it and plays its
 * rows through PLAYLIST_PLAY and the one stream path, as the Streams playlist (STREAM_ADD). It is made once: a station the
 * user removed stays removed. shortcut: a station added to the table later does not reach an existing Radios list; add a
 * per-station "seeded" mark when the table grows past its first entry. */
int sel_library_radios_seed(sel_library* lib) {
    char keys[1024];
    size_t o = 0;
    uint32_t id = 0, i;
    int named;

    if (lib == NULL) return SEL_FOLDER_OK;
    named = sel_library_playlist_named(lib, "Radios", &id);
    if (named != 0) return named < 0 ? -1 : SEL_FOLDER_OK;
    for (i = 0; i < sizeof radio_stations / sizeof radio_stations[0]; i++) {
        int w = snprintf(keys + o, sizeof keys - o, "%s%s", i > 0 ? "\n" : "", radio_stations[i].url);
        if (w < 0 || (size_t)w >= sizeof keys - o) break; /* the table is far below the buffer; never a cut URL */
        o += (size_t)w;
    }
    keys[o] = '\0';
    return sel_library_playlist_add(lib, "Radios", 0u, keys, &id);
}
