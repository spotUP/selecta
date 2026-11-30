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

int main(void) {
    const sel_tag* d = sel_plugin_entry(1u);
    sel_viz_frame* f = calloc(1, sizeof *f);
    shot full, small;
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
    /* Full form, no pen: top 20, left 32, now line at x 192, lanes 100 high. A5 runs x 167..190, A4 x 142..165. */
    CHECK(prims >= 5u, "prims %u", prims);
    CHECK(at(&full, 191, 60) == ACCENT && at(&full, 192, 60) == ACCENT, "now line");
    CHECK(count_in(&full, 168, 20, 190, 119, PRIMARY) > 0u, "sounding note bright");
    CHECK(count_in(&full, 143, 20, 164, 119, SECONDARY) > 0u, "past note dim");
    CHECK(count_in(&full, 143, 20, 164, 119, PRIMARY) == 0u, "past note not bright");
    CHECK(count_in(&full, 194, 20, 640, 118, BG) == (640u - 194u) * 98u, "nothing right of the now line");
    yp = min_y(&full, 168, 190, 20, 119, PRIMARY);
    ys = min_y(&full, 143, 164, 20, 119, SECONDARY);
    CHECK(yp >= 0 && ys >= 0 && yp < ys, "higher pitch draws higher (%d < %d)", yp, ys);
    CHECK(count_in(&full, 168, 121, 190, 220, PRIMARY) > 0u, "lane 1 sounding note");
    CHECK(at(&full, 100, 119) == GRID, "lane divider");
    /* Small form (TV voice strip): no margins, now line at a quarter of the width. */
    f->seq = 41u;
    prims = draw(f, &small);
    CHECK(prims >= 3u, "small prims %u", prims);
    CHECK(at(&small, 266, 30) == ACCENT, "small now line");
    CHECK(count_in(&small, 240, 0, 265, 56, PRIMARY) > 0u, "small sounding note");
    CHECK(count_in(&small, 268, 0, 1064, 112, ACCENT) == 0u, "small: nothing right of the now line");
    free(f);
    free(full.px);
    free(small.px);
    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
