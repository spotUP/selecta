#include "mui_aa.h"

#include <selecta/uimodel/cols.h>
#include <string.h>

static int isqrt(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) {
        r++;
    }
    return r;
}

int mui_aa_truecolour(int depth, int have_p96, int have_cgx) {
    return depth >= 15 && (have_p96 || have_cgx);
}

int mui_aa_round_inset(int w, int h, int r, int y) {
    int dy2, half;
    if (w <= 0 || h <= 0 || y < 0 || y >= h) {
        return 0;
    }
    if (r > h / 2) {
        r = h / 2;
    }
    if (r > w / 2) {
        r = w / 2;
    }
    if (r <= 0) {
        return 0;
    }
    if (y >= h - r) {
        y = h - 1 - y; /* mirror the bottom rows onto the top */
    }
    if (y >= r) {
        return 0;
    }
    /* Row centre at distance (r - y - 0.5) above the circle centre, doubled to stay integer: d = 2r - 2y - 1. */
    dy2 = 2 * r - 2 * y - 1;
    half = isqrt(4 * r * r - dy2 * dy2); /* twice the half chord */
    return r - (half + 1) / 2;
}

int mui_aa_ramp_index(int coverage, int steps) {
    if (steps < 2) {
        return 0;
    }
    if (coverage < 0) {
        coverage = 0;
    }
    if (coverage > 255) {
        coverage = 255;
    }
    return (coverage * (steps - 1) + 127) / 255;
}

uint32_t mui_aa_ramp_rgb(uint32_t fg, uint32_t bg, int steps, int i) {
    uint32_t out = 0;
    int sh;
    if (steps < 2) {
        return bg;
    }
    if (i < 0) {
        i = 0;
    }
    if (i > steps - 1) {
        i = steps - 1;
    }
    for (sh = 16; sh >= 0; sh -= 8) {
        int f = (int)((fg >> sh) & 0xFFu);
        int b = (int)((bg >> sh) & 0xFFu);
        out |= (uint32_t)(b + (f - b) * i / (steps - 1)) << sh;
    }
    return out;
}

uint32_t mui_aa_pressed_rgb(uint32_t face) {
    uint32_t out = 0;
    int sh;
    uint32_t lum = ((face >> 16) & 0xFFu) * 2126u / 10u + ((face >> 8) & 0xFFu) * 7152u / 10u + (face & 0xFFu) * 722u / 10u;
    int light = lum > 128000u; /* lum runs 0..255000 */
    for (sh = 16; sh >= 0; sh -= 8) {
        int c = (int)((face >> sh) & 0xFFu);
        c = light ? c * 4 / 5 : c + (255 - c) / 5;
        out |= (uint32_t)c << sh;
    }
    return out;
}

static uint32_t g_state_calls;

uint32_t mui_aa_state_calls(void) {
    return g_state_calls;
}

uint32_t mui_aa_state_rgb(const uint32_t* token, uint32_t face, int state) {
    g_state_calls++;
    switch (state) {
    case MUI_AA_HOVER:
        return token[SEL_GUI_TOKEN_SURFACE_HOVER];
    case MUI_AA_PRESSED:
    case MUI_AA_SELECTED:
        return token[SEL_GUI_TOKEN_SURFACE_PRESSED];
    default:
        return face;
    }
}

uint32_t mui_aa_text_rgb(const uint32_t* token, uint32_t text, int state) {
    g_state_calls++;
    return state == MUI_AA_DISABLED ? token[SEL_GUI_TOKEN_TEXT_DISABLED] : text;
}

void mui_aa_button_rgb(const uint32_t* token, int role, int state, uint32_t* face, uint32_t* text) {
    uint32_t f, t;
    if (role == MUI_AA_ROLE_ACCENT) {
        f = token[SEL_GUI_TOKEN_ACCENT];
        t = token[SEL_GUI_TOKEN_ACCENT_TEXT];
        /* The accent face keeps its colour on hover and press (no accent hover token); the press shows as the pressed token. */
        f = state == MUI_AA_PRESSED || state == MUI_AA_SELECTED ? mui_aa_state_rgb(token, f, state) : f;
    } else if (role == MUI_AA_ROLE_TOGGLE) {
        /* AACheck as the desktop d_checkbox: checked = ACCENT box with an ACCENT_TEXT check, unchecked = SURFACE box (hover shows the hover token). */
        f = state == MUI_AA_SELECTED ? token[SEL_GUI_TOKEN_ACCENT] : mui_aa_state_rgb(token, token[SEL_GUI_TOKEN_SURFACE], state);
        t = token[SEL_GUI_TOKEN_ACCENT_TEXT];
    } else if (role == MUI_AA_ROLE_GHOST) {
        /* Ghost sits on the panel (MUI_TH_PANEL = SURFACE in mui_theme.c); only a selected door is raised. */
        f = token[SEL_GUI_TOKEN_SURFACE];
        t = token[SEL_GUI_TOKEN_TEXT];
        f = state == MUI_AA_SELECTED ? token[SEL_GUI_TOKEN_SURFACE_RAISED] : mui_aa_state_rgb(token, f, state == MUI_AA_DISABLED ? MUI_AA_NORMAL : state);
    } else if (role == MUI_AA_ROLE_TAB) {
        /* I685w run 6: AATabs as the Mac Home filter chips: the active chip is an ACCENT face with ACCENT_TEXT, the others a raised chip in TEXT. */
        if (state == MUI_AA_SELECTED || state == MUI_AA_PRESSED) {
            f = token[SEL_GUI_TOKEN_ACCENT];
            t = token[SEL_GUI_TOKEN_ACCENT_TEXT];
        } else {
            f = mui_aa_state_rgb(token, token[SEL_GUI_TOKEN_SURFACE_RAISED], state);
            t = token[SEL_GUI_TOKEN_TEXT];
        }
    } else {
        f = mui_aa_state_rgb(token, token[SEL_GUI_TOKEN_SURFACE_RAISED], state);
        t = token[SEL_GUI_TOKEN_TEXT];
    }
    *face = f;
    *text = mui_aa_text_rgb(token, t, state);
}

int mui_aa_ramp_pens(int kind, const uint32_t* token, uint32_t fg, uint32_t bg, uint32_t* out) {
    int i;
    if (kind == MUI_AA_RAMP_AGA) {
        out[0] = bg;
        out[1] = token[SEL_GUI_TOKEN_TEXT_DISABLED];
        out[2] = token[SEL_GUI_TOKEN_TEXT_MUTED];
        out[3] = token[SEL_GUI_TOKEN_TEXT];
        return 4;
    }
    if (kind == MUI_AA_RAMP_RTG) {
        for (i = 0; i < MUI_AA_RAMP_MAX; i++) {
            out[i] = mui_aa_ramp_rgb(fg, bg, MUI_AA_RAMP_MAX, i);
        }
        return MUI_AA_RAMP_MAX;
    }
    return 0;
}

int mui_aa_ramp_slot(int kind, int coverage) {
    if (coverage < 0) {
        coverage = 0;
    }
    if (coverage > 255) {
        coverage = 255;
    }
    if (kind == MUI_AA_RAMP_AGA) {
        return coverage / 64;
    }
    return kind == MUI_AA_RAMP_RTG ? mui_aa_ramp_index(coverage, MUI_AA_RAMP_MAX) : 0;
}

int mui_aa_font_px(int screen_rows, int screen_cols) {
    (void)screen_cols;
    return screen_rows <= 256 ? 0 : screen_rows <= 600 ? 13 : screen_rows <= 800 ? 15 : 17;
}

int mui_aa_screen_font(int font_px, mui_aa_screen_font_t* out) {
    static const int sizes[] = {24, 18, 15, 13, 11, 9};
    unsigned i = 0;
    if (font_px <= 0 || out == NULL) {
        return 0;
    }
    while (i + 1 < sizeof sizes / sizeof sizes[0] && sizes[i] > font_px + 1) {
        i++;
    }
    out->name = "helvetica.font";
    out->ysize = sizes[i];
    return 1;
}

int mui_aa_tier(int screen_rows) {
    return screen_rows <= 256 ? MUI_AA_TIER_S : screen_rows <= 600 ? MUI_AA_TIER_M : screen_rows <= 800 ? MUI_AA_TIER_L : MUI_AA_TIER_XL;
}

int mui_aa_rows(int px, int aspect_q8) {
    int a = aspect_q8 < 256 ? 256 : aspect_q8;
    int r = (px * 256 + a / 2) / a;
    return r < 1 ? 1 : r;
}

void mui_aa_metrics_aspect(int font_px, int aspect_q8, mui_aa_metrics_t* out) {
    int small = font_px <= 0;
    int tight = small && aspect_q8 > 256; /* 640x256 PAL: tall pixels and 256 rows */
    out->font_px = small ? 8 : font_px;
    out->pad_x = tight ? 4 : small ? 6 : 10;
    out->pad_y = small ? mui_aa_rows(3, aspect_q8) : 6;
    /* I667m (design 3.11): the one icon table, by tier font: S 12, M 18, L 20, XL 24 (desktop icon:text about 1.4). */
    out->icon_px = tight ? 16 : small ? 12 : font_px <= 13 ? 18 : font_px <= 15 ? 20 : 24; /* I949e2: tight tier = the baked 16x8 set */
    out->icon_gap = tight ? 4 : 6;
    out->icon_h = mui_aa_rows(out->icon_px, aspect_q8); /* tight: 16 -> 8, the 16x8 body */
    out->radius = small ? 4 : 6;
    out->check_px = small ? 12 : 16;
    out->check_h = mui_aa_rows(out->check_px, aspect_q8);
    out->height = small ? out->font_px + 2 * out->pad_y : (out->font_px > out->icon_px ? out->font_px : out->icon_px) + 2 * out->pad_y;
    out->aspect_q8 = aspect_q8 < 256 ? 256 : aspect_q8;
}

void mui_aa_metrics(int font_px, mui_aa_metrics_t* out) {
    mui_aa_metrics_aspect(font_px, 256, out);
}

static uint32_t g_aspect_calls;

int mui_pixel_aspect_q8(int res_x, int res_y) {
    int q;
    g_aspect_calls++;
    if (res_x <= 0 || res_y <= 0) {
        return 256;
    }
    q = (int)(((long)res_y * 256L + res_x / 2) / res_x);
    return q < 256 ? 256 : q > 512 ? 512 : q;
}

uint32_t mui_pixel_aspect_calls(void) {
    return g_aspect_calls;
}

int mui_aa_check_plan(const uint32_t* token, const mui_aa_metrics_t* m, int state, mui_aa_check_op_t* out) {
    int r = (int)token[SEL_GUI_TOKEN_RADIUS_SMALL], line = m->check_px >= 16 ? 2 : 1, n = 0;
    uint32_t face, ink;
    if (m->check_px < 16) {
        r /= 2;
    }
    mui_aa_button_rgb(token, MUI_AA_ROLE_TOGGLE, state, &face, &ink);
    out[n].inset = 0, out[n].radius = 0, out[n++].rgb = token[SEL_GUI_TOKEN_SURFACE];
    if (state == MUI_AA_SELECTED) {
        out[n].inset = 0, out[n].radius = r, out[n++].rgb = face;
        return n;
    }
    out[n].inset = 0, out[n].radius = r, out[n++].rgb = state == MUI_AA_DISABLED ? token[SEL_GUI_TOKEN_TEXT_DISABLED] : token[SEL_GUI_TOKEN_TEXT_MUTED];
    out[n].inset = line, out[n].radius = r > line ? r - line : 0, out[n++].rgb = face;
    return n;
}

int mui_aa_tone_token(int tone) {
    return tone == MUI_AA_TONE_MUTED ? SEL_GUI_TOKEN_TEXT_MUTED : SEL_GUI_TOKEN_TEXT;
}

int mui_aa_tone_font_px(int tone, int base_px) {
    if (base_px > 0 && tone == MUI_AA_TONE_HEADING) {
        return base_px * MUI_AA_HEADING_FACTOR;
    }
    return tone == MUI_AA_TONE_TITLE && base_px > 0 ? base_px + MUI_AA_TITLE_EXTRA_PX : base_px;
}

int mui_aa_align_x(int align, int w, int cw) {
    int x = align == MUI_AA_ALIGN_CENTRE ? (w - cw) / 2 : align == MUI_AA_ALIGN_RIGHT ? w - cw : 0;
    return x > 0 ? x : 0;
}

int mui_aa_btn_content_x(int align, int w, int cw, int pad_x) {
    return pad_x + mui_aa_align_x(align, w - 2 * pad_x, cw);
}

int mui_aa_btn_text_room(int w, int pad_x, int icon_px, int icon_gap, int has_icon) {
    int room = w - 2 * pad_x - (has_icon ? icon_px + icon_gap : 0);
    return room > 0 ? room : 0;
}

int mui_aa_text_fit(const char* s, int max_w, mui_aa_width_fn width, void* ctx, char* out, int cap) {
    int len = (int)strlen(s), n, dots_w;
    static const char dots[] = "...";
    if (cap <= 0) {
        return 0;
    }
    if (width(ctx, s, len) <= max_w) {
        n = len < cap - 1 ? len : cap - 1;
        memcpy(out, s, (size_t)n);
        out[n] = '\0';
        return n;
    }
    dots_w = width(ctx, dots, 3);
    out[0] = '\0';
    if (dots_w > max_w || cap < 4) {
        return 0;
    }
    for (n = len - 1; n > 0; n--) {
        if (n > cap - 4) {
            continue;
        }
        if (width(ctx, s, n) + dots_w <= max_w) {
            break;
        }
    }
    memcpy(out, s, (size_t)n);
    memcpy(out + n, dots, 4);
    return n + 3;
}

int mui_aa_panel_token(int role) {
    return role == MUI_AA_PANEL_SURFACE ? SEL_GUI_TOKEN_SURFACE : role == MUI_AA_PANEL_RAISED ? SEL_GUI_TOKEN_SURFACE_RAISED : SEL_GUI_TOKEN_PANEL;
}

uint32_t mui_aa_panel_rgb(const uint32_t* token, int role) {
    return token[mui_aa_panel_token(role)];
}

int mui_aa_panel_radius(const uint32_t* token, int font_px) {
    int r = (int)token[SEL_GUI_TOKEN_RADIUS_LARGE];
    return font_px <= 0 ? r / 2 : r;
}

int mui_aa_panel_spacing(const uint32_t* token) {
    return (int)token[SEL_GUI_TOKEN_SPACING];
}

void mui_aa_panel_pad(const uint32_t* token, int aspect_q8, int* pad_x, int* pad_y) {
    int sp = mui_aa_panel_spacing(token) * MUI_AA_PANEL_PAD_UNITS;
    /* I949e2 (answer 4): on tall pixels the group spacing packs: half across, the same length counted in rows down. Square: unchanged. */
    *pad_x = aspect_q8 > 256 ? sp / 2 : sp;
    *pad_y = mui_aa_rows(sp, aspect_q8);
}

void mui_aa_panel_role_pad(int role, int* pad_x, int* pad_y) {
    /* I685w run 6: a Surface card sits inside a card (Mac: the sidebar's "Create your first playlist" box, 12 px against the 24 px
     * of the outer card), so its pad is half the card pad. Panel and Raised keep the full pad. */
    if (role == MUI_AA_PANEL_SURFACE) {
        *pad_x /= 2;
        *pad_y /= 2;
    }
}

void mui_aa_panel_gap(const uint32_t* token, int aspect_q8, int role, int* gap_x, int* gap_y) {
    /* I685w run 6: spacing scale 8 / 16 / 24. Inside a card (Raised, Surface) children sit one unit apart; on the page (Panel role) the
     * cards sit two units apart; the card pad is three (mui_aa_panel_pad). */
    int sp = mui_aa_panel_spacing(token) * (role == MUI_AA_PANEL_PANEL ? MUI_AA_PAGE_GAP_UNITS : MUI_AA_CARD_GAP_UNITS);
    *gap_x = aspect_q8 > 256 ? sp / 2 : sp;
    *gap_y = mui_aa_rows(sp, aspect_q8);
}

static uint32_t g_slider_calls;

uint32_t mui_aa_slider_calls(void) {
    return g_slider_calls;
}

void mui_aa_slider_metrics(int font_px, int aspect_q8, mui_aa_slider_t* out) {
    g_slider_calls++;
    /* I965: vertical sizes count in rows (mui_aa_rows) at the screen aspect, so a 2x-tall pixel counts as two; square (256): unchanged. */
    out->track_h = font_px <= 0 ? mui_aa_rows(2, aspect_q8) : 6; /* I685w run 6: the Mac track reads about 6 px; 4 looked like a hairline on rig 2 */
    out->radius = out->track_h / 2;
    out->min_w = 80;
    out->height = font_px <= 0 ? mui_aa_rows(12, aspect_q8) : font_px < 15 ? 16 : font_px < 17 ? 18 : 20; /* hit height; only the track and fill are drawn */
}

void mui_aa_slider_rgb(const uint32_t* token, int state, uint32_t* track, uint32_t* fill) {
    g_slider_calls++;
    if (track != NULL) {
        *track = token[SEL_GUI_TOKEN_TRACK];
    }
    if (fill != NULL) {
        *fill = state == MUI_AA_DISABLED ? token[SEL_GUI_TOKEN_TEXT_DISABLED] : token[SEL_GUI_TOKEN_ACCENT];
    }
}

int mui_aa_slider_fill_w(int w, long value, long lo, long hi) {
    long span = hi - lo;
    g_slider_calls++;
    if (span <= 0 || w <= 0 || value <= lo) {
        return 0;
    }
    return value >= hi ? w : (int)(((long)w * (value - lo) + span / 2) / span);
}

long mui_aa_slider_value_at(int w, int x, long lo, long hi) {
    long span = hi - lo, v;
    g_slider_calls++;
    if (w <= 0 || span <= 0 || x <= 0) {
        return lo;
    }
    if (x >= w) {
        return hi;
    }
    v = lo + ((long)x * span + w / 2) / w;
    return v > hi ? hi : v;
}

int mui_aa_slider_plan(const uint32_t* token, const mui_aa_slider_t* m, int state, int w, int h, long value, long lo, long hi, mui_aa_slider_op_t* out) {
    int n = 0, ty = (h - m->track_h) / 2;
    uint32_t track, fill;
    int fw = mui_aa_slider_fill_w(w, value, lo, hi);
    mui_aa_slider_rgb(token, state, &track, &fill);
    out[n].kind = MUI_AA_SLIDER_ERASE;
    out[n].x = 0;
    out[n].y = 0;
    out[n].w = w;
    out[n].h = h;
    out[n].radius = 0;
    out[n++].rgb = 0;
    out[n].kind = MUI_AA_SLIDER_TRACK;
    out[n].x = 0;
    out[n].y = ty;
    out[n].w = w;
    out[n].h = m->track_h;
    out[n].radius = m->radius;
    out[n++].rgb = track;
    if (fw > 0) {
        out[n].kind = MUI_AA_SLIDER_FILL;
        out[n].x = 0;
        out[n].y = ty;
        out[n].w = fw;
        out[n].h = m->track_h;
        out[n].radius = m->radius;
        out[n++].rgb = fill;
    }
    return n;
}

/* I739: the partial draw of a value change. Same pills as the full plan, no erase of the box: the pixels that stay track or stay fill are
 * never cleared, so the bar does not blink on each tick. Nothing to paint (0 ops) when the fill width did not change. */
static uint32_t g_slider_partial;

uint32_t mui_aa_slider_partial_count(void) {
    return g_slider_partial;
}

int mui_aa_slider_update_plan(const uint32_t* token, const mui_aa_slider_t* m, int state, int w, int h, int prev_fw, long value, long lo, long hi,
                              mui_aa_slider_op_t* out) {
    int n = 0, ty = (h - m->track_h) / 2;
    uint32_t track, fill;
    int fw = mui_aa_slider_fill_w(w, value, lo, hi);
    if (fw == prev_fw) {
        return 0;
    }
    mui_aa_slider_rgb(token, state, &track, &fill);
    g_slider_partial++;
    if (fw < prev_fw) { /* the fill shrank: the track shows again where it was */
        out[n].kind = MUI_AA_SLIDER_TRACK;
        out[n].x = 0;
        out[n].y = ty;
        out[n].w = w;
        out[n].h = m->track_h;
        out[n].radius = m->radius;
        out[n++].rgb = track;
    }
    if (fw > 0) {
        out[n].kind = MUI_AA_SLIDER_FILL;
        out[n].x = 0;
        out[n].y = ty;
        out[n].w = fw;
        out[n].h = m->track_h;
        out[n].radius = m->radius;
        out[n++].rgb = fill;
    }
    return n;
}

int mui_aa_progress_fill_w(int w, long value, long max) {
    g_slider_calls++;
    if (max <= 0 || w <= 0 || value <= 0) {
        return 0;
    }
    return value >= max ? w : (int)(((long)w * value + max / 2) / max);
}

static uint32_t g_cycle_calls;

uint32_t mui_aa_cycle_calls(void) {
    return g_cycle_calls;
}

void mui_aa_cycle_metrics(int font_px, int aspect_q8, mui_aa_cycle_t* out) {
    mui_aa_metrics_t b;
    g_cycle_calls++;
    mui_aa_metrics_aspect(font_px, aspect_q8, &b);
    out->height = b.height;
    out->pad_x = b.pad_x;
    out->radius = b.radius;
    out->chev_w = font_px <= 0 ? 6 : 8;
    out->chev_h = out->chev_w / 2;
    out->gap = font_px <= 0 ? 6 : 8;
}

void mui_aa_cycle_rgb(const uint32_t* token, int state, uint32_t* face, uint32_t* text, uint32_t* chevron, uint32_t* popup_bg, uint32_t* row_hover) {
    g_cycle_calls++;
    if (face != NULL) {
        *face = mui_aa_state_rgb(token, token[SEL_GUI_TOKEN_SURFACE_RAISED], state);
    }
    if (text != NULL) {
        *text = mui_aa_text_rgb(token, token[SEL_GUI_TOKEN_TEXT], state);
    }
    if (chevron != NULL) {
        *chevron = state == MUI_AA_DISABLED ? token[SEL_GUI_TOKEN_TEXT_DISABLED] : token[SEL_GUI_TOKEN_TEXT_MUTED];
    }
    if (popup_bg != NULL) {
        *popup_bg = token[SEL_GUI_TOKEN_SURFACE];
    }
    if (row_hover != NULL) {
        *row_hover = token[SEL_GUI_TOKEN_SURFACE_HOVER];
    }
}

int mui_aa_cycle_min_w(const mui_aa_cycle_t* m, int widest_text_w) {
    g_cycle_calls++;
    return 2 * m->pad_x + widest_text_w + m->gap + m->chev_w;
}

void mui_aa_cycle_chevron_row(const mui_aa_cycle_t* m, int r, int* x, int* w) {
    g_cycle_calls++;
    *x = r;
    *w = m->chev_w - 2 * r;
    if (*w < 1) {
        *w = 1;
    }
}

int mui_aa_cycle_step(int active, int n, int dir) {
    g_cycle_calls++;
    if (n <= 0) {
        return 0;
    }
    return ((active + dir) % n + n) % n;
}

int mui_aa_cycle_valid(int v, int n) {
    g_cycle_calls++;
    return v >= 0 && v < n;
}

int mui_aa_cycle_resolve(int v, int active, int n) {
    return v == -1 ? mui_aa_cycle_step(active, n, 1) : v == -2 ? mui_aa_cycle_step(active, n, -1) : v;
}

int mui_aa_text_maxw(int fixed, int defw) {
    return fixed ? defw : MUI_AA_TEXT_UNBOUNDED;
}

static uint32_t g_field_calls;

static uint32_t g_field_placeholders;

int mui_aa_field_placeholder(const uint32_t* token, const char* contents, int focus, uint32_t* rgb) {
    if (focus || (contents != NULL && contents[0] != '\0')) {
        return 0;
    }
    *rgb = token[SEL_GUI_TOKEN_TEXT_MUTED];
    g_field_placeholders++;
    return 1;
}

uint32_t mui_aa_field_placeholders(void) {
    return g_field_placeholders;
}

uint32_t mui_aa_field_calls(void) {
    return g_field_calls;
}

void mui_aa_field_metrics(int font_px, int aspect_q8, mui_aa_field_t* out) {
    mui_aa_metrics_t b;
    g_field_calls++;
    mui_aa_metrics_aspect(font_px, aspect_q8, &b);
    out->height = b.height;
    out->radius = b.radius;
    out->pad_x = 8; /* same on every tier: the group's inner offsets are fixed at construction, before the screen tier is known */
    out->pad_y = 2;
    out->outline = 1;
}

int mui_aa_field_plan(const uint32_t* token, const mui_aa_field_t* m, int focus, mui_aa_check_op_t* out) {
    g_field_calls++;
    out[0].inset = 0, out[0].radius = m->radius, out[0].rgb = token[focus ? SEL_GUI_TOKEN_FOCUS_RING : MUI_AA_FIELD_LINE];
    out[1].inset = m->outline, out[1].radius = m->radius > m->outline ? m->radius - m->outline : 0, out[1].rgb = token[MUI_AA_FIELD_FACE];
    return MUI_AA_FIELD_OPS;
}

uint32_t mui_aa_field_string_bg(const uint32_t* token, int focus) {
    (void)focus; /* focus moves the outline only (op 0); the face stays */
    g_field_calls++;
    return token[MUI_AA_FIELD_FACE];
}

int mui_aa_field_string_gadget(unsigned gadget_type) {
    unsigned t = gadget_type & 0x0007u; /* GTYP_GTYPEMASK */
    return t == 0x0004u || t == 0x0005u;  /* GTYP_STRGADGET, GTYP_CUSTOMGADGET */
}

int mui_aa_field_height(const mui_aa_field_t* m, int ch) {
    int need = ch + 2 * (m->pad_y + m->outline);
    g_field_calls++;
    return need > m->height ? need : m->height;
}

int mui_aa_field_text_top(const mui_aa_field_t* m, int h, int ch) {
    int top = m->pad_y + m->outline;
    int extra = h - 2 * top - ch;
    g_field_calls++;
    return top + (extra > 0 ? extra / 2 : 0);
}

/* I667i (design 3.5 AAScroller, 3.6 AAList). */
static uint32_t g_scroller_calls;
static uint32_t g_list_calls;

uint32_t mui_aa_scroller_calls(void) {
    return g_scroller_calls;
}

uint32_t mui_aa_list_calls(void) {
    return g_list_calls;
}

void mui_aa_scroller_metrics(int font_px, int aspect_q8, mui_aa_scroller_t* out) {
    g_scroller_calls++;
    out->width = font_px <= 0 ? (aspect_q8 > 256 ? 4 : 6) : 10; /* I965: tight tier (tall pixels, small font) packs across */
    out->radius = font_px <= 0 ? 2 : 4;
    out->min_thumb = 20;
    out->min_h = 4 * out->min_thumb;
}

void mui_aa_scroller_rgb(const uint32_t* token, int state, uint32_t* track, uint32_t* thumb) {
    g_scroller_calls++;
    if (track != NULL) {
        *track = token[SEL_GUI_TOKEN_SURFACE];
    }
    if (thumb != NULL) {
        /* I685w run 6: TRACK (3A3A44) on SURFACE (1E1E24) was near invisible on rig 2; the thumb takes the disabled-text grey, muted text on hover */
        *thumb = (state == MUI_AA_HOVER || state == MUI_AA_PRESSED) ? token[SEL_GUI_TOKEN_TEXT_MUTED] : token[SEL_GUI_TOKEN_TEXT_DISABLED];
    }
}

int mui_aa_scroller_geom(const mui_aa_scroller_t* m, int h, long first, long visible, long entries, int* thumb_y, int* thumb_h) {
    long range, th, travel;
    g_scroller_calls++;
    if (h <= 0 || entries <= 0 || visible >= entries || visible <= 0) {
        *thumb_y = 0;
        *thumb_h = 0;
        return 0; /* everything fits: no thumb */
    }
    th = h * visible / entries;
    if (th < m->min_thumb) {
        th = m->min_thumb;
    }
    if (th > h) {
        th = h;
    }
    range = entries - visible;
    first = first < 0 ? 0 : first > range ? range : first;
    travel = h - th;
    *thumb_h = (int)th;
    *thumb_y = (int)(travel * first / range);
    return 1;
}

long mui_aa_scroller_first_at(const mui_aa_scroller_t* m, int h, int thumb_h_grab, int y, long visible, long entries) {
    long range, travel, th;
    int ty, thh;
    g_scroller_calls++;
    if (!mui_aa_scroller_geom(m, h, 0, visible, entries, &ty, &thh)) {
        return 0;
    }
    th = thh;
    range = entries - visible;
    travel = h - th;
    y -= thumb_h_grab; /* the pointer holds the thumb at this offset from its top */
    if (travel <= 0 || y <= 0) {
        return 0;
    }
    if (y >= travel) {
        return range;
    }
    return (range * y + travel / 2) / travel;
}

void mui_aa_list_metrics(int font_px, int aspect_q8, mui_aa_list_t* out) {
    mui_aa_scroller_t s;
    mui_aa_metrics_t b;
    g_list_calls++;
    mui_aa_scroller_metrics(font_px, aspect_q8, &s);
    mui_aa_metrics_aspect(font_px, aspect_q8, &b); /* I965: the pad and gap across come from the one metrics table (tight tier: 4) */
    out->row_h = font_px <= 0 ? 10 : font_px + 8;
    out->pad_x = font_px <= 0 ? b.pad_x : 10;
    out->pad_y = font_px <= 0 ? mui_aa_rows(2, aspect_q8) : 4; /* inside the list face above the first and below the last row (I667i: the cycle popup had none) */
    out->gap = font_px <= 0 ? b.icon_gap : 8;
    out->scroller_w = s.width;
    out->radius = font_px <= 0 ? 4 : 6;
    out->act_gap = b.icon_gap;
    out->act_px = b.icon_px;
    out->act_h = b.icon_h;
    if (out->act_h > out->row_h - 2) { /* S tier: the 12 px icon on a 10 px row is cut to the row, width kept in proportion */
        out->act_px = out->act_px * (out->row_h - 2) / out->act_h;
        out->act_h = out->row_h - 2;
    }
}

int mui_aa_list_col_x(const mui_aa_list_t* m, int col, const int* w) {
    int x = m->pad_x, k;
    g_list_calls++;
    for (k = 0; k < col && w != NULL; k++) {
        if (w[k] > 0) { /* an absent column (width 0) takes no gap, as in sel_uim_cols_split */
            x += w[k] + 2 * m->gap + 1;
        }
    }
    return x;
}

int mui_aa_list_delta(const mui_aa_list_t* m) {
    g_list_calls++;
    return 2 * m->gap;
}

int mui_aa_list_visible(const mui_aa_list_t* m, int h) {
    g_list_calls++;
    h -= 2 * m->pad_y;
    return h < m->row_h ? 0 : h / m->row_h;
}

long mui_aa_list_clamp_first(long first, long visible, long count) {
    long max;
    g_list_calls++;
    max = count - visible;
    if (max < 0) {
        max = 0;
    }
    return first < 0 ? 0 : first > max ? max : first;
}

long mui_aa_list_clamp_active(long active, long count) {
    g_list_calls++;
    if (count <= 0) {
        return -1;
    }
    return active < 0 ? 0 : active >= count ? count - 1 : active;
}

long mui_aa_list_move(long active, long count, long visible, int key) {
    long step;
    g_list_calls++;
    if (count <= 0) {
        return -1;
    }
    step = visible > 1 ? visible - 1 : 1;
    switch (key) {
    case MUI_AA_LIST_KEY_UP:
        active = active < 0 ? count - 1 : active - 1;
        break;
    case MUI_AA_LIST_KEY_DOWN:
        active = active < 0 ? 0 : active + 1;
        break;
    case MUI_AA_LIST_KEY_PAGEUP:
        active = active < 0 ? 0 : active - step;
        break;
    case MUI_AA_LIST_KEY_PAGEDOWN:
        active = active < 0 ? 0 : active + step;
        break;
    case MUI_AA_LIST_KEY_HOME:
        active = 0;
        break;
    case MUI_AA_LIST_KEY_END:
        active = count - 1;
        break;
    default:
        break;
    }
    return active < 0 ? 0 : active >= count ? count - 1 : active; /* no wrap in a list: clamps at both ends */
}

long mui_aa_list_scroll_to(long first, long visible, long count, long active) {
    g_list_calls++;
    if (active >= 0) {
        if (active < first) {
            first = active;
        } else if (visible > 0 && active >= first + visible) {
            first = active - visible + 1;
        }
    }
    return mui_aa_list_clamp_first(first, visible, count);
}

long mui_aa_list_row_at(const mui_aa_list_t* m, int y, long first, long count) {
    long row;
    g_list_calls++;
    y -= m->pad_y;
    if (y < 0) {
        return -1;
    }
    row = first + y / m->row_h;
    return row >= count ? -1 : row;
}

void mui_aa_list_row_rgb(const uint32_t* token, int row_state, int playing, uint32_t* face, uint32_t* text) {
    g_list_calls++;
    if (face != NULL) {
        *face = row_state == MUI_AA_SELECTED ? token[SEL_GUI_TOKEN_SURFACE_PRESSED] : row_state == MUI_AA_HOVER ? token[SEL_GUI_TOKEN_SURFACE_HOVER] : token[SEL_GUI_TOKEN_SURFACE];
    }
    if (text != NULL) {
        *text = playing ? token[SEL_GUI_TOKEN_ACCENT] : token[SEL_GUI_TOKEN_TEXT];
    }
}

/* I1079b: a thin wrapper over the shared splitter sel_uim_cols_split (design 2026-11-05-I1079 section 3.4). A column with
 * neither weight nor fixed width is absent: width 0 and no gap (mui_aa_list_col_x skips it the same way). */
void mui_aa_list_col_widths(const mui_aa_list_t* m, int total, int n, const int* weight, const int* fixed, int* out) {
    sel_uim_col c[SEL_UIM_COLS_MAX];
    int32_t x[SEL_UIM_COLS_MAX], w[SEL_UIM_COLS_MAX];
    int k, cnt = n < SEL_UIM_COLS_MAX ? n : SEL_UIM_COLS_MAX;
    g_list_calls++;
    memset(c, 0, sizeof c);
    for (k = 0; k < cnt; k++) {
        c[k].weight = weight[k] > 0 ? weight[k] : 0;
        c[k].fixed = weight[k] > 0 ? 0 : fixed[k];
    }
    (void)sel_uim_cols_split(total - 2 * m->pad_x, 2 * m->gap + 1, c, (uint32_t)cnt, x, w);
    for (k = 0; k < n; k++) {
        out[k] = k < cnt ? w[k] : 0;
    }
}

int mui_aa_list_title_h(const mui_aa_list_t* m, int has_title) {
    g_list_calls++;
    return has_title ? m->row_h : 0;
}

void mui_aa_list_header_rgb(const uint32_t* token, uint32_t* muted, uint32_t* divider) {
    g_list_calls++;
    if (muted != NULL) {
        *muted = token[SEL_GUI_TOKEN_TEXT_MUTED];
    }
    if (divider != NULL) {
        *divider = token[SEL_GUI_TOKEN_DIVIDER];
    }
}

int mui_aa_list_act_x(const mui_aa_list_t* m, int right, int n, int k) {
    g_list_calls++;
    return right - (n - k) * m->act_px - (n - 1 - k) * m->act_gap;
}

int mui_aa_list_act_at(const mui_aa_list_t* m, int right, int n, int x) {
    int left = right - n * m->act_px - (n - 1) * m->act_gap, half = m->act_gap / 2, k;
    g_list_calls++;
    if (n <= 0 || x < left - half || x >= right + half) {
        return -1;
    }
    k = (x - left + half) / (m->act_px + m->act_gap);
    return k < n ? k : n - 1;
}

static uint32_t g_tabs_calls;

uint32_t mui_aa_tabs_calls(void) {
    return g_tabs_calls;
}

int mui_aa_tabs_click(int i, int n) {
    g_tabs_calls++;
    return i >= 0 && i < n ? i : -1;
}

int mui_aa_tabs_key(int code, int active, int n) {
    int a;
    g_tabs_calls++;
    if (n <= 0) {
        return 0;
    }
    a = active + (code == 0x4E ? 1 : code == 0x4F ? -1 : 0);
    return a < 0 ? 0 : a >= n ? n - 1 : a;
}

void mui_aa_tabs_line(int font_px, int x, int y, int w, int h, int* lx, int* ly, int* lw, int* lh) {
    int t = font_px > 0 ? MUI_AA_TABS_LINE_PX : 1;
    g_tabs_calls++;
    if (t > h) {
        t = h;
    }
    if (lx != NULL) {
        *lx = x;
    }
    if (ly != NULL) {
        *ly = y + h - t;
    }
    if (lw != NULL) {
        *lw = w;
    }
    if (lh != NULL) {
        *lh = t;
    }
}

void mui_aa_tabs_rgb(const uint32_t* token, uint32_t* line, uint32_t* idle_text, uint32_t* active_text) {
    g_tabs_calls++;
    if (line != NULL) {
        *line = token[SEL_GUI_TOKEN_ACCENT];
    }
    if (idle_text != NULL) {
        *idle_text = token[SEL_GUI_TOKEN_TEXT_MUTED];
    }
    if (active_text != NULL) {
        *active_text = token[SEL_GUI_TOKEN_TEXT];
    }
}

static uint32_t g_balance_calls;

uint32_t mui_aa_balance_calls(void) {
    return g_balance_calls;
}

int mui_aa_balance_width(const uint32_t* token, int font_px) {
    int g = (int)token[SEL_GUI_TOKEN_SPACING];
    g_balance_calls++;
    return font_px <= 0 ? g / 2 : g;
}

void mui_aa_balance_line(const uint32_t* token, int font_px, int box_w, int box_h, int* lx, int* ly, int* lw, int* lh) {
    int inset = mui_aa_balance_width(token, font_px);
    if (box_h < 2 * inset + 1) {
        inset = 0;
    }
    if (lx != NULL) {
        *lx = (box_w - 1) / 2;
    }
    if (ly != NULL) {
        *ly = inset;
    }
    if (lw != NULL) {
        *lw = box_w > 0 ? 1 : 0;
    }
    if (lh != NULL) {
        *lh = box_h - 2 * inset > 0 ? box_h - 2 * inset : 0;
    }
}

void mui_aa_balance_rgb(const uint32_t* token, uint32_t* box, uint32_t* line) {
    g_balance_calls++;
    if (box != NULL) {
        *box = token[SEL_GUI_TOKEN_BACKGROUND];
    }
    if (line != NULL) {
        *line = token[SEL_GUI_TOKEN_DIVIDER];
    }
}

void mui_aabtn_minmax(uint32_t content_w, uint32_t content_h, uint32_t fixed_w, uint32_t fixed_h, uint32_t toggle, mui_btn_box_t* out) {
    out->min_w = out->def_w = fixed_w != 0u ? fixed_w : content_w;
    out->min_h = out->def_h = fixed_h != 0u ? fixed_h : content_h;
    out->w_fixed = (fixed_w != 0u || toggle) ? 1u : 0u;
    out->h_fixed = 1u;
}
