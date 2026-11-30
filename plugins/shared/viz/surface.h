/* Pixel helpers of the viz plugins (plan DUI-P4-11): clear, rectangle and line on a sel_surface in either pixel format,
 * plus the plugin descriptor boilerplate. Integer only; every call clips to the surface. Header-only so each viz plugin
 * stays one translation unit. */
#ifndef SELECTA_SHARED_VIZ_SURFACE_H
#define SELECTA_SHARED_VIZ_SURFACE_H

#include <selecta/plugin.h>
#include <selecta/viz.h>

static inline void vs_put(sel_surface* s, int32_t x, int32_t y, uint32_t px) {
    if (x < 0 || y < 0 || (uint32_t)x >= s->w || (uint32_t)y >= s->h) {
        return;
    }
    if (s->fmt == SEL_PIX_INDEX8) {
        ((uint8_t*)s->pixels)[(uint32_t)y * s->pitch + (uint32_t)x] = (uint8_t)px;
    } else {
        ((uint32_t*)(void*)((uint8_t*)s->pixels + (uint32_t)y * s->pitch))[x] = px;
    }
}

static inline void vs_rect(sel_surface* s, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t px) {
    int32_t i, j;
    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) {
            vs_put(s, x + i, y + j, px);
        }
    }
}

static inline void vs_clear(sel_surface* s, uint32_t px) {
    vs_rect(s, 0, 0, (int32_t)s->w, (int32_t)s->h, px);
}

/* Bresenham line. */
static inline void vs_line(sel_surface* s, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t px) {
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int32_t dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy;
    for (;;) {
        int32_t e2;
        vs_put(s, x0, y0, px);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

/* The descriptor every viz plugin returns from its entry: name, render hook, id. */
static sel_tag vs_hooks[3];
static sel_tag vs_desc[5];

static inline const sel_tag* vs_descriptor(const char* name, const char* id, sel_viz_render_fn render) {
    vs_hooks[0].tag = SEL_VIZ_NAME;
    vs_hooks[0].value = (uintptr_t)name;
    vs_hooks[1].tag = SEL_VIZ_FRAME;
    vs_hooks[1].value = SEL_TAG_FN(render);
    vs_hooks[2].tag = SEL_TAG_END;
    vs_hooks[2].value = 0;
    vs_desc[0].tag = SEL_PLUGIN_KIND;
    vs_desc[0].value = SEL_PLUGIN_KIND_VIZ;
    vs_desc[1].tag = SEL_PLUGIN_ID;
    vs_desc[1].value = (uintptr_t)id;
    vs_desc[2].tag = SEL_PLUGIN_VERSION;
    vs_desc[2].value = 1;
    vs_desc[3].tag = SEL_PLUGIN_TAGS;
    vs_desc[3].value = (uintptr_t)vs_hooks;
    vs_desc[4].tag = SEL_TAG_END;
    vs_desc[4].value = 0;
    return vs_desc;
}

/* 8c4f: bar layout shared by Levels and Spectrum: the bars span the whole surface width, edge to edge, every gap the
 * same (Johan 2026-11-30: "it's not fullwidth in the component"; the capped, centred group of c3454a6bf is gone). Gap:
 * plain surface (no pen: MUI, tests) 2 px, with the host pen (desktop, TV) a tenth of a bar slot, 2..16 px, so the bars cover >= 90%; 0 when the
 * bars would vanish. */
static inline int32_t vs_bar_gap(const sel_surface* s, uint32_t n) {
    int32_t slot = (int32_t)s->w / (int32_t)n, gap = 2;
    if (s->pen != NULL) {
        gap = slot / 10 < 2 ? 2 : slot / 10 > 16 ? 16 : slot / 10;
    }
    return slot - gap < 1 ? 0 : gap;
}

/* 8c4f: left edge and width of bar `i` of `n` with gap `gap` (vs_bar_gap): bar 0 starts at x 0, the last ends at the
 * right edge; the integer remainder spreads over the bars (widths differ by at most 1). */
static inline void vs_bar_span(const sel_surface* s, uint32_t n, int32_t gap, uint32_t i, int32_t* x, int32_t* bw) {
    int32_t w = (int32_t)s->w + gap;
    *x = (int32_t)i * w / (int32_t)n;
    *bw = ((int32_t)i + 1) * w / (int32_t)n - gap - *x;
    *bw = *bw < 1 ? 1 : *bw;
}

/* 8c4f: one bar of height `hgt` from the bottom, peak tick at height `ph` (< 0: none). Plain surface: grid track
 * (`track` set) or baseline, primary fill, accent tick, as before. With the pen: no track slab, a rounded bar shaded
 * from a dim primary at the bottom to full primary at the top of the area, a light rounded peak cap. Returns the
 * primitives drawn. */
static inline uint32_t vs_bar(sel_surface* s, const sel_viz_colors* c, int32_t x, int32_t bw, int32_t hgt, int32_t ph, int track) {
    const sel_viz_pen* p = s->pen;
    int32_t h = (int32_t)s->h, y, step;
    if (p == NULL) {
        if (track) {
            vs_rect(s, x, 0, bw, h, c->grid);
        } else {
            vs_rect(s, x, h - 1, bw, 1, c->grid);
        }
        vs_rect(s, x, h - (track ? 0 : 1) - hgt, bw, hgt, c->primary);
        if (ph >= 0) {
            vs_rect(s, x, h - ph - 1, bw, 1, c->accent);
        }
        return ph >= 0 ? 3u : 2u;
    }
    {
        int32_t rad = bw / 2 < p->radius / 2 ? bw / 2 : p->radius / 2;
        uint32_t dim = p->mix(p->ctx, c->primary, c->background, 150u);
        step = h / 48 > 2 ? h / 48 : 2;
        p->round_rect(p->ctx, x, h - 1, bw, 1, 0, p->mix(p->ctx, c->background, c->primary, 40u)); /* faint floor */
        if (hgt > 0) {
            p->round_rect(p->ctx, x, h - hgt, bw, hgt, rad, p->mix(p->ctx, dim, c->primary, (uint32_t)(hgt * 256 / h)));
            for (y = h - step; y > h - hgt + rad; y -= step) { /* shade the body, top rounded part keeps the bar tone */
                p->round_rect(p->ctx, x, y, bw, step, 0, p->mix(p->ctx, dim, c->primary, (uint32_t)((h - y) * 256 / h)));
            }
        }
        if (ph >= 0) {
            int32_t cap = h / 60 > 3 ? h / 60 : 3;
            p->round_rect(p->ctx, x, h - ph - cap - 2, bw, cap, cap / 2, p->mix(p->ctx, c->primary, p->text, 160u));
        }
        return 3u;
    }
}

#endif /* SELECTA_SHARED_VIZ_SURFACE_H */
