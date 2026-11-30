/* Voice Lanes viz plugin (I1522-LOOK7, TV mockup tools/tv-mockup/index.html drawLanes): a piano roll, one lane per
 * voice (at most 12), each note a rounded bar at its pitch scrolling right to left into a "now" line. The frame carries
 * no future, so the history ends at the now line, which sits near the right edge (the mockup's 25-30 percent assumes
 * notes ahead of it; here that left 70 percent of the area empty, 8c4f): the sounding note bright with a glow, past notes
 * dim. A surface under 200 pixels high or wider than 4:1 (the TV Now Playing voice strip, 1064 x 112 at 1080p, 224 high
 * on a Retina Mac) draws the small form: 8 lanes, no labels, no margins. */
#include "viz/surface.h"

#include <stdio.h>

#define VL_HIST 128u /* blocks of history, a power of two: 2.56 s at 50 blocks per second */
#define VL_LANES 12u

/* The history, slot = seq % VL_HIST. Indexed by the frame's sequence so two readers (the Mac strip and the delayed TV
 * frame) write the same slot for the same block instead of interleaving. note: semitone + 1, 0 idle. */
static struct {
    uint32_t seq;
    uint16_t note[VL_LANES];
    uint8_t on[VL_LANES];
} vl_ring[VL_HIST];

/* 2^(k/12) in Q16, k = 1..11. */
static const uint32_t k_semi[11] = {69433u, 73562u, 77936u, 82570u, 87480u, 92682u, 98193u, 104032u, 110218u, 116772u, 123715u};

/* 12 * log2(Hz) of a 24.8 pitch, integer only; 0 for an idle voice. */
static uint16_t semitone(uint32_t pitch_q8) {
    uint32_t e = 0u, r, k = 0u;
    if (pitch_q8 == 0u) {
        return 0u;
    }
    while ((pitch_q8 >> e) > 1u) {
        e++;
    }
    r = e >= 16u ? pitch_q8 >> (e - 16u) : pitch_q8 << (16u - e);
    while (k < 11u && r >= k_semi[k]) {
        k++;
    }
    return (uint16_t)(e * 12u + k + 1u);
}

static void bar(sel_surface* s, int32_t x, int32_t y, int32_t w, int32_t h, int32_t rad, uint32_t px) {
    if (s->pen != NULL) {
        s->pen->round_rect(s->pen->ctx, x, y, w, h, rad, px);
    } else {
        vs_rect(s, x, y, w, h, px);
    }
}

static int slot_ok(uint32_t seq) { return seq != 0u && vl_ring[seq & (VL_HIST - 1u)].seq == seq; }

static uint32_t render(const sel_viz_frame* f, sel_surface* s, const sel_viz_colors* c) {
    const sel_viz_pen* pen = s->pen;
    uint32_t v, n, k, i, prims = 0;
    int32_t W = (int32_t)s->w, H = (int32_t)s->h, full, top, lh, x0, lab = 0, left, nowx, lo = 0xFFFF, hi = 0;
    uint32_t past, glow;
    vs_clear(s, c->background);
    if (f == NULL || f->seq == 0u || s->w < 16u || s->h < 8u) {
        return 0;
    }
    n = f->voice_count < VL_LANES ? f->voice_count : VL_LANES;
    vl_ring[f->seq & (VL_HIST - 1u)].seq = f->seq;
    for (v = 0; v < VL_LANES; v++) {
        vl_ring[f->seq & (VL_HIST - 1u)].note[v] = v < n ? semitone(f->pitch_q8[v]) : 0u;
        vl_ring[f->seq & (VL_HIST - 1u)].on[v] = v < n ? f->note_on[v] : 0u;
    }
    full = H >= 200 && W < 4 * H;
    if (!full && n > 8u) {
        n = 8u;
    }
    top = full ? H / 12 : 0;
    x0 = full ? W / 20 : 0;
    if (full && pen != NULL) {
        lab = pen->text_width(pen->ctx, "Channel 12", 0) + W / 60;
    }
    left = x0 + lab;
    nowx = W * (full ? 90 : 96) / 100; /* 2.56 s of history spans the area: ~500 px/s at 1080p, the mockup's speed */
    nowx = nowx < left + 16 ? left + 16 : nowx;
    past = pen != NULL ? pen->mix(pen->ctx, c->background, c->primary, 72u) : c->secondary; /* mockup: 0.28 alpha */
    glow = pen != NULL ? pen->mix(pen->ctx, c->background, c->primary, 90u) : c->grid;
    for (k = 0; k < VL_HIST; k++) { /* the pitch range on screen, at least an octave */
        uint32_t q = f->seq - k;
        for (v = 0; v < n && slot_ok(q); v++) {
            int32_t nt = vl_ring[q & (VL_HIST - 1u)].note[v];
            if (nt != 0) {
                lo = nt < lo ? nt : lo;
                hi = nt > hi ? nt : hi;
            }
        }
    }
    if (hi - lo < 12) {
        lo = hi > 12 ? hi - 12 : 0;
        hi = lo + 12;
    }
    lh = n > 0u ? (H - 2 * top) / (int32_t)n : 0;
    for (v = 0; v < n && lh > 2; v++) {
        int32_t y0 = top + (int32_t)v * lh, pad = full ? lh / 10 : 1, bh = lh * (full ? 30 : 45) / 100, start = -1, cur = 0;
        bh = bh < 2 ? 2 : bh;
        if (v > 0u) {
            vs_rect(s, x0, y0 - 1, W - 2 * x0, full ? 2 : 1, c->grid);
            prims++;
        }
        if (full && pen != NULL) {
            char name[16];
            (void)snprintf(name, sizeof name, "Channel %u", (unsigned)(v + 1u));
            prims += pen->draw_text(pen->ctx, x0, y0 + (lh - pen->line_h) / 2, lab - W / 60, name, pen->muted, 0) > 0u;
        }
        /* Oldest (i 0) to newest (i VL_HIST - 1); a note runs while its semitone holds and no new sample starts. The
         * pass at i == VL_HIST closes the run still sounding: the current note. */
        for (i = 0; i <= VL_HIST; i++) {
            uint32_t q = f->seq - (VL_HIST - 1u - i);
            int32_t nt = i < VL_HIST && slot_ok(q) ? vl_ring[q & (VL_HIST - 1u)].note[v] : 0;
            int on = i < VL_HIST && slot_ok(q) && vl_ring[q & (VL_HIST - 1u)].on[v];
            if (start >= 0 && (nt != cur || on)) {
                int32_t xa = left + (nowx - left) * start / (int32_t)VL_HIST;
                int32_t xb = left + (nowx - left) * (int32_t)i / (int32_t)VL_HIST;
                int32_t y = y0 + pad + (hi - cur) * (lh - 2 * pad - bh) / (hi - lo);
                int32_t rad = bh / 2, gap = full ? 2 : 1;
                xb = xb - xa < gap + 2 ? xa + gap + 2 : xb;
                if (i == VL_HIST) { /* the sounding note: a glow, then the bright bar */
                    int32_t g = full ? bh / 2 : 2, gr = xb - gap + g > nowx ? nowx : xb - gap + g; /* glow stops at now */
                    bar(s, xa - g, y - g, gr - (xa - g), bh + 2 * g, rad + g, glow);
                    prims++;
                }
                bar(s, xa, y, xb - xa - gap, bh, rad, i == VL_HIST ? c->primary : past);
                prims++;
                start = -1;
            }
            if (nt != 0 && start < 0) {
                start = (int32_t)i;
                cur = nt;
            }
        }
    }
    vs_rect(s, nowx - (full ? 1 : 0), top, full ? 2 : 1, H - 2 * top, c->accent);
    return prims + 1u;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    return vs_descriptor("Voice Lanes", "viz_lanes", render);
}
