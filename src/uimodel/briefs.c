/* I1306b: collection page song titles from one posted song_briefs read: see include/selecta/uimodel/briefs.h. */
#include <stdlib.h>
#include <string.h>
#include <selecta/uimodel/briefs.h>

size_t sel_uim_briefs_cap(const sel_collection_page* pg) {
    return pg != NULL ? (size_t)pg->songs * 448u + 16u : 0u;
}

int sel_uim_briefs_take(sel_uim_briefs* b, sel_engine* e) {
    uint32_t done = 0;
    int ok = 0;
    if (!b->inflight || b->buf == NULL || !sel_engine_song_briefs_take(e, b->buf, b->cap, &done, &ok)) {
        return 0;
    }
    b->inflight = 0u;
    b->serial = ok ? b->post : 0u; /* a read that did not run is posted again on a later turn */
    b->done = ok ? done : 0u;
    return 1;
}

int sel_uim_briefs_due(const sel_uim_briefs* b, sel_engine* e, const sel_collection_page* pg) {
    return !b->inflight && pg != NULL && pg->rows != NULL && pg->songs != 0u && pg->serial != 0u && pg->serial != b->serial &&
           pg->drill != (uint32_t)SEL_DRILL_PAGE_ROOT && pg->drill != (uint32_t)SEL_DRILL_PAGE_GROUPS && !sel_engine_song_briefs_busy(e);
}

int sel_uim_briefs_post(sel_uim_briefs* b, sel_engine* e, const sel_collection_page* pg) {
    const char* r;
    size_t len = 0;
    uint32_t k;
    b->serial = 0u;
    b->done = 0u;
    if (b->buf == NULL || pg == NULL || pg->rows == NULL) {
        return 0;
    }
    /* rows are "key\0plays\0"; the post wants the keys alone, so they are copied into the answer buffer first */
    for (k = 0, r = pg->rows; k < pg->songs && *r != '\0'; k++) {
        size_t n = strlen(r) + 1u;
        if (len + n + 1u > b->cap) {
            break;
        }
        memcpy(b->buf + len, r, n);
        len += n;
        r += n;
        r += strlen(r) + 1u;
    }
    if (len == 0u || !sel_engine_song_briefs_post(e, b->buf, len, b->cap)) {
        return 0;
    }
    b->post = pg->serial;
    b->inflight = 1u;
    b->posts++;
    return 1;
}

const char* sel_uim_briefs_field(const sel_uim_briefs* b, const sel_collection_page* pg, uint32_t row, uint32_t field) {
    const char* t;
    uint32_t k, f;
    if (b == NULL || b->buf == NULL || b->inflight || pg == NULL || b->serial == 0u || pg->serial != b->serial || row >= b->done ||
        field >= (uint32_t)SEL_UIM_BRIEF_FIELDS) {
        return NULL;
    }
    for (t = b->buf, k = 0; k < row; k++) {
        for (f = 0; f < (uint32_t)SEL_UIM_BRIEF_FIELDS; f++) {
            t += strlen(t) + 1u;
        }
    }
    for (f = 0; f < field; f++) {
        t += strlen(t) + 1u;
    }
    return t[0] != '\0' ? t : NULL;
}

const char* sel_uim_briefs_title(const sel_uim_briefs* b, const sel_collection_page* pg, uint32_t row) {
    return sel_uim_briefs_field(b, pg, row, (uint32_t)SEL_UIM_BRIEF_TITLE);
}

static const char* col_tile_name(const char* path) {
    const char* n = path;
    for (; *path != '\0'; path++) {
        if (*path == '/' || *path == ':') {
            n = path + 1;
        }
    }
    return n;
}

size_t sel_uim_col_tile_rows(const sel_collection_page* pg, const sel_uim_briefs* b, uint32_t base, uint32_t cap, sel_view_row* out,
                             char (*text)[128]) {
    uint32_t shown, k;
    if (pg == NULL || pg->rows == NULL || out == NULL || text == NULL) {
        return 0u;
    }
    shown = pg->order != NULL ? pg->shown : pg->songs;
    for (k = 0; k < cap && base + k < shown; k++) {
        uint32_t stored = pg->order != NULL ? pg->order[base + k] : base + k, i;
        const char* path = pg->rows;
        const char* t;
        sel_view_row* r = &out[k];
        if (stored >= pg->songs) {
            break;
        }
        for (i = 0; i < stored && *path != '\0'; i++) {
            path += strlen(path) + 1u;
            path += strlen(path) + 1u;
        }
        memset(r, 0, sizeof *r);
        r->kind = (uint32_t)SEL_ROW_HOME;
        r->id = base + k;
        r->key = r->art_ref = path;
        t = sel_uim_briefs_title(b, pg, stored);
        strncpy(text[k], t != NULL ? t : col_tile_name(path), 127u);
        text[k][127] = '\0';
        r->text = text[k];
        r->artist = sel_uim_briefs_field(b, pg, stored, (uint32_t)SEL_UIM_BRIEF_ARTIST);
        t = sel_uim_briefs_field(b, pg, stored, (uint32_t)SEL_UIM_BRIEF_ALBUM_ID);
        r->art_id = t != NULL ? (uint32_t)strtoul(t, NULL, 10) : 0u;
    }
    return k;
}

uint32_t sel_uim_col_tile_base(uint32_t cur, uint32_t shown, uint32_t cap) {
    uint32_t base;
    if (cap == 0u || shown <= cap) {
        return 0u;
    }
    base = cur > cap / 2u ? cur - cap / 2u : 0u;
    return base + cap > shown ? shown - cap : base;
}

uint32_t sel_uim_col_view_parse(const char* pref) {
    return pref != NULL && pref[0] >= '0' && pref[0] <= '2' && pref[1] == '\0' ? (uint32_t)(pref[0] - '0') : 0u;
}
