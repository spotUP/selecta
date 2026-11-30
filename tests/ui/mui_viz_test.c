/* mui-viz-surface (MUI-P5-3) and mui-budget (MUI-P5-5), plan 2026-10-25-amiga-mui.md.
 * Usage: mui_viz_test surface|budget */
#include <stdio.h>
#include <string.h>

#include "mui_copper.h"
#include "mui_viz.h"

static int failures;
#define CHECK(cond, ...)                                \
    do {                                                \
        if (!(cond)) {                                  \
            failures++;                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

static uint32_t fake_calls;
static uint32_t fake_fmt_ok, fake_pitch_ok, fake_colors_ok;

/* Stands in for a viz plugin's VIZ_FRAME hook: asserts what the host hands over, draws one primary run. */
static uint32_t fake_render(const sel_viz_frame* f, sel_surface* s, const sel_viz_colors* c) {
    uint32_t x;
    (void)f;
    fake_calls++;
    fake_fmt_ok = s->fmt == SEL_PIX_INDEX8;
    fake_pitch_ok = s->pitch >= s->w;
    fake_colors_ok = c->primary == MUI_VIZ_PRIMARY && c->background == MUI_VIZ_BACKGROUND;
    for (x = 0; x < s->w; x++) {
        ((uint8_t*)s->pixels)[x] = (uint8_t)c->primary;
    }
    return 1u;
}

static int test_surface(void) {
    static const sel_tag hooks[] = {{SEL_VIZ_FRAME, (uintptr_t)fake_render}, {SEL_TAG_END, 0}};
    static const sel_tag desc[] = {{SEL_PLUGIN_TAGS, (uintptr_t)hooks}, {SEL_TAG_END, 0}};
    static const sel_tag bare[] = {{SEL_TAG_END, 0}};
    mui_viz v;
    sel_viz_frame f;
    uint32_t px[7 * 3];
    memset(&v, 0, sizeof v);
    memset(&f, 0, sizeof f);
    CHECK(mui_viz_bind(&v, bare) == 0, "descriptor without hook binds");
    CHECK(mui_viz_bind(&v, desc) == 1 && v.fn == fake_render, "hook not found");
    CHECK(mui_viz_fit(&v, 0, 3, 256) == 0, "empty size accepted");
    CHECK(mui_viz_fit(&v, 7, 3, 256) == 1, "fit 7x3");
    CHECK(v.surf.fmt == SEL_PIX_INDEX8 && v.surf.pitch >= v.surf.w, "surface fmt/pitch");
    v.palette[MUI_VIZ_BACKGROUND] = 0xFF000000u;
    v.palette[MUI_VIZ_PRIMARY] = 0xFF00FF00u;
    CHECK(mui_viz_render(&v, &f) == 1u && fake_calls == 1u && v.frames == 1u, "render did not run");
    CHECK(fake_fmt_ok && fake_pitch_ok && fake_colors_ok, "plugin saw a wrong surface or colours");
    mui_viz_expand(&v, px);
    CHECK(px[0] == 0xFF00FF00u && px[6] == 0xFF00FF00u && px[7] == 0xFF000000u, "expand through palette");
    mui_viz_release(&v);
    CHECK(mui_viz_render(&v, &f) == 0u && fake_calls == 1u, "released surface still renders");
    return failures;
}

/* Redraws allowed in one simulated second of 5 ms UI ticks. */
/* Stands in for viz_sidregs: draws only while the block carries a register feed. */
static uint32_t fake_sid_render(const sel_viz_frame* f, sel_surface* s, const sel_viz_colors* c) {
    (void)s;
    (void)c;
    return f->sid_chips != 0u ? 1u : 0u;
}

static const sel_tag* fake_find(uint32_t kind, const char* id) {
    static const char* const nm = "Fake Scope";
    static const sel_tag hooks_a[] = {{SEL_VIZ_FRAME, (uintptr_t)fake_render}, {SEL_VIZ_NAME, (uintptr_t)"Fake Scope"}, {SEL_TAG_END, 0}};
    static const sel_tag hooks_b[] = {{SEL_VIZ_FRAME, (uintptr_t)fake_render}, {SEL_TAG_END, 0}};
    static const sel_tag hooks_s[] = {{SEL_VIZ_FRAME, (uintptr_t)fake_sid_render}, {SEL_VIZ_NAME, (uintptr_t)"SID PatternScope"}, {SEL_TAG_END, 0}};
    static const sel_tag dsid[] = {{SEL_PLUGIN_TAGS, (uintptr_t)hooks_s}, {SEL_TAG_END, 0}};
    static const sel_tag da[] = {{SEL_PLUGIN_TAGS, (uintptr_t)hooks_a}, {SEL_TAG_END, 0}};
    static const sel_tag db[] = {{SEL_PLUGIN_TAGS, (uintptr_t)hooks_b}, {SEL_TAG_END, 0}};
    (void)nm;
    if (kind != SEL_PLUGIN_KIND_VIZ) {
        return NULL;
    }
    if (strcmp(id, "viz_scope") == 0) {
        return da;
    }
    if (strcmp(id, "viz_sidregs") == 0) {
        return dsid;
    }
    return strcmp(id, "viz_spectrum") == 0 ? db : NULL; /* viz_levels missing: skipped */
}

static int test_set(void) {
    mui_vizset s;
    mui_viz v;
    sel_uim_budget b;
    sel_viz_frame f;
    uint32_t px[6 * 2];
    uint32_t calls0;
    memset(&v, 0, sizeof v);
    memset(&f, 0, sizeof f);
    CHECK(sel_uim_budget_for(&b, "rgba32"), "budget");
    CHECK(mui_vizset_load(&s, fake_find, NULL) == 4u && s.n == 4u, "load found %u, want 4 (missing plugin skipped, Cover Art added)", s.n);
    CHECK(strcmp(s.name_[0], "Fake Scope") == 0 && strcmp(s.name_[1], "viz_spectrum") == 0 && strcmp(s.name_[2], "SID PatternScope") == 0 && strcmp(s.name_[3], "Cover Art") == 0 && s.name_[4] == NULL, "names");
    CHECK(mui_vizset_select(&s, "viz_spectrum") == 1 && s.sel == 1u, "select by id");
    CHECK(mui_vizset_select(&s, "viz_levels") == -1 && s.sel == 1u, "unknown id keeps selection");
    CHECK(mui_vizset_select(&s, "viz_cover") == 3 && s.fn[3] == NULL && strstr(mui_vizset_line(&s), "ui.desktop.viz viz_cover") != NULL, "cover entry"); /* I1386m */
    (void)mui_vizset_select(&s, "viz_spectrum");
    CHECK(mui_vizset_load(&s, fake_find, "viz_spectrum") == 4u && s.sel == 1u, "pref selects");
    CHECK(mui_vizset_line(&s) != NULL && strstr(mui_vizset_line(&s), "ui.desktop.viz viz_spectrum") != NULL, "pick line");
    CHECK(mui_vizset_load(&s, NULL, NULL) == 0u && mui_vizset_line(&s) == NULL, "no registry, no plugins");
    CHECK(mui_vizset_load(&s, fake_find, NULL) == 4u, "reload");
    calls0 = fake_calls;
    f.seq = 0;
    CHECK(mui_vizset_step(&s, &v, &f, &b, 1000u, 6u, 2u, 256, px) == 0 && fake_calls == calls0, "seq 0 rendered");
    CHECK(mui_vizset_step(&s, &v, NULL, &b, 1000u, 6u, 2u, 256, px) == 0 && fake_calls == calls0, "no frame rendered");
    f.seq = 1;
    CHECK(mui_vizset_step(&s, &v, &f, &b, 1000u, 6u, 2u, 256, px) == 1 && fake_calls == calls0 + 1u && v.frames >= 1u,
          "first new frame did not render (calls %u)", fake_calls - calls0);
    CHECK(mui_vizset_step(&s, &v, &f, &b, 1100u, 6u, 2u, 256, px) == 0 && fake_calls == calls0 + 1u, "same seq rendered twice");
    f.seq = 2;
    CHECK(mui_vizset_step(&s, &v, &f, &b, 1010u, 6u, 2u, 256, px) == 0 && fake_calls == calls0 + 1u, "budget did not gate (10 ms < 40 ms)");
    CHECK(mui_vizset_step(&s, &v, &f, &b, 1050u, 6u, 2u, 256, px) == 1 && fake_calls == calls0 + 2u, "frame after the interval did not render");
    /* SID PatternScope (I434j4): selectable by its id, draws only with a register feed. */
    CHECK(mui_vizset_select(&s, "viz_sidregs") == 2 && s.sel == 2u, "select viz_sidregs");
    CHECK(mui_vizset_line(&s) != NULL && strstr(mui_vizset_line(&s), "ui.desktop.viz viz_sidregs") != NULL, "sidregs pick line");
    /* 8c4f: SID Registers stays while a SID tune plays and falls back to the scope when a non-SID song starts. */
    CHECK(mui_vizset_offer(&s, 1u) == 0 && s.sel == 2u, "sidregs dropped while a SID tune plays");
    CHECK(mui_vizset_offer(&s, 0u) == 1 && s.sel == 0u, "sidregs kept with no SID tune");
    CHECK(mui_vizset_offer(&s, 0u) == 0 && s.sel == 0u, "scope refused with no SID tune");
    (void)mui_vizset_select(&s, "viz_sidregs");
    v.frames = 0;
    f.seq = 3;
    f.sid_chips = 0u;
    CHECK(mui_vizset_step(&s, &v, &f, &b, 2000u, 6u, 2u, 256, px) == 1 && v.frames == 0u, "no SID feed raised frames");
    f.seq = 4;
    f.sid_chips = 1u;
    CHECK(mui_vizset_step(&s, &v, &f, &b, 2100u, 6u, 2u, 256, px) == 1 && v.frames == 1u, "SID feed did not raise frames (%u)", v.frames);
    mui_viz_release(&v);
    return failures;
}

static uint32_t per_second(const sel_uim_budget* b, mui_redraw_kind k) {
    mui_gate g = {0, 0};
    uint32_t t, n = 0;
    for (t = 1000; t < 2000; t += 5) {
        n += (uint32_t)mui_gate_due(&g, mui_budget_interval_ms(b, k), t);
    }
    return n;
}

static int test_budget(void) {
    sel_uim_budget rgba, idx;
    CHECK(sel_uim_budget_for(&rgba, "rgba32") && sel_uim_budget_for(&idx, "index8"), "budgets");
    CHECK(per_second(&rgba, MUI_REDRAW_VIZ) == 25u, "rgba viz %u", per_second(&rgba, MUI_REDRAW_VIZ));
    CHECK(per_second(&rgba, MUI_REDRAW_GRID) == 25u, "rgba grid %u", per_second(&rgba, MUI_REDRAW_GRID));
    CHECK(per_second(&idx, MUI_REDRAW_VIZ) == 10u, "index8 viz %u", per_second(&idx, MUI_REDRAW_VIZ));
    CHECK(per_second(&idx, MUI_REDRAW_GRID) == 5u, "index8 grid %u", per_second(&idx, MUI_REDRAW_GRID));
    return failures;
}

/* mui-copper-tint (MUI-P5-8): row colours to copper entries, grid switch on and off. */
static int test_copper(void) {
    uint32_t px[4 * 4], rows[4];
    mui_copper_entry e[8];
    int i;
    for (i = 0; i < 16; i++) {
        px[i] = (i / 4 < 2) ? 0xFFFF0000u : 0xFF0000FFu; /* two red rows, two blue rows */
    }
    px[0] = 0xFF000000u; /* row 0 average: (0 + 3 * 255) / 4 = 191 red */
    mui_copper_row_colors(px, 4, 4, rows);
    CHECK(rows[0] == 0xBF0000u && rows[1] == 0xFF0000u && rows[3] == 0x0000FFu, "row colours %06x %06x %06x", rows[0], rows[1], rows[3]);
    CHECK(mui_copper_cover_list(rows, 4, 10, e, 8) == 3u, "entries merge equal lines");
    CHECK(e[0].y == 10 && e[0].rgb4 == 0xB00u && e[1].y == 11 && e[1].rgb4 == 0xF00u && e[2].y == 12 && e[2].rgb4 == 0x00Fu, "entry values");
    CHECK(mui_copper_grid_row_list(1, rows, 4, 20, e, 8) == 3u && e[0].y == 20, "grid tint on");
    CHECK(mui_copper_grid_row_list(0, rows, 4, 20, e, 8) == 0u, "grid tint off adds nothing");
    CHECK(mui_copper_cover_list(rows, 4, 0, e, 2) == 2u, "cap respected");
    return failures;
}

int main(int argc, char** argv) {
    int r = 1;
    if (argc > 1 && strcmp(argv[1], "surface") == 0) {
        r = test_surface();
    } else if (argc > 1 && strcmp(argv[1], "copper") == 0) {
        r = test_copper();
    } else if (argc > 1 && strcmp(argv[1], "set") == 0) {
        r = test_set();
    } else if (argc > 1 && strcmp(argv[1], "budget") == 0) {
        r = test_budget();
    }
    printf("%s\n", r == 0 ? "PASS" : "FAILED");
    return r == 0 ? 0 : 1;
}
