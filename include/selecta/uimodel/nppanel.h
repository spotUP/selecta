/* I1222f: the Now Playing panel content (src/uimodel/nppanel.c), taken out of the desktop's draw_nowplaying so the text UI draws the same
 * lines. Content only, no geometry and no drawing: the context heading, title, artist, like and rating, the catalogue pairs (up to 6),
 * the song note, the lyric lines or tracker message, and Up Next (up to 3). Pure C99. Design: thoughts/shared/research/2026-11-09-text-frame-design.md
 * section 4.4. */
#ifndef SELECTA_UIMODEL_NPPANEL_H
#define SELECTA_UIMODEL_NPPANEL_H
#include <selecta/engine.h>
#include <selecta/uimodel.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SEL_UIM_NP_PAIRS_MAX 6u
#define SEL_UIM_NP_UPNEXT_MAX 3u
/* The most lines sel_uim_np_lines can write. */
#define SEL_UIM_NP_LINES_MAX 20u

typedef enum {
    SEL_UIM_NP_CONTEXT,     /* val: the context the song plays from (playlist, else release, else "Now Playing") */
    SEL_UIM_NP_TITLE,       /* val: the title */
    SEL_UIM_NP_ARTIST,      /* val: the artist; absent when the song has none */
    SEL_UIM_NP_CHAPTER,     /* I285o: val: "Chapter 3 of 12: <title>"; absent when the song has no chapters */
    SEL_UIM_NP_LIKE,        /* liked (0/1) and rating (0..5) */
    SEL_UIM_NP_PAIR,        /* key: label, val: value cut to 255 bytes, ref: the whole value (catalogue rows of the open song, in panel order) */
    SEL_UIM_NP_NOTE,        /* val: the note under the pairs; key: the action label ("Get File...") or empty */
    SEL_UIM_NP_LYRIC,       /* key: "previous", "current" or "next"; val: the synced lyric line (may be empty) */
    SEL_UIM_NP_MESSAGE,     /* ref: the tracker song message (several lines, '\n' apart), owned by the state */
    SEL_UIM_NP_UPNEXT_HDR,  /* val: "Next in Queue" */
    SEL_UIM_NP_UPNEXT       /* val: the queued song's name (sel_engine_queue_name: the title of a youtube:<id> key, else the file name) */
} sel_uim_np_kind;

typedef struct {
    sel_uim_np_kind kind;
    char key[32];
    char val[256];
    const char* ref; /* SEL_UIM_NP_MESSAGE, SEL_UIM_NP_PAIR: text too long for val, valid as long as the state it was built from */
    int32_t liked, rating;
} sel_uim_np_line;

/* Builds the panel lines from the model's frame and the engine snapshot, in display order. Returns the line count (<= max, and
 * <= SEL_UIM_NP_LINES_MAX). With no song: the context heading, the (empty) title, the like row and Up Next. */
/* e names the queued songs (sel_engine_queue_name); NULL: file names only. */
uint32_t sel_uim_np_lines(const sel_uim* m, const sel_state* st, sel_engine* e, sel_uim_np_line* out, uint32_t max);
/* I285o: mark positions of the song's chapters on a bar `width` units wide (pixels or cells), ascending, written to `out` (at most `cap`).
 * A chapter at 0 ms, one at or past the end, and one landing on the unit of the previous mark are not drawn. Returns the count; 0 without
 * a known duration. */
uint32_t sel_uim_chapter_marks(const sel_song_state* song, uint32_t width, uint16_t* out, uint32_t cap);
/* I285o8: "Chapter 3 of 12: <title>" for the song's current chapter into out (always terminated when cap > 0). Returns 1 when written,
 * 0 (out empty) when the song has no current chapter. The one format for SEL_UIM_NP_CHAPTER and the MUI Now Playing chapter row. */
int sel_uim_np_chapter(const sel_song_state* song, char* out, size_t cap);
/* I285o6: the title of the chapter that covers pos_ms (the last one starting at or before it), NULL when the song has no chapter there. */
/* 8c4f: 1 when the Next / Previous Chapter items and the [ ] keys act on this song (it has chapters), 0 when they are disabled. */
int sel_uim_chapter_actions_enabled(const sel_song_state* song);
const char* sel_uim_chapter_at(const sel_song_state* song, uint32_t pos_ms);
/* The first line of a kind at or after `from`, NULL when there is none. */
const sel_uim_np_line* sel_uim_np_find(const sel_uim_np_line* lines, uint32_t n, sel_uim_np_kind kind, uint32_t from);

#ifdef __cplusplus
}
#endif
#endif
