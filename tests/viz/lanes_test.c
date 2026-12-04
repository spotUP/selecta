/* I1522-LOOK7, 8c4f: Voice Lanes (piano roll) surface test against the TV mockup's drawLanes geometry. Includes the
 * plugin source and drives it through the descriptor's VIZ_FRAME hook on hand-built frames in INDEX8 surfaces without a
 * pen (the Amiga path): the now line at 30 percent (full) / 25 percent (small) of the width, the sounding note bright
 * across it, the earlier note dim left of it in a lower row (lower pitch), the lookahead notes (frame ahead_* fields)
 * right of it, nothing left of the label column, and nothing right of the now line without lookahead. */
#include "../../plugins/viz/lanes/lanes.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            failures++; \
        } \
    } while (0)

enum { BG = 0, GRID = 1, PRIMARY = 2, SECONDARY = 3, ACCENT = 4 };
static const sel_viz_colors k_colors = {BG, GRID, PRIMARY, SECONDARY, ACCENT};

typedef struct shot {
    sel_surface s;
    uint8_t* px;
} shot;

static void shot_make(shot* t, uint32_t w, uint32_t h) {
    t->px = calloc(w * h, 1);
    t->s.w = w;
    t->s.h = h;
    t->s.pitch = w;
    t->s.fmt = SEL_PIX_INDEX8;
    t->s.pixels = t->px;
    t->s.palette = NULL;
    t->s.pix_aspect_q8 = 0u;
    t->s.pen = NULL; /* I1230: the plugin's own drawing, as on the Amiga */
}

static uint8_t at(const shot* t, int x, int y) { return t->px[(uint32_t)y * t->s.pitch + (uint32_t)x]; }

static uint32_t count_in(const shot* t, int x0, int y0, int x1, int y1, uint8_t v) {
    uint32_t n = 0;
    int x, y;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            n += at(t, x, y) == v;
        }
    }
    return n;
}

/* The host path: plugin entry, descriptor tags, VIZ_FRAME hook. */
static sel_viz_render_fn hook(void) {
    const sel_tag* d = sel_plugin_entry(1u);
    const sel_tag* t;
    for (; d != NULL && d->tag != SEL_TAG_END; d++) {
        if (d->tag == SEL_PLUGIN_TAGS) {
            for (t = (const sel_tag*)d->value; t->tag != SEL_TAG_END; t++) {
                if (t->tag == SEL_VIZ_FRAME) {
                    return (sel_viz_render_fn)t->value;
                }
            }
        }
    }
    return NULL;
}

static uint32_t draw(const sel_viz_frame* f, shot* t) { return hook()(f, &t->s, &k_colors); }

static int min_y(const shot* t, int x0, int x1, int y0, int y1, uint8_t v) {
    int x, y;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            if (at(t, x, y) == v) {
                return y;
            }
        }
    }
    return -1;
}

/* The rightmost note pixel (bright or dim): the lookahead reaches the right edge like the mockup's. */
static void reach_check(const shot* t) {
    int x, y, hi = -1;
    for (y = 0; y < (int)t->s.h; y++) {
        for (x = 0; x < (int)t->s.w; x++) {
            if ((at(t, x, y) == PRIMARY || at(t, x, y) == SECONDARY) && x > hi) {
                hi = x;
            }
        }
    }
    printf("lanes %ux%u: notes reach x=%d of %u\n", (unsigned)t->s.w, (unsigned)t->s.h, hi, (unsigned)t->s.w);
    CHECK(hi * 10 >= (int)t->s.w * 9, "%ux%u: lookahead notes end at x %d, short of 90%% of the width", (unsigned)t->s.w,
          (unsigned)t->s.h, hi);
}

/* The widest row of colour v inside [x0, x1) x [y0, y1): its block widths, shortest and count. A block cut by the
 * window's left or right edge is not counted. */
static void runs_of(const shot* t, int x0, int x1, int y0, int y1, uint8_t v, int* shortest, int* count) {
    int x, y, best = y0, most = -1;
    for (y = y0; y < y1; y++) {
        int c = (int)count_in(t, x0, y, x1, y + 1, v);
        if (c > most) {
            most = c;
            best = y;
        }
    }
    *shortest = 1 << 30;
    *count = 0;
    for (x = x0; x < x1;) {
        int len = 0;
        while (x + len < x1 && at(t, x + len, best) == v) {
            len++;
        }
        if (len > 0 && x > x0 && x + len < x1) {
            *shortest = len < *shortest ? len : *shortest;
            (*count)++;
        }
        x += len > 0 ? len : 1;
    }
}

int main(void) {
    const sel_tag* d = sel_plugin_entry(1u);
    sel_viz_frame* f = calloc(1, sizeof *f);
    shot full, small, retina;
    uint32_t seq, k, prims = 0;
    int yp, ys;
    shot_make(&full, 640u, 240u);
    shot_make(&small, 1064u, 112u);
    CHECK(d != NULL && hook() != NULL && sel_plugin_entry(0u) == NULL, "descriptor");
    CHECK(strcmp((const char*)vs_hooks[0].value, "Voice Lanes") == 0 && vs_hooks[0].tag == SEL_VIZ_NAME, "plugin name");
    CHECK(draw(NULL, &full) == 0u, "no frame draws nothing");
    f->voice_count = 2u;
    for (seq = 1u; seq <= 40u; seq++) { /* voice 0: A4 from block 31, A5 from 37; voice 1: A3 held from block 1 */
        f->seq = seq;
        f->pitch_q8[0] = seq < 31u ? 0u : (seq < 37u ? 440u : 880u) << 8;
        f->note_on[0] = seq == 31u || seq == 37u;
        f->pitch_q8[1] = 220u << 8;
        f->note_on[1] = seq == 1u;
        prims = draw(f, &full);
    }
    /* No lookahead yet. Full form 640 x 240, no pen: lanes y 33..167 (150 / 330 of 1080 margins), 67 high; label
     * column to x 132; now line x 191..192 (30 percent); 2.98 px a block, a row 18 px. A5 (3 blocks old) x 184..199
     * across the now line, A4 (9 blocks old, 6 long) x 166..180; voice 1's A3 started 39 blocks ago, past the column. */
    CHECK(prims >= 4u, "prims %u", prims);
    CHECK(at(&full, 191, 60) == ACCENT && at(&full, 192, 60) == ACCENT && at(&full, 193, 60) != ACCENT, "now line");
    CHECK(at(&full, 191, 34) == ACCENT && at(&full, 191, 166) == ACCENT && at(&full, 191, 200) != ACCENT, "now line span");
    CHECK(count_in(&full, 184, 33, 190, 100, PRIMARY) > 0u, "sounding note bright, left of the now line");
    CHECK(count_in(&full, 194, 33, 200, 100, PRIMARY) > 0u, "sounding note crosses the now line");
    CHECK(count_in(&full, 164, 33, 178, 100, SECONDARY) > 0u, "past note dim");
    CHECK(count_in(&full, 140, 33, 180, 100, PRIMARY) == 0u, "past note not bright");
    yp = min_y(&full, 184, 190, 33, 100, PRIMARY);
    ys = min_y(&full, 164, 178, 33, 100, SECONDARY);
    CHECK(yp >= 0 && ys >= 0 && yp < ys, "higher pitch draws higher (%d < %d)", yp, ys);
    CHECK(count_in(&full, 0, 0, 132, 240, PRIMARY) + count_in(&full, 0, 0, 132, 240, SECONDARY) == 0u,
          "nothing in the label column");
    CHECK(count_in(&full, 203, 0, 640, 240, PRIMARY) + count_in(&full, 203, 0, 640, 240, SECONDARY) == 0u,
          "no lookahead: nothing right of the sounding note");
    CHECK(at(&full, 100, 99) == GRID && at(&full, 20, 99) != GRID, "lane divider from the label x");
    /* Lookahead: rows of 6 blocks, 3 blocks into the current one. Row 0 (A5, voice 0) starts 3 blocks from now: x 200
     * (a row 17 px); row 2 (A3, voice 1) 15 blocks from now: x 236. */
    f->seq = 41u;
    f->pitch_q8[0] = 880u << 8;
    f->note_on[0] = 0u;
    f->ahead_rows = 4u;
    f->ahead_row_q8 = 6u * 256u;
    f->ahead_phase_q8 = 3u * 256u;
    f->ahead_pitch_q8[0][0] = 880u << 8;
    f->ahead_pitch_q8[2][1] = 220u << 8;
    prims = draw(f, &full);
    CHECK(count_in(&full, 203, 33, 214, 100, PRIMARY) > 0u, "future note right of the now line");
    CHECK(count_in(&full, 237, 100, 250, 167, PRIMARY) > 0u, "lane 1 future note");
    CHECK(count_in(&full, 201, 100, 235, 167, PRIMARY) == 0u, "lane 1 nothing before its next note");
    /* Small form (TV voice strip, 1064 x 112): no margins or labels, now line x 265..266 (25 percent), 4.79 px a block. */
    f->seq = 42u;
    prims = draw(f, &small);
    CHECK(prims >= 3u, "small prims %u", prims);
    CHECK(at(&small, 265, 30) == ACCENT && at(&small, 266, 30) == ACCENT && at(&small, 267, 30) != ACCENT, "small now line");
    CHECK(count_in(&small, 240, 0, 264, 56, PRIMARY) > 0u, "small sounding note");
    CHECK(count_in(&small, 276, 0, 300, 56, PRIMARY) > 0u, "small future note");
    CHECK(count_in(&small, 70, 56, 95, 112, SECONDARY) > 0u, "small: the held A3, 41 blocks old, dim at its start x 70");
    CHECK(count_in(&small, 0, 0, 68, 112, PRIMARY) + count_in(&small, 0, 0, 68, 112, SECONDARY) == 0u,
          "small: nothing older than the history span");
    /* 8c4f (Johan: "tiny and compressed in the left side of the area"): a full lookahead reaches the right edge, at
     * 1080p (1064 x 112) and on a Retina Mac (2128 x 224, still the small form: now line at x 531..532). */
    f->seq = 43u;
    f->ahead_rows = SEL_VIZ_AHEAD_ROWS;
    for (seq = 0u; seq < SEL_VIZ_AHEAD_ROWS; seq++) {
        f->ahead_pitch_q8[seq][0] = (seq & 3u) == 0u ? (220u + seq * 8u) << 8 : 0u;
    }
    (void)draw(f, &small);
    reach_check(&small);
    shot_make(&retina, 2128u, 224u);
    f->seq = 44u;
    (void)draw(f, &retina);
    CHECK(at(&retina, 531, 100) == ACCENT && at(&retina, 532, 100) == ACCENT && at(&retina, 533, 100) != ACCENT,
          "retina strip: small-form now line");
    reach_check(&retina);
    /* A replayer without lookahead (SID, mixer kinds): the right side stays empty past the sounding note's row. */
    f->seq = 45u;
    f->ahead_rows = 0u;
    (void)draw(f, &small);
    CHECK(count_in(&small, 300, 0, 1064, 112, PRIMARY) + count_in(&small, 300, 0, 1064, 112, SECONDARY) == 0u,
          "small without lookahead: nothing far right of the now line");
    /* 8c4f (Johan, TV mode: "the beat markers looks fine to the right of the playhead to the left of it they are thin
     * lines"): past blocks are as wide as lookahead blocks. Small form 1064 x 112, two lanes of 56. Voice 0: a drum hit
     * every row (6 blocks) that sounds for one block only; voice 1: a held note from block 1000 with block 1020 never
     * drawn (the UI skipped it). At block 1040, 2 blocks into the row, lookahead: the drum in every row. A row is 28 px,
     * a block 23 (28 less the 5 px gap) on both sides of the now line (x 265..266); the hit 2 blocks ago is the lit one. */
    {
        int pw, pn, fw, fn, hw, hn;
        memset(f, 0, sizeof *f);
        f->voice_count = 2u;
        for (seq = 1000u; seq <= 1040u; seq++) {
            f->seq = seq;
            f->pitch_q8[0] = (seq - 1000u) % 6u == 0u ? 440u << 8 : 0u;
            f->note_on[0] = (uint8_t)((seq - 1000u) % 6u == 0u);
            f->pitch_q8[1] = 330u << 8;
            f->note_on[1] = (uint8_t)(seq == 1000u);
            if (seq == 1040u) {
                f->ahead_rows = 8u;
                f->ahead_row_q8 = 6u * 256u;
                f->ahead_phase_q8 = 2u * 256u;
                for (k = 0u; k < 8u; k++) {
                    f->ahead_pitch_q8[k][0] = 440u << 8;
                }
            }
            if (seq != 1020u) {
                (void)draw(f, &small);
            }
        }
        runs_of(&small, 0, 265 - 28, 0, 56, SECONDARY, &pw, &pn);
        runs_of(&small, 268, 1064, 0, 56, PRIMARY, &fw, &fn);
        printf("lanes small: past drum blocks %d, shortest %d px; future %d, shortest %d px\n", pn, pw, fn, fw);
        CHECK(pn >= 4 && fn >= 4, "drum blocks on both sides (past %d, future %d)", pn, fn);
        CHECK(pw >= fw - 1 && pw <= fw + 1, "past drum blocks %d px wide, future %d px: same width", pw, fw);
        runs_of(&small, 0, 265, 56, 112, SECONDARY, &hw, &hn);
        CHECK(hn == 1, "held note across a skipped block: one block, not %d", hn);
    }
    /* 8c4f (Johan, Mac build 12d, TV mode, his screenshot: "the beat markers are just thin lines now"): the strip he
     * sees is 616 x 156 device pixels (now line x 153..154, four lanes of 39) and his song has short rows, 1.92 blocks
     * (speed 2 near 130 BPM), 5 px. Blocks were one song row less the gap wide: 3 px on both sides. They are the
     * mockup's row wide (30 of 1064: 17 px here, 15 less the 2 px gap) whatever the song's row. Voice 0: a hit every
     * 4 rows (21 px apart, his beat markers), sounding one block; voice 1: a hit every row, which only has room for
     * 3 px each and must not merge into one bar. */
    {
        shot strip;
        int pw, pn, fw, fn, dw, dn;
        uint32_t row = 0u, prev = ~0u;
        shot_make(&strip, 616u, 156u);
        memset(f, 0, sizeof *f);
        f->voice_count = 4u;
        for (seq = 2000u; seq <= 2100u; seq++) {
            int fresh;
            row = (seq - 2000u) * 256u / 492u;
            fresh = row != prev;
            prev = row;
            f->seq = seq;
            f->pitch_q8[0] = fresh && (row & 3u) == 0u ? 440u << 8 : 0u;
            f->note_on[0] = (uint8_t)(f->pitch_q8[0] != 0u);
            f->pitch_q8[1] = fresh ? (330u + (row & 7u) * 20u) << 8 : 0u;
            f->note_on[1] = (uint8_t)fresh;
            f->ahead_rows = SEL_VIZ_AHEAD_ROWS;
            f->ahead_row_q8 = 492u;
            f->ahead_phase_q8 = (seq - 2000u) * 256u - row * 492u;
            for (k = 0u; k < SEL_VIZ_AHEAD_ROWS; k++) {
                f->ahead_pitch_q8[k][0] = ((row + 1u + k) & 3u) == 0u ? 440u << 8 : 0u;
                f->ahead_pitch_q8[k][1] = (330u + ((row + 1u + k) & 7u) * 20u) << 8;
            }
            (void)draw(f, &strip);
        }
        CHECK(at(&strip, 153, 20) == ACCENT && at(&strip, 154, 20) == ACCENT, "Johan's strip: now line at x 153..154");
        runs_of(&strip, 0, 153 - 17, 0, 39, SECONDARY, &pw, &pn);
        runs_of(&strip, 156, 616, 0, 39, PRIMARY, &fw, &fn);
        printf("lanes 616x156, 5 px rows: past beat blocks %d, shortest %d px; future %d, shortest %d px\n", pn, pw, fn, fw);
        CHECK(pn >= 4 && fn >= 10, "beat blocks on both sides (past %d, future %d)", pn, fn);
        CHECK(pw >= 14 && pw <= 16, "past beat blocks %d px wide, not the mockup's 15", pw);
        CHECK(fw >= 14 && fw <= 16, "future beat blocks %d px wide, not the mockup's 15", fw);
        runs_of(&strip, 156, 480, 39, 78, PRIMARY, &dw, &dn); /* the dense lane: 64 rows of 5 px end at x 495 */
        CHECK(dn >= 10 && dw >= 2 && dw <= 4, "dense lane: %d separate blocks, shortest %d px (want 3 px each, not merged)", dn, dw);
        free(strip.px);
    }
    free(retina.px);
    free(f);
    free(full.px);
    free(small.px);
    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
