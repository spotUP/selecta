/* I1522 T1 (design 2026-11-25-i1522-tv-ui.md sections 3 and 4): the TV layout grid. Every TV size is given for a
 * 1920 x 1080 frame and scales by canvas height / 1080; a canvas wider than 16:9 centres the frame and keeps side margins,
 * a narrower one scales by width so nothing leaves the canvas. TV value = desktop token x 2. Keys 1-6 pick the scenes
 * (T20, section 8.1), Escape leaves, G shows the grid. No SDK, so a host test covers it (dui-tv-layout). */
#ifndef SELECTA_DESKTOP_TV_LAYOUT_H
#define SELECTA_DESKTOP_TV_LAYOUT_H
#include <stddef.h>
#include <stdint.h>

#define SEL_TV_FRAME_W 1920
#define SEL_TV_FRAME_H 1080
#define SEL_TV_SAFE_X 96
#define SEL_TV_SAFE_Y 60
#define SEL_TV_COL_W 122
#define SEL_TV_GUTTER 24
#define SEL_TV_COLS 12

enum { SEL_TV_NOW_PLAYING, SEL_TV_VISUALIZER, SEL_TV_QUEUE, SEL_TV_BROWSE, SEL_TV_SEARCH, SEL_TV_AMBIENT, SEL_TV_SCENES };
enum { SEL_TV_KEY_NONE, SEL_TV_KEY_SCENE, SEL_TV_KEY_EXIT, SEL_TV_KEY_GRID, SEL_TV_KEY_VIZ };

static const char* const sel_tv_scene_name[SEL_TV_SCENES] = {"Now Playing", "Visualizer", "Queue", "Browse", "Search", "Ambient"};

typedef struct sel_tv_layout {
    int32_t s_q16;                        /* canvas pixels per 1080-frame pixel, Q16 */
    int32_t fx, fy, fw, fh;               /* the 16:9 frame inside the canvas */
    int32_t sx, sy, sw, sh;               /* the safe area inside the frame */
} sel_tv_layout;

/* A 1080-frame length in canvas pixels. */
static inline int32_t sel_tv_px(const sel_tv_layout* L, int32_t v) {
    return (int32_t)(((int64_t)v * L->s_q16 + 32768) >> 16);
}

/* A desktop token (spacing, radius) at TV size: twice the token, then scaled. */
static inline int32_t sel_tv_token(const sel_tv_layout* L, int32_t desktop_token) {
    return sel_tv_px(L, 2 * desktop_token);
}

static inline void sel_tv_layout_make(sel_tv_layout* L, int32_t w, int32_t h) {
    int64_t by_h = ((int64_t)h << 16) / SEL_TV_FRAME_H, by_w = ((int64_t)w << 16) / SEL_TV_FRAME_W;
    L->s_q16 = (int32_t)(by_h < by_w ? by_h : by_w);
    L->fw = sel_tv_px(L, SEL_TV_FRAME_W);
    L->fh = sel_tv_px(L, SEL_TV_FRAME_H);
    L->fw = L->fw > w ? w : L->fw;
    L->fh = L->fh > h ? h : L->fh;
    L->fx = (w - L->fw) / 2;
    L->fy = (h - L->fh) / 2;
    L->sx = L->fx + sel_tv_px(L, SEL_TV_SAFE_X);
    L->sy = L->fy + sel_tv_px(L, SEL_TV_SAFE_Y);
    L->sw = L->fx + sel_tv_px(L, SEL_TV_FRAME_W - SEL_TV_SAFE_X) - L->sx;
    L->sh = L->fy + sel_tv_px(L, SEL_TV_FRAME_H - SEL_TV_SAFE_Y) - L->sy;
}

/* Columns col .. col + span - 1 of the 12-column grid: x and w in canvas pixels. Both edges are scaled from the frame so
 * neighbouring spans never overlap or leave a rounding gap. */
/* I1522-LOOK: a box given in 1920x1080 frame pixels (the mockup's CSS numbers), in canvas pixels: out = x, y, w, h. */
static inline void sel_tv_box(const sel_tv_layout* L, int32_t x, int32_t y, int32_t w, int32_t h, int32_t out[4]) {
    out[0] = L->fx + sel_tv_px(L, x);
    out[1] = L->fy + sel_tv_px(L, y);
    out[2] = L->fx + sel_tv_px(L, x + w) - out[0];
    out[3] = L->fy + sel_tv_px(L, y + h) - out[1];
}

/* I1522-LOOK, design section 5.3: the Queue scene's rows, 100 frame px tall from y 276 down to the safe bottom. */
#define SEL_TV_QUEUE_TOP 276
#define SEL_TV_QUEUE_ROW 100
static inline int sel_tv_queue_rows(void) {
    return (SEL_TV_FRAME_H - SEL_TV_SAFE_Y - SEL_TV_QUEUE_TOP) / SEL_TV_QUEUE_ROW;
}

static inline void sel_tv_cols(const sel_tv_layout* L, int col, int span, int32_t* x, int32_t* w) {
    int32_t a = SEL_TV_SAFE_X + col * (SEL_TV_COL_W + SEL_TV_GUTTER);
    int32_t b = a + span * (SEL_TV_COL_W + SEL_TV_GUTTER) - SEL_TV_GUTTER;
    *x = L->fx + sel_tv_px(L, a);
    *w = L->fx + sel_tv_px(L, b) - *x;
}

/* The baked font size token (logical px at desktop scale scale_q16) for a 1080-frame type size: the largest of sizes[]
 * not over the wanted size, else the smallest.
 * shortcut: the desktop atlases stop at 32 logical px, so 64 px and up draw at 32 x scale; T4 bakes the TV sizes. */
static inline int sel_tv_font(const sel_tv_layout* L, int32_t px1080, int32_t scale_q16, const int* sizes, int n) {
    int64_t want = scale_q16 > 0 ? ((int64_t)sel_tv_px(L, px1080) << 16) / scale_q16 : px1080;
    int i, best = sizes[0];
    for (i = 0; i < n; i++) {
        if (sizes[i] <= want && sizes[i] > best) {
            best = sizes[i];
        }
    }
    return best;
}

/* I1522 LOOK7, design section 6: how far a fade or move of dur_ms is after elapsed_ms, Q16 (0 at the start, 65536 from the
 * end on), eased in and out (smoothstep). A clock that went backwards reads as a huge elapsed time and so as done. */
static inline int32_t sel_tv_ease(uint32_t elapsed_ms, uint32_t dur_ms) {
    int64_t t;
    if (dur_ms == 0u || elapsed_ms >= dur_ms) {
        return 65536;
    }
    t = ((int64_t)elapsed_ms << 16) / dur_ms;
    return (int32_t)((((t * t) >> 16) * (3 * 65536 - 2 * t)) >> 16);
}

/* I1522 LOOK8, design section 6 (Johan 2026-11-26: add 1-step dither): an 8.8 fixed-point channel (0..65280) as 8 bits
 * with a 4x4 ordered (Bayer) dither, so a slow dark gradient alternates between the two nearest levels instead of
 * showing bands. A whole level (fraction 0) comes out unchanged at every pixel. */
static inline uint32_t sel_tv_dither8(uint32_t v88, int32_t x, int32_t y) {
    static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    uint32_t v = (v88 + (uint32_t)bayer[(y & 3) * 4 + (x & 3)] * 16u + 8u) >> 8;
    return v > 255u ? 255u : v;
}

/* I1522 LOOK8 (mockup .eq): the height in 1080-frame px (6..28) of equalizer bar 0-2 after t_ms of playing time; each
 * bar swings up and down eased, one way in 1.1 s, 0.8 s and 1.4 s. */
static inline int32_t sel_tv_eq_h(uint32_t t_ms, int bar) {
    static const uint32_t half[3] = {1100u, 800u, 1400u};
    uint32_t p = half[bar < 0 ? 0 : bar > 2 ? 2 : bar], u = t_ms % (2u * p);
    return 6 + (int32_t)(((int64_t)22 * sel_tv_ease(u < p ? u : 2u * p - u, p)) >> 16);
}

/* I1522 LOOK8: the song length in ms from an engine META text of cap bytes: artist, album, album id and composer, each
 * NUL-terminated, then the length as decimal digits. 0 when the text ends before the fifth field or it has no digits. */
static inline uint32_t sel_tv_meta_len_ms(const char* m, uint32_t cap) {
    uint32_t i = 0u, v = 0u;
    int k;
    for (k = 0; k < 4; k++) {
        while (i < cap && m[i] != '\0') {
            i++;
        }
        if (++i >= cap) {
            return 0u;
        }
    }
    for (; i < cap && m[i] >= '0' && m[i] <= '9'; i++) {
        v = v * 10u + (uint32_t)(m[i] - '0');
    }
    return v;
}

#define SEL_TV_CODE_BACK_TAB 0x80000009u /* Shift-Tab: Tab (9) with the top bit, set by the callers, which know the modifiers */

/* What a key does in the TV mode: 1-6 pick a scene (*scene gets 0-5), Tab steps from *scene to the next scene and
 * Shift-Tab to the previous one, both wrapping, Escape leaves, G toggles the grid, V steps to the next visualizer (8c4f:
 * the TV mode owns the keyboard, so without it the Visualizer scene showed only the effect picked before, never Krakatoa). */
static inline int sel_tv_key(uint32_t code, int* scene) {
    if ((code == 9u || code == SEL_TV_CODE_BACK_TAB) && *scene >= 0 && *scene < SEL_TV_SCENES) {
        *scene = (*scene + (code == 9u ? 1 : SEL_TV_SCENES - 1)) % SEL_TV_SCENES;
        return SEL_TV_KEY_SCENE;
    }
    if (code >= '1' && code < '1' + SEL_TV_SCENES) {
        *scene = (int)(code - '1');
        return SEL_TV_KEY_SCENE;
    }
    if (code == 27u) {
        return SEL_TV_KEY_EXIT;
    }
    if (code == 'g' || code == 'G') {
        return SEL_TV_KEY_GRID;
    }
    if (code == 'v' || code == 'V') {
        return SEL_TV_KEY_VIZ;
    }
    return SEL_TV_KEY_NONE;
}

/* 8C4F: FNV-1a song key of the playing path. A NULL or empty path (a YouTube pipe reopening drops song.path for a
 * frame) is the same song, so the previous key holds; otherwise every reopen restarts the toast and the enter. */
static inline uint32_t sel_tv_song_key(uint32_t prev, const char* path) {
    uint32_t key = 2166136261u;
    if (path == NULL || path[0] == '\0') {
        return prev;
    }
    for (; *path != '\0'; path++) {
        key = (key ^ (uint8_t)*path) * 16777619u;
    }
    return key;
}

#endif
