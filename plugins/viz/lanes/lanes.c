/* Voice Lanes viz plugin (I1522-LOOK7, 8c4f; TV mockup tools/tv-mockup/index.html drawLanes): a piano roll, one lane
 * per voice (at most 12), each note a rounded block one pattern row long at its pitch, scrolling right to left across a
 * "now" line at 30 percent of the width (25 in the small form). Left of it the history: the sounding note bright with a
 * glow, past notes dim. Right of it the notes still to come, from the replayer's lookahead (RP_VIZ_AHEAD, the frame's
 * ahead_* fields; tracker formats via libopenmpt); a replayer without one leaves the right side empty. Full form: lane
 * labels in a left column, margins of 150 / 330 of 1080 top and bottom. A surface under 200 pixels high or wider than
 * 4:1 (the TV Now Playing voice strip, 1064 x 112 at 1080p, 224 high on a Retina Mac) draws the small form: 8 lanes,
 * no labels, no margins. */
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

/* Draft geometry, scaled from the mockup's 1920 x 1080 (full) and 1064 x 112 (small) sizes. */
static uint32_t render(const sel_viz_frame* f, sel_surface* s, const sel_viz_colors* c) {
    const sel_viz_pen* pen = s->pen;
    uint32_t v, n, k, i, prims = 0, rows;
    int32_t W = (int32_t)s->w, H = (int32_t)s->h, full, top, bot, lh, x0, clip, nowx, ppb, rowpx, gap, pad, bh, rad, g;
    int32_t lo = 0xFFFF, hi = 0;
    uint32_t on_px, future, past, glow;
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
    rows = f->ahead_rows < SEL_VIZ_AHEAD_ROWS ? f->ahead_rows : SEL_VIZ_AHEAD_ROWS;
    top = full ? H * 150 / 1080 : 0;
    bot = full ? H * 330 / 1080 : 0;
    x0 = full ? W / 20 : 0;                  /* mockup: labels at x 96 of 1920 */
    clip = full ? x0 + W * 300 / 1920 : 0;   /* the label column: no note starts left of it */
    nowx = W * (full ? 30 : 25) / 100;
    ppb = full ? W * 256 * 7 / 1500 : W * 256 * 9 / 2000; /* px per block, Q8: 56 px/row x 8 rows/s at 1920 (30 small) */
    rowpx = rows > 0u ? (int32_t)((f->ahead_row_q8 * (uint32_t)ppb) >> 16) : ppb * 50 / 8 / 256;
    gap = full ? W * 8 / 1920 : W * 5 / 1064;
    gap = gap < 1 ? 1 : gap;
    rowpx = rowpx < gap + 2 ? gap + 2 : rowpx;
    on_px = pen != NULL ? pen->text : c->primary;
    future = pen != NULL ? pen->mix(pen->ctx, c->background, c->primary, 218u) : c->primary; /* mockup: 0.85 alpha */
    past = pen != NULL ? pen->mix(pen->ctx, c->background, c->primary, 72u) : c->secondary;  /* mockup: 0.28 alpha */
    glow = pen != NULL ? pen->mix(pen->ctx, c->background, c->primary, 90u) : c->grid;
    for (k = 0; k < VL_HIST; k++) { /* the pitch range on screen, history and lookahead, at least an octave */
        uint32_t q = f->seq - k;
        for (v = 0; v < n && slot_ok(q); v++) {
            int32_t nt = vl_ring[q & (VL_HIST - 1u)].note[v];
            if (nt != 0) {
                lo = nt < lo ? nt : lo;
                hi = nt > hi ? nt : hi;
            }
        }
    }
    for (k = 0; k < rows; k++) {
        for (v = 0; v < n && v < SEL_VIZ_AHEAD_VOICES; v++) {
            int32_t nt = semitone(f->ahead_pitch_q8[k][v]);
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
    lh = n > 0u ? (H - top - bot) / (int32_t)n : 0;
    pad = full ? H / 108 : (H / 37 < 1 ? 1 : H / 37);
    bh = full ? (H * 22 / 1080 < lh * 30 / 100 ? H * 22 / 1080 : lh * 30 / 100) : (lh * 45 / 100 > 4 ? lh * 45 / 100 : 4);
    bh = bh < 2 ? 2 : bh;
    pad = lh - 2 * pad - bh < 0 ? (lh - bh) / 2 : pad;
    rad = full ? H * 6 / 1080 : H * 3 / 112;
    rad = rad > bh / 2 ? bh / 2 : rad;
    g = full ? bh / 2 : 2;
    for (v = 0; v < n && lh > 2; v++) {
        int32_t y0 = top + (int32_t)v * lh, start = -1, cur = 0, span = lh - 2 * pad - bh;
        span = span < 0 ? 0 : span;
        if (v > 0u) {
            vs_rect(s, x0, y0 - 1, W - 2 * x0, full ? 2 : 1, c->grid);
            prims++;
        }
        if (full && pen != NULL) {
            char name[16];
            (void)snprintf(name, sizeof name, "Channel %u", (unsigned)(v + 1u));
            prims += pen->draw_text(pen->ctx, x0, y0 + (lh - pen->line_h) / 2, clip - x0 - gap, name, pen->muted, 0) > 0u;
        }
        /* Past: oldest (i 0) to newest (i VL_HIST - 1); a note runs while its semitone holds and no new sample starts.
         * Each note is a block one row long at its start, the width of a lookahead block (mockup drawLanes: every
         * block is ppr - gap wide, past ones only dimmer). How long the sample sounded does not shorten it: a drum
         * hit is silent after a block or two and drew as a 2 px sliver left of the now line while the same hit right
         * of it was a full row (8c4f, Johan: "to the left of it they are thin lines"). Only the lane's next note
         * starting inside the row ends a block sooner, so blocks never overlap. A missing slot (the UI skipped a
         * block: the engine's triple buffer keeps only the newest frame) continues the running note instead of
         * ending it and starting a second block mid-note. The pass at i == VL_HIST closes the run still sounding;
         * inside its first row it is the "on" note: bright, glowing, across the now line. */
        for (i = 0; i <= VL_HIST; i++) {
            uint32_t q = f->seq - (VL_HIST - 1u - i);
            int ok = i < VL_HIST && slot_ok(q);
            int32_t nt = ok ? vl_ring[q & (VL_HIST - 1u)].note[v] : (i < VL_HIST && start >= 0 ? cur : 0);
            int on = ok && vl_ring[q & (VL_HIST - 1u)].on[v];
            if (start >= 0 && (nt != cur || on)) {
                int32_t xa = nowx - (int32_t)(((VL_HIST - 1u - (uint32_t)start) * (uint32_t)ppb) >> 8);
                int32_t run = (int32_t)((((uint32_t)i - (uint32_t)start) * (uint32_t)ppb) >> 8);
                int32_t y = y0 + pad + (hi - cur) * span / (hi - lo);
                int lit = i == VL_HIST && nowx - xa < rowpx;
                int32_t w = (nt != 0 && run < rowpx ? run : rowpx) - gap; /* cut short only by the next note */
                w = w < 2 ? 2 : w;
                if (xa >= clip && xa < W) {
                    if (lit) {
                        bar(s, xa - g < 0 ? 0 : xa - g, y - g, w + 2 * g - (xa - g < 0 ? g - xa : 0), bh + 2 * g, rad + g, glow);
                        prims++;
                    }
                    bar(s, xa, y, xa + w > W ? W - xa : w, bh, rad, lit ? on_px : past);
                    prims++;
                }
                start = -1;
            }
            if (nt != 0 && start < 0) {
                start = (int32_t)i;
                cur = nt;
            }
        }
        /* Future: the replayer's upcoming rows (RP_VIZ_AHEAD); row k starts (k + 1) * row - phase blocks from now. */
        for (k = 0; k < rows && v < SEL_VIZ_AHEAD_VOICES; k++) {
            int32_t nt = semitone(f->ahead_pitch_q8[k][v]);
            int32_t xa = nowx + (int32_t)((((k + 1u) * f->ahead_row_q8 - (f->ahead_phase_q8 < f->ahead_row_q8 ? f->ahead_phase_q8 : f->ahead_row_q8)) * (uint64_t)ppb) >> 16);
            if (xa >= W) {
                break;
            }
            if (nt != 0) {
                int32_t w = rowpx - gap;
                bar(s, xa, y0 + pad + (hi - nt) * span / (hi - lo), xa + w > W ? W - xa : w, bh, rad, future);
                prims++;
            }
        }
    }
    vs_rect(s, nowx - 1, top, 2, H - top - bot, pen != NULL ? pen->mix(pen->ctx, c->background, pen->text, 140u) : c->accent);
    return prims + 1u;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    return vs_descriptor("Voice Lanes", "viz_lanes", render);
}
