/* I1522-LOOK7: Voice Lanes (piano roll) surface test. Includes the plugin source and drives it through the descriptor's
 * VIZ_FRAME hook on hand-built frames in INDEX8 surfaces without a pen (the Amiga path): the sounding note bright left of
 * the now line, the earlier note dim further left and in a lower row (lower pitch), nothing right of the now line. */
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

/* The x extent of the note pixels (bright or dim) against the surface width: at least 60 percent. */
static void span_check(const shot* t) {
    int x, y, lo = -1, hi = -1;
    for (y = 0; y < (int)t->s.h; y++) {
        for (x = 0; x < (int)t->s.w; x++) {
            if (at(t, x, y) == PRIMARY || at(t, x, y) == SECONDARY) {
                lo = lo < 0 || x < lo ? x : lo;
                hi = x > hi ? x : hi;
            }
        }
    }
    printf("lanes %ux%u: dots x=%d..%d, span %d%% of width\n", (unsigned)t->s.w, (unsigned)t->s.h, lo, hi,
           lo < 0 ? 0 : (hi - lo + 1) * 100 / (int)t->s.w);
    CHECK(lo >= 0 && (hi - lo + 1) * 10 >= (int)t->s.w * 6, "%ux%u: notes span %d..%d, under 60%% of the width",
          (unsigned)t->s.w, (unsigned)t->s.h, lo, hi);
}

int main(void) {
    const sel_tag* d = sel_plugin_entry(1u);
    sel_viz_frame* f = calloc(1, sizeof *f);
    shot full, small, retina;
    uint32_t seq, prims = 0;
    int yp, ys;
    shot_make(&full, 640u, 240u);
    shot_make(&small, 1064u, 112u);
    CHECK(d != NULL && hook() != NULL && sel_plugin_entry(0u) == NULL, "descriptor");
    CHECK(strcmp((const char*)vs_hooks[0].value, "Voice Lanes") == 0 && vs_hooks[0].tag == SEL_VIZ_NAME, "plugin name");
    CHECK(draw(NULL, &full) == 0u, "no frame draws nothing");
    f->voice_count = 2u;
    for (seq = 1u; seq <= 40u; seq++) { /* voice 0: A4 for 20 blocks, then A5; voice 1: A3 held */
        f->seq = seq;
        f->pitch_q8[0] = (seq <= 20u ? 440u : 880u) << 8;
        f->note_on[0] = seq == 1u || seq == 21u;
        f->pitch_q8[1] = 220u << 8;
        f->note_on[1] = seq == 1u;
        prims = draw(f, &full);
    }
    /* Full form, no pen: top 20, left 32, now line at x 576 (90 percent), lanes 100 high, 4.25 px a block. A5 runs
     * x 491..573, A4 x 406..488 (its right end under the sounding note's glow). */
    CHECK(prims >= 5u, "prims %u", prims);
    CHECK(at(&full, 575, 60) == ACCENT && at(&full, 576, 60) == ACCENT, "now line");
    CHECK(count_in(&full, 492, 20, 573, 119, PRIMARY) > 0u, "sounding note bright");
    CHECK(count_in(&full, 407, 20, 475, 119, SECONDARY) > 0u, "past note dim");
    CHECK(count_in(&full, 407, 20, 488, 119, PRIMARY) == 0u, "past note not bright");
    CHECK(count_in(&full, 578, 20, 640, 118, BG) == (640u - 578u) * 98u, "nothing right of the now line");
    yp = min_y(&full, 492, 573, 20, 119, PRIMARY);
    ys = min_y(&full, 407, 475, 20, 119, SECONDARY);
    CHECK(yp >= 0 && ys >= 0 && yp < ys, "higher pitch draws higher (%d < %d)", yp, ys);
    CHECK(count_in(&full, 492, 121, 573, 220, PRIMARY) > 0u, "lane 1 sounding note");
    CHECK(at(&full, 100, 119) == GRID, "lane divider");
    /* Small form (TV voice strip): no margins, now line at 96 percent of the width. */
    f->seq = 41u;
    prims = draw(f, &small);
    CHECK(prims >= 3u, "small prims %u", prims);
    CHECK(at(&small, 1021, 30) == ACCENT, "small now line");
    CHECK(count_in(&small, 860, 0, 1015, 56, PRIMARY) > 0u, "small sounding note");
    CHECK(count_in(&small, 1022, 0, 1064, 112, PRIMARY) + count_in(&small, 1022, 0, 1064, 112, SECONDARY) == 0u,
          "small: nothing right of the now line");
    /* 8c4f (Johan: "tiny and compressed in the left side of the area"): with a full history the notes fill the strip,
     * at 1080p (1064 x 112) and on a Retina Mac (2128 x 224, still the small form: no labels, now line at 96 percent). */
    for (seq = 42u; seq <= 42u + VL_HIST; seq++) { /* a new note every 8 blocks, the whole history */
        f->seq = seq;
        f->pitch_q8[0] = (220u + (seq & 0x38u) * 8u) << 8;
        f->note_on[0] = (seq & 7u) == 0u;
        (void)draw(f, &small);
    }
    span_check(&small);
    shot_make(&retina, 2128u, 224u);
    (void)draw(f, &retina);
    CHECK(at(&retina, 2042, 100) == ACCENT && at(&retina, 2041, 100) != ACCENT, "retina strip: small-form now line");
    span_check(&retina);
    free(retina.px);
    free(f);
    free(full.px);
    free(small.px);
    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
