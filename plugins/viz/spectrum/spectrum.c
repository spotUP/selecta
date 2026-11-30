/* Spectrum viz plugin (plan DUI-P4-11): one bar per band of the pump-side spectrum (43 Hz to 16 kHz, log spaced). */
#include "viz/surface.h"

static uint32_t render(const sel_viz_frame* f, sel_surface* s, const sel_viz_colors* c) {
    uint32_t b, prims = 0;
    int32_t x, bw, gap;
    vs_clear(s, c->background);
    if (f == NULL || f->seq == 0u || s->w < SEL_VIZ_BANDS || s->h < 4u) {
        return 0;
    }
    gap = vs_bar_gap(s, SEL_VIZ_BANDS);
    for (b = 0; b < SEL_VIZ_BANDS; b++) {
        vs_bar_span(s, SEL_VIZ_BANDS, gap, b, &x, &bw);
        prims += vs_bar(s, c, x, bw, f->band[b] * ((int32_t)s->h - 2) / 32768, -1, 0);
    }
    return prims;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    return vs_descriptor("Spectrum", "viz_spectrum", render);
}
