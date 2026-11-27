/* I1306b: the song titles of an open collection page (album, artist, composer, playlist), one model for the text UI and the MUI UI.
 * The titles come in ONE posted song_briefs read per page serial (the desktop pattern, I948a); the read never blocks a UI turn (I829).
 * Until it lands, and for a song without a catalogued title, a row shows the file name of its key.
 *
 * Pure C99, no allocation: the caller owns the answer buffer. Each UI turn:
 *   if (sel_uim_briefs_take(&b, e)) redraw;
 *   if (page on screen && sel_uim_briefs_due(&b, e, pg)) { (re)allocate b.buf to sel_uim_briefs_cap(pg) bytes, set b.cap;
 *                                                           sel_uim_briefs_post(&b, e, pg); }
 * and a song row reads sel_uim_briefs_title(&b, pg, row). */
#ifndef SELECTA_UIMODEL_BRIEFS_H
#define SELECTA_UIMODEL_BRIEFS_H

#include <selecta/engine.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The strings of one song in the answer, in order (I1521a-DRILLCOL: year and group feed the Year and Group columns). */
enum {
    SEL_UIM_BRIEF_TITLE = 0,
    SEL_UIM_BRIEF_ARTIST,
    SEL_UIM_BRIEF_ALBUM,
    SEL_UIM_BRIEF_ALBUM_ID,
    SEL_UIM_BRIEF_YEAR,  /* decimal, absent when unknown */
    SEL_UIM_BRIEF_GROUP, /* songs.publisher */
    SEL_UIM_BRIEF_FIELDS
};

typedef struct sel_uim_briefs {
    char* buf;         /* caller owned: the keys block while a read is in flight, then the answer ("title\0artist\0album\0album id\0year\0group\0" per song) */
    size_t cap;        /* bytes in buf */
    uint32_t serial;   /* page serial the answer in buf belongs to; 0 none */
    uint32_t post;     /* page serial the read in flight was posted for */
    uint32_t inflight; /* 1 from post until take */
    uint32_t done;     /* songs the answer filled */
    uint32_t posts;    /* reads posted (the one-read-per-page sentinel) */
} sel_uim_briefs;

/* The answer buffer bytes page pg needs (the desktop's bound per song). */
size_t sel_uim_briefs_cap(const sel_collection_page* pg);
/* Takes the read in flight when it is ready. 1 when an answer landed (the caller redraws); a read that did not run clears the answer so
 * the page is posted again on a later turn. */
int sel_uim_briefs_take(sel_uim_briefs* b, sel_engine* e);
/* 1 when page pg wants a read posted now: it has song rows, is not a drill root or group page, has no answer yet and the engine slot is free. */
int sel_uim_briefs_due(const sel_uim_briefs* b, sel_engine* e, const sel_collection_page* pg);
/* Copies pg's song keys into b->buf (b->cap bytes) and posts the read. 1 when posted. */
int sel_uim_briefs_post(sel_uim_briefs* b, sel_engine* e, const sel_collection_page* pg);
/* The catalogued title of stored song row `row` of pg; NULL when the answer is not for pg, did not reach the row, or the song has none. */
const char* sel_uim_briefs_title(const sel_uim_briefs* b, const sel_collection_page* pg, uint32_t row);
/* String `field` (SEL_UIM_BRIEF_*) of stored song row `row` of pg; NULL as for the title, or when the song has none. */
const char* sel_uim_briefs_field(const sel_uim_briefs* b, const sel_collection_page* pg, uint32_t row, uint32_t field);

/* I1388L-MUIGRID E1: the shared tile rows of a collection page for Grid and Cover Flow (Mac, text and MUI use one builder). Fills up to `cap`
 * rows from shown index `base` through pg->order: kind SEL_ROW_HOME, id = shown index, key = art_ref = the song path, text = briefs title else
 * the file name (copied into text[k], 128 bytes each), artist and art_id from the briefs. Returns the rows filled. Pure, no allocation;
 * `b` may be NULL or not yet landed (file names, no art). */
size_t sel_uim_col_tile_rows(const sel_collection_page* pg, const sel_uim_briefs* b, uint32_t base, uint32_t cap, sel_view_row* out,
                             char (*text)[128]);
/* The window start so shown index `cur` sits inside a `cap` window over `shown` rows (clamped at both ends). */
uint32_t sel_uim_col_tile_base(uint32_t cur, uint32_t shown, uint32_t cap);

/* I1388L-MUIGRID 6a answer 4: the collection style (0 List, 1 Grid, 2 Cover Flow) as the shared pref ui.collection_view ("0".."2"); out of
 * range or malformed text gives 0. */
uint32_t sel_uim_col_view_parse(const char* pref);

#ifdef __cplusplus
}
#endif

#endif
