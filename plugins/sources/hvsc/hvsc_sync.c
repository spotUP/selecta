/* See hvsc_sync.h. No float, no allocation after the start (blocks from the host). */
#include "hvsc_sync.h"

#include "source/sync_text.h"

#include <selecta/catalogue.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_BYTES 2400u
#define PATH_BYTES 512u
#define LEN_BATCH 32u
#define LEN_TEXT 1800u
#define STIL_BATCH 16u
#define STIL_STICKERS 24u
#define STIL_NAME 24u
#define STIL_POOL 2048u

typedef struct scan_text {
    char path[PATH_BYTES];
    char scratch[256];
} scan_text;

typedef struct len_item {
    char path[PATH_BYTES];
    char md5[40];
    char lengths[LEN_TEXT];
    char count[8];
    sel_catalogue_sticker st[2];
} len_item;

typedef struct stil_item {
    char path[PATH_BYTES];
    char names[STIL_STICKERS][STIL_NAME];
    char pool[STIL_POOL];
    uint32_t value_at[STIL_STICKERS];
    sel_catalogue_sticker st[STIL_STICKERS];
    uint32_t pool_used;
    uint32_t n;
} stil_item;

typedef struct sync_state {
    const sel_host* host;
    const sel_catalogue* cat;
    sel_hvsc_sync_stats* st;
    scan_text* text;
    len_item* lens;
    stil_item* stils;
    sel_catalogue_note* notes;
    uint32_t item_n;
    int failed;
} sync_state;

int32_t sel_hvsc_parse_time_ms(const char* t) {
    int64_t min = 0, sec = 0, ms = 0;
    int digits = 0;

    if (t == NULL || t[0] < '0' || t[0] > '9') {
        return -1;
    }
    for (; *t >= '0' && *t <= '9'; t++) {
        min = min * 10 + (*t - '0');
        if (min > 35000) {
            return -1;
        }
    }
    if (*t++ != ':' || t[0] < '0' || t[0] > '9') {
        return -1;
    }
    for (; *t >= '0' && *t <= '9'; t++) {
        sec = sec * 10 + (*t - '0');
        if (sec > 99999) {
            return -1;
        }
    }
    if (*t == '.') {
        t++;
        for (; *t >= '0' && *t <= '9'; t++) {
            if (digits < 3) {
                ms = ms * 10 + (*t - '0');
                digits++;
            }
        }
    }
    for (; digits < 3; digits++) {
        ms *= 10;
    }
    return (int32_t)((min * 60 + sec) * 1000 + ms);
}

/* Strips leading '/' and an optional "C64Music/" root so every path is relative to the HVSC root. */
static const char* rel_path(const char* p) {
    while (*p == '/') {
        p++;
    }
    if (strncmp(p, "C64Music/", 9) == 0) {
        p += 9;
    }
    return p;
}

static int queue_row(sync_state* s, const char* rel, const char* author, const char* released) {
    scan_text* t = s->text;
    sel_catalogue_song song;
    sel_tag tags[4];
    uint32_t i;

    if (strlen(rel) >= sizeof t->path) {
        return 0;
    }
    memcpy(t->path, rel, strlen(rel) + 1u);
    if (!sel_hvsc_parse(t->path, t->scratch, sizeof t->scratch, tags)) {
        return 0;
    }
    memset(&song, 0, sizeof song);
    song.path = t->path;
    song.format = song.artist = song.name = song.md5 = song.album = "";
    for (i = 0; tags[i].tag != SEL_TAG_END; i++) {
        if (tags[i].tag == SEL_SRC_FORMAT) {
            song.format = (const char*)tags[i].value;
        } else if (tags[i].tag == SEL_SRC_ARTIST) {
            song.artist = (const char*)tags[i].value;
        } else if (tags[i].tag == SEL_SRC_NAME) {
            song.name = (const char*)tags[i].value;
        }
    }
    song.sid_author = author;
    song.sid_released = released;
    if (!s->cat->song(s->host, &song)) {
        s->failed = 1;
        return 0;
    }
    return 1;
}

/* I1443b: optional <dir>/hvsc_credits.txt, `<path>\t<author>\t<released>[\t<chip>]` per line (the server's /api/deepsid/credits;
 * I1521a: the optional 4th column is the SID model from the header flags, "6581", "8580" or "6581+8580"). Each line
 * queues its song again with the header text; the host splits it into artist, group and year. Runs right after the listing, so
 * the Songlengths pass that follows still fills the durations. A missing file is no credits, not an error. */
static void sync_credits(sync_state* s, const char* file) {
    FILE* f = fopen(file, "rb");
    char line[LINE_BYTES];

    if (f == NULL) {
        return;
    }
    while (!s->failed && fgets(line, sizeof line, f) != NULL) {
        char* author = strchr(line, '\t');
        char* released;
        char* chip;

        sel_sync_chomp(line);
        if (author == NULL) {
            continue;
        }
        *author++ = '\0';
        released = strchr(author, '\t');
        if (released == NULL) {
            continue;
        }
        *released++ = '\0';
        chip = strchr(released, '\t');
        if (chip != NULL) {
            *chip = '\0'; /* shortcut: the chip column is dropped, not stored; it could feed chip.<Name> stickers at sync later */
        }
        queue_row(s, rel_path(line), author, released);
    }
    fclose(f);
}

static int sync_listing(sync_state* s, const char* file) {
    FILE* f = fopen(file, "rb");
    char line[LINE_BYTES];

    if (f == NULL) {
        return 0;
    }
    while (!s->failed && fgets(line, sizeof line, f) != NULL) {
        sel_sync_chomp(line);
        if (line[0] == '\0' || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (!queue_row(s, rel_path(line), NULL, NULL)) {
            if (!s->failed) {
                s->st->skipped_rows++;
            }
            continue;
        }
        s->st->listing_rows++;
    }
    fclose(f);
    return !s->failed;
}

static int flush_annotations(sync_state* s, uint32_t* matched) {
    int32_t n;

    if (s->item_n == 0) {
        return 1;
    }
    n = s->cat->annotate(s->host, s->notes, s->item_n);
    s->item_n = 0;
    if (n < 0) {
        s->failed = 1;
        return 0;
    }
    *matched += (uint32_t)n;
    return 1;
}

/* "<md5>=<t1> <t2> ...": fills the item and its annotation; returns the subtune count (0 when malformed). */
static uint32_t fill_lengths(len_item* it, char* line, sel_catalogue_note* a) {
    char* eq = strchr(line, '=');
    char* p;
    size_t used = 0;
    uint32_t n = 0;

    if (eq == NULL || eq - line != 32) {
        return 0;
    }
    *eq = '\0';
    memcpy(it->md5, line, 33u);
    memset(a, 0, sizeof *a);
    a->path = it->path;
    a->md5 = it->md5;
    it->lengths[0] = '\0';
    for (p = eq + 1; *p != '\0';) {
        int32_t ms;
        int w;

        while (*p == ' ') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        ms = sel_hvsc_parse_time_ms(p);
        if (ms < 0) {
            return 0;
        }
        w = snprintf(it->lengths + used, LEN_TEXT - used, n == 0 ? "%ld" : ",%ld", (long)ms);
        if (w <= 0 || used + (size_t)w >= LEN_TEXT) {
            return 0;
        }
        used += (size_t)w;
        if (n == 0) {
            a->duration_ms = ms;
        }
        n++;
        while (*p != ' ' && *p != '\0') {
            p++;
        }
    }
    if (n == 0) {
        return 0;
    }
    snprintf(it->count, sizeof it->count, "%lu", (unsigned long)n);
    it->st[0].name = "subtunes";
    it->st[0].value = it->count;
    it->st[1].name = "lengths_ms";
    it->st[1].value = it->lengths;
    a->stickers = it->st;
    a->sticker_n = 2;
    return n;
}

static int sync_songlengths(sync_state* s, const char* file) {
    FILE* f = fopen(file, "rb");
    char line[LINE_BYTES];
    char path[PATH_BYTES];
    uint32_t matched = 0;

    if (f == NULL) {
        return 1; /* optional */
    }
    path[0] = '\0';
    s->item_n = 0;
    while (!s->failed && fgets(line, sizeof line, f) != NULL) {
        len_item* it;
        uint32_t n;

        sel_sync_chomp(line);
        if (line[0] == ';') {
            const char* p = line + 1;

            while (*p == ' ') {
                p++;
            }
            if (*p == '/' && strlen(rel_path(p)) < sizeof path) {
                strcpy(path, rel_path(p));
            }
            continue;
        }
        if (line[0] == '[' || line[0] == '\0' || path[0] == '\0') {
            continue;
        }
        it = &s->lens[s->item_n];
        strcpy(it->path, path);
        n = fill_lengths(it, line, &s->notes[s->item_n]);
        path[0] = '\0';
        if (n == 0) {
            continue;
        }
        s->st->songlengths++;
        s->st->subtunes += n;
        s->item_n++;
        if (s->item_n == LEN_BATCH && !flush_annotations(s, &matched)) {
            break;
        }
    }
    fclose(f);
    if (!s->failed) {
        flush_annotations(s, &matched);
    }
    s->st->lengths_matched = matched;
    return !s->failed;
}

static int stil_field(const char* t, const char** name, size_t* skip) {
    static const char* const kw[] = {"COMMENT:", "TITLE:", "ARTIST:", "AUTHOR:", "NAME:"};
    static const char* const lower[] = {"comment", "title", "artist", "author", "name"};
    unsigned i;

    for (i = 0; i < 5u; i++) {
        size_t n = strlen(kw[i]);

        if (strncmp(t, kw[i], n) == 0) {
            *name = lower[i];
            *skip = n;
            return 1;
        }
    }
    return 0;
}

static void stil_begin(stil_item* it, const char* path) {
    it->n = 0;
    it->pool_used = 0;
    snprintf(it->path, sizeof it->path, "%s", path);
}

/* Closes the entry being built in slot item_n; sends the batch when full. */
static void stil_commit(sync_state* s, uint32_t* matched) {
    stil_item* it = &s->stils[s->item_n];
    sel_catalogue_note* a = &s->notes[s->item_n];
    uint32_t i;

    if (it->path[0] == '\0' || it->n == 0) {
        it->path[0] = '\0';
        return;
    }
    for (i = 0; i < it->n; i++) {
        it->st[i].name = it->names[i];
        it->st[i].value = it->pool + it->value_at[i];
    }
    memset(a, 0, sizeof *a);
    a->path = it->path;
    a->stickers = it->st;
    a->sticker_n = it->n;
    s->st->stil_entries++;
    s->item_n++;
    if (s->item_n == STIL_BATCH) {
        flush_annotations(s, matched);
    }
}

static void stil_add(stil_item* it, unsigned subtune, const char* field, const char* value) {
    size_t len = strlen(value);
    int w;

    if (it->n >= STIL_STICKERS || it->pool_used + len + 1u > STIL_POOL) {
        return;
    }
    w = subtune == 0 ? snprintf(it->names[it->n], STIL_NAME, "stil.%s", field)
                     : snprintf(it->names[it->n], STIL_NAME, "stil.%u.%s", subtune, field);
    if (w <= 0 || (size_t)w >= STIL_NAME) {
        return;
    }
    it->value_at[it->n] = it->pool_used;
    memcpy(it->pool + it->pool_used, value, len + 1u);
    it->pool_used += (uint32_t)len + 1u;
    it->n++;
}

/* Continuation line: appended to the last value, which is the last thing in the pool. */
static void stil_append(stil_item* it, const char* text) {
    size_t len = strlen(text);

    if (it->n == 0 || it->pool_used + len + 1u > STIL_POOL) {
        return;
    }
    it->pool[it->pool_used - 1u] = ' ';
    memcpy(it->pool + it->pool_used, text, len + 1u);
    it->pool_used += (uint32_t)len;
}

static int sync_stil(sync_state* s, const char* file) {
    FILE* f = fopen(file, "rb");
    char line[LINE_BYTES];
    uint32_t matched = 0;
    unsigned subtune = 0;
    int open_field = 0;

    if (f == NULL) {
        return 1; /* optional */
    }
    s->item_n = 0;
    s->stils[0].path[0] = '\0';
    while (!s->failed && fgets(line, sizeof line, f) != NULL) {
        stil_item* it;
        const char* t = line;
        const char* field;
        size_t skip;

        sel_sync_chomp(line);
        if (line[0] == '/') {
            stil_commit(s, &matched);
            it = &s->stils[s->item_n];
            stil_begin(it, rel_path(line));
            subtune = 0;
            open_field = 0;
            continue;
        }
        it = &s->stils[s->item_n];
        if (it->path[0] == '\0') {
            continue;
        }
        while (*t == ' ' || *t == '\t') {
            t++;
        }
        if (*t == '\0' || *t == '#') {
            open_field = 0;
        } else if (t[0] == '(' && t[1] == '#') {
            subtune = (unsigned)strtoul(t + 2, NULL, 10);
            open_field = 0;
        } else if (stil_field(t, &field, &skip)) {
            t += skip;
            while (*t == ' ') {
                t++;
            }
            stil_add(it, subtune, field, t);
            open_field = 1;
        } else if (open_field && line[0] == ' ') {
            stil_append(it, t);
        }
    }
    fclose(f);
    if (!s->failed) {
        stil_commit(s, &matched);
        flush_annotations(s, &matched);
    }
    s->st->stil_matched = matched;
    return !s->failed;
}

int sel_hvsc_sync(const sel_host* host, const char* dir, sel_hvsc_sync_stats* stats) {
    sync_state s;
    const sel_catalogue* cat = host->catalogue != NULL ? host->catalogue(host) : NULL;
    char path[1100];
    int ok = 0, open = 0;

    memset(&s, 0, sizeof s);
    memset(stats, 0, sizeof *stats);
    s.host = host;
    s.cat = cat;
    s.st = stats;
    s.text = host->mem_alloc(host, sizeof *s.text, SEL_MEM_FAST);
    s.lens = host->mem_alloc(host, (size_t)LEN_BATCH * sizeof *s.lens, SEL_MEM_FAST);
    s.stils = host->mem_alloc(host, (size_t)(STIL_BATCH + 1u) * sizeof *s.stils, SEL_MEM_FAST);
    s.notes = host->mem_alloc(host, (size_t)LEN_BATCH * sizeof *s.notes, SEL_MEM_FAST);
    if (cat != NULL && s.text != NULL && s.lens != NULL && s.stils != NULL && s.notes != NULL &&
        (open = cat->begin(host, "hvsc")) != 0) {
        if (snprintf(path, sizeof path, "%s/%s", dir, SEL_HVSC_LISTING) < (int)sizeof path && sync_listing(&s, path)) {
            if (snprintf(path, sizeof path, "%s/%s", dir, SEL_HVSC_CREDITS) < (int)sizeof path) {
                sync_credits(&s, path);
            }
            ok = snprintf(path, sizeof path, "%s/%s", dir, SEL_HVSC_SONGLENGTHS) < (int)sizeof path &&
                 sync_songlengths(&s, path);
            if (ok) {
                ok = snprintf(path, sizeof path, "%s/%s", dir, SEL_HVSC_STIL) < (int)sizeof path &&
                     sync_stil(&s, path);
            }
        }
    }
    if (open) {
        if (ok && !s.failed) {
            ok = cat->commit(host);
        } else {
            cat->abort(host);
            ok = 0;
        }
    }
    if (s.text != NULL) {
        host->mem_free(host, s.text);
    }
    if (s.lens != NULL) {
        host->mem_free(host, s.lens);
    }
    if (s.stils != NULL) {
        host->mem_free(host, s.stils);
    }
    if (s.notes != NULL) {
        host->mem_free(host, s.notes);
    }
    return ok;
}
