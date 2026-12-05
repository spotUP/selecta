/* I1222f: the Now Playing panel content, see include/selecta/uimodel/nppanel.h. Taken from the desktop's draw_nowplaying (I619, I1127c, I290). */
#include <selecta/uimodel/nppanel.h>
#include <selecta/uimodel/title.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sel_uim_np_line* add(sel_uim_np_line* out, uint32_t max, uint32_t* n, sel_uim_np_kind kind, const char* key, const char* val) {
    sel_uim_np_line* l;
    if (*n >= max) {
        return NULL;
    }
    l = &out[(*n)++];
    memset(l, 0, sizeof *l);
    l->kind = kind;
    snprintf(l->key, sizeof l->key, "%s", key != NULL ? key : "");
    snprintf(l->val, sizeof l->val, "%s", val != NULL ? val : "");
    return l;
}

const sel_uim_np_line* sel_uim_np_find(const sel_uim_np_line* lines, uint32_t n, sel_uim_np_kind kind, uint32_t from) {
    uint32_t i;
    for (i = from; i < n; i++) {
        if (lines[i].kind == kind) {
            return &lines[i];
        }
    }
    return NULL;
}

uint32_t sel_uim_chapter_marks(const sel_song_state* song, uint32_t width, uint16_t* out, uint32_t cap) {
    uint32_t i, n = 0, last = 0;
    if (song->duration_ms == 0u || width == 0u) {
        return 0;
    }
    for (i = 0; i < song->chapter_count && n < cap; i++) {
        uint32_t x = (uint32_t)((uint64_t)song->chapters[i].start_ms * width / song->duration_ms);
        if (x > last && x < width) {
            out[n++] = (uint16_t)x;
            last = x;
        }
    }
    return n;
}

int sel_uim_chapter_actions_enabled(const sel_song_state* song) { return song != NULL && song->chapter_count > 0u; }

const char* sel_uim_chapter_at(const sel_song_state* song, uint32_t pos_ms) {
    const char* t = NULL;
    uint32_t i;
    for (i = 0; i < song->chapter_count && song->chapters[i].start_ms <= pos_ms; i++) {
        t = song->chapters[i].title;
    }
    return t;
}

int sel_uim_np_chapter(const sel_song_state* song, char* out, size_t cap) {
    if (cap > 0u) {
        out[0] = '\0';
    }
    if (cap == 0u || song->chapter_index < 0 || (uint32_t)song->chapter_index >= song->chapter_count) {
        return 0;
    }
    snprintf(out, cap, "Chapter %d of %u: %s", (int)song->chapter_index + 1, (unsigned)song->chapter_count, song->chapters[song->chapter_index].title);
    return 1;
}

uint32_t sel_uim_np_lines(const sel_uim* m, const sel_state* st, sel_engine* e, sel_uim_np_line* out, uint32_t max) {
    uint32_t n = 0, k, first, pairs = 0;
    const char* ctx = st->ctx_name; /* I994e: the engine names the context the playing song started from */
    const char* note;
    sel_uim_np_line* l;
    int liked = 0, rating = 0;
    /* I619: the context heads the panel (Spotify): the playlist, else the release, else the plain heading. */
    if (ctx[0] == '\0' && st->panel != NULL) {
        const char* q = st->panel;
        while (*q != '\0') {
            const char* v = q + strlen(q) + 1;
            if (strcmp(q, "Release") == 0 && v[0] != '\0') {
                ctx = v;
            }
            q = v + strlen(v) + 1;
        }
    }
    add(out, max, &n, SEL_UIM_NP_CONTEXT, "", ctx[0] != '\0' ? ctx : "Now Playing");
    add(out, max, &n, SEL_UIM_NP_TITLE, "", m->frame.title);
    if (m->frame.artist[0] != '\0') {
        add(out, max, &n, SEL_UIM_NP_ARTIST, "", m->frame.artist);
    }
    {
        char buf[sizeof l->val];
        if (sel_uim_np_chapter(&st->song, buf, sizeof buf)) {
            add(out, max, &n, SEL_UIM_NP_CHAPTER, "", buf);
        }
    }
    if (st->panel != NULL) {
        const char* p = st->panel;
        while (*p != '\0') {
            const char* v = p + strlen(p) + 1;
            if (strcmp(p, "Rating") == 0) {
                rating = atoi(v);
            }
            p = v + strlen(v) + 1;
        }
    }
    liked = rating >= 4; /* I1432: the heart shows a rating of 4 or 5 */
    l = add(out, max, &n, SEL_UIM_NP_LIKE, "", "");
    if (l != NULL) {
        l->liked = liked;
        l->rating = rating;
    }
    if (st->panel != NULL) {
        const char* p = st->panel;
        while (*p != '\0' && pairs < SEL_UIM_NP_PAIRS_MAX) {
            const char* v = p + strlen(p) + 1;
            l = add(out, max, &n, SEL_UIM_NP_PAIR, p, v);
            if (l != NULL) {
                l->ref = v; /* I1274: the whole value (val keeps 255 bytes), valid as long as the state */
            }
            pairs++;
            p = v + strlen(v) + 1;
        }
    }
    note = sel_uim_np_note(&st->song); /* I1127c */
    if (note != NULL) {
        const char* act = sel_uim_np_note_action(&st->song);
        add(out, max, &n, SEL_UIM_NP_NOTE, act != NULL ? act : "", note);
    }
    if (st->lyric_lines > 0u) {
        add(out, max, &n, SEL_UIM_NP_LYRIC, "previous", st->lyric_prev);
        add(out, max, &n, SEL_UIM_NP_LYRIC, "current", st->lyric_current);
        add(out, max, &n, SEL_UIM_NP_LYRIC, "next", st->lyric_next);
    } else if (st->lyric_text != NULL) { /* a tracker song message: several lines, '\n' apart (I290) */
        l = add(out, max, &n, SEL_UIM_NP_MESSAGE, "", "");
        if (l != NULL) {
            l->ref = st->lyric_text;
        }
    }
    /* Up next: the queue entries after the playing one. */
    for (k = 0; k < st->queue_count && st->queue[k].id != st->queue_playing; k++) {
    }
    add(out, max, &n, SEL_UIM_NP_UPNEXT_HDR, "", "Next in Queue");
    for (first = ++k; k < st->queue_count && k - first < SEL_UIM_NP_UPNEXT_MAX; k++) {
        char name[256], tidy[96];
        (void)sel_engine_queue_name(e, st->queue_text + st->queue[k].path_offset, name, sizeof name); /* I1522-YTNAME2 */
        sel_uim_tidy_title(name, tidy, sizeof tidy);
        add(out, max, &n, SEL_UIM_NP_UPNEXT, "", tidy);
    }
    return n;
}
