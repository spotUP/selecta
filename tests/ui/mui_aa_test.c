/* I665 spike: rounded-shape geometry and caption colour ramp of the flat button (map/mui_aa.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stdint.h>
#include "qrcodegen.h" /* I1544f: the encoder the Jam window QR uses */
#include "mui_aa.h"
#include "mui_icons.h"
#include "mui_map.h"
#include "mui_pens.h"
#include "mui_theme.h"
#include <selecta/uimodel.h>
#include <selecta/uimodel/theme.h>
#include <selecta/uimodel/tokens.h>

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

static void test_round(void) {
    int y, prev = 1 << 20;
    int w = 80, h = 24, r = 8;
    CHECK(mui_aa_round_inset(w, h, 0, 0) == 0, "radius 0 is a plain rectangle");
    CHECK(mui_aa_round_inset(w, h, r, 0) >= 3, "top row cut back by the corner: %d", mui_aa_round_inset(w, h, r, 0));
    CHECK(mui_aa_round_inset(w, h, r, h / 2) == 0, "middle row full width");
    for (y = 0; y < h; y++) {
        int in = mui_aa_round_inset(w, h, r, y);
        CHECK(in == mui_aa_round_inset(w, h, r, h - 1 - y), "row %d mirrors row %d", y, h - 1 - y);
        if (y < h / 2) {
            CHECK(in <= prev, "inset shrinks towards the middle at row %d", y);
            prev = in;
        }
        CHECK(in < w / 2, "row %d keeps a span", y);
    }
    CHECK(mui_aa_round_inset(10, 4, 99, 0) <= 3, "radius clamped to half the height");
}

static void test_ramp(void) {
    uint32_t fg = 0xF0F0F0u, bg = 0x303030u;
    int i;
    CHECK(mui_aa_ramp_index(0, 8) == 0 && mui_aa_ramp_index(255, 8) == 7, "ends map to the ramp ends");
    CHECK(mui_aa_ramp_index(128, 8) == 4, "half coverage mid ramp: %d", mui_aa_ramp_index(128, 8));
    CHECK(mui_aa_ramp_rgb(fg, bg, 8, 0) == bg && mui_aa_ramp_rgb(fg, bg, 8, 7) == fg, "ramp ends are bg and fg");
    for (i = 1; i < 8; i++) {
        CHECK(mui_aa_ramp_rgb(fg, bg, 8, i) > mui_aa_ramp_rgb(fg, bg, 8, i - 1), "ramp rises at %d", i);
    }
    CHECK(mui_aa_pressed_rgb(0xE0E0E0u) < 0xE0E0E0u, "light face presses darker");
    CHECK(mui_aa_pressed_rgb(0x303030u) > 0x303030u, "dark face presses lighter");
    {
        /* I667a: the AGA ramp is the four held token pens, lowest coverage first; the pixmap coverage picks the slot. */
        txt_theme th;
        uint32_t out[MUI_AA_RAMP_MAX];
        txt_theme_default(&th);
        CHECK(mui_aa_ramp_pens(MUI_AA_RAMP_AGA, th.token, fg, bg, out) == 4, "AGA ramp has 4 pens");
        CHECK(out[0] == bg && out[1] == th.token[SEL_GUI_TOKEN_TEXT_DISABLED] && out[2] == th.token[SEL_GUI_TOKEN_TEXT_MUTED] &&
                  out[3] == th.token[SEL_GUI_TOKEN_TEXT],
              "AGA ramp order bg, disabled, muted, text");
        CHECK(mui_aa_ramp_slot(MUI_AA_RAMP_AGA, 0) == 0 && mui_aa_ramp_slot(MUI_AA_RAMP_AGA, 63) == 0 &&
                  mui_aa_ramp_slot(MUI_AA_RAMP_AGA, 64) == 1 && mui_aa_ramp_slot(MUI_AA_RAMP_AGA, 128) == 2 &&
                  mui_aa_ramp_slot(MUI_AA_RAMP_AGA, 192) == 3 && mui_aa_ramp_slot(MUI_AA_RAMP_AGA, 255) == 3,
              "AGA coverage bands 0-63 64-127 128-191 192-255");
        CHECK(mui_aa_ramp_pens(MUI_AA_RAMP_RTG, th.token, fg, bg, out) == 8, "RTG ramp has 8 steps");
        CHECK(mui_aa_ramp_pens(MUI_AA_RAMP_TC, th.token, fg, bg, out) == 0, "truecolour needs no ramp pens");
    }
}

/* The theme tokens feed the button: the face is SURFACE_RAISED and a pressed face differs from it. */
static void test_tokens(void) {
    txt_theme th;
    mui_theme_look look;
    txt_theme_default(&th);
    CHECK(mui_theme_look_for(MUI_TH_BUTTON, th.token, &look), "button look");
    CHECK(look.bg_rgb == th.token[SEL_GUI_TOKEN_SURFACE_RAISED], "face is the raised token");
    CHECK(mui_aa_pressed_rgb(look.bg_rgb) != look.bg_rgb, "pressed differs from raised");
}

static char* slurp(const char* path) {
    FILE* f = fopen(path, "rb");
    char* b;
    long n;
    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char*)calloc((size_t)n + 1, 1);
    if (b != NULL && fread(b, 1, (size_t)n, f) != (size_t)n) {
        b[0] = 0;
    }
    fclose(f);
    return b;
}

/* I667a: states are named tokens, the font size follows the screen rows, and the Amiga classes really call them. */
static void test_state(void) {
    txt_theme th;
    uint32_t face = 0x2A2A32u;
    unsigned long before;
    char *cls, *draw;
    up_metrics_t m;
    txt_theme_default(&th);
    before = mui_aa_state_calls();
    CHECK(mui_aa_state_rgb(th.token, face, MUI_AA_NORMAL) == face, "normal is the face");
    CHECK(mui_aa_state_rgb(th.token, face, MUI_AA_HOVER) == th.token[SEL_GUI_TOKEN_SURFACE_HOVER], "hover token");
    CHECK(mui_aa_state_rgb(th.token, face, MUI_AA_PRESSED) == th.token[SEL_GUI_TOKEN_SURFACE_PRESSED], "pressed token");
    CHECK(mui_aa_state_rgb(th.token, face, MUI_AA_SELECTED) == th.token[SEL_GUI_TOKEN_SURFACE_PRESSED], "selected token");
    CHECK(mui_aa_state_rgb(th.token, face, MUI_AA_DISABLED) == face, "disabled keeps the face");
    CHECK(mui_aa_text_rgb(th.token, 0xC8C8D0u, MUI_AA_DISABLED) == th.token[SEL_GUI_TOKEN_TEXT_DISABLED], "disabled text token");
    CHECK(mui_aa_text_rgb(th.token, 0xC8C8D0u, MUI_AA_HOVER) == 0xC8C8D0u, "other states keep the text");
    CHECK(mui_aa_state_calls() > before, "sentinel: state calls counted");
    CHECK(up_font_px(600, 800) == 13 && up_font_px(800, 1280) == 15 && up_font_px(1024, 1280) == 17 &&
              up_font_px(256, 640) == 0 && up_font_px(256, 320) == 0,
          "font px by screen rows");
    up_metrics(13, &m);
    CHECK(m.height == 30 && m.pad_x == 10 && m.pad_y == 6 && m.icon_px == 18 && m.radius == 6, "M metrics");
    up_metrics(0, &m);
    CHECK(m.height == 14 && m.pad_x == 6 && m.icon_px == 12 && m.radius == 4, "S metrics");
    cls = slurp(AABTN_SOURCE);
    draw = slurp(AADRAW_SOURCE);
    CHECK(cls != NULL && draw != NULL, "class sources readable");
    if (cls != NULL && draw != NULL) {
        CHECK(strstr(cls, "mui_aa_button_rgb(") != NULL && strstr(cls, "aa_text(") != NULL && strstr(cls, "aa_round_fill(") != NULL,
              "class draws through mui_aa_button_rgb and aa_*");
        CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "TT_") == NULL, "class holds no pen or ttengine code of its own");
        CHECK(strstr(draw, "mui_aa_ramp_pens(") != NULL && strstr(draw, "mui_aa_ramp_slot(") != NULL &&
                  strstr(draw, "mui_theme_text_uses_token(") != NULL && strstr(draw, "ReleasePen") != NULL,
              "aa_draw uses the ramp, the contrast gate and releases pens");
    }
    free(cls);
    free(draw);
}

/* I667b-2 mui-aa-check: the class really implements the toggle role (checkbox) through the shared helpers: toggle input mode and a
 * MUIA_Selected notification, the box from the metrics (check_px), the DIVIDER outline token and the check icon drawn with aabtn_icon. */
static void test_check(void) {
    char* cls = slurp(AABTN_SOURCE);
    CHECK(cls != NULL, "class source readable");
    if (cls == NULL) {
        return;
    }
    CHECK(strstr(cls, "MUIV_InputMode_Toggle") != NULL && strstr(cls, "MUIA_Selected") != NULL, "toggle input mode or selected notify missing");
    CHECK(strstr(cls, "MUI_AA_ROLE_TOGGLE") != NULL && strstr(cls, "check_px") != NULL && strstr(cls, "mui_aa_check_plan(") != NULL, "toggle box not drawn from the shared check plan");
    CHECK(strstr(cls, "MUI_AA_SELECTED") != NULL && strstr(cls, "aabtn_icon(") != NULL, "checked state does not draw the check icon");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "TT_") == NULL, "class holds no pen or ttengine code of its own");
    free(cls);
}

/* I667d mui-text-fit: the ellipsis cut on a fixed advance table (every byte 10 px wide, so "..." is 30 px). */
static int adv10(void* ctx, const char* s, int len) {
    (void)ctx;
    (void)s;
    return len * 10;
}
/* text-maxw (I667f3): a fixed text line (seek row time label) is never wider than its default width, any other is unbounded; the class
 * source routes the decision through mui_aa_text_maxw and the label constructor marks a sized text fixed. */
static void test_text_maxw(void) {
    CHECK(mui_aa_text_maxw(1, 72) == 72, "fixed text max width is its default width");
    CHECK(mui_aa_text_maxw(0, 72) == MUI_AA_TEXT_UNBOUNDED, "flexible text is unbounded");
}

static void test_text_fit(void) {
    char out[64];
    mui_aa_text_fit("abcdef", 60, adv10, NULL, out, (int)sizeof out);
    CHECK(strcmp(out, "abcdef") == 0, "text that fits stays whole: '%s'", out);
    mui_aa_text_fit("that_meme_again.mod", 400, adv10, NULL, out, (int)sizeof out); /* I564: "_" is no hotkey mark in the AA classes */
    CHECK(strcmp(out, "that_meme_again.mod") == 0, "underscores in a file name stay: '%s'", out);
    mui_aa_text_fit("abcdefgh", 60, adv10, NULL, out, (int)sizeof out);
    CHECK(strcmp(out, "abc...") == 0, "cut at 60 px keeps 3 chars and dots: '%s'", out);
    mui_aa_text_fit("abcdefgh", 65, adv10, NULL, out, (int)sizeof out);
    CHECK(strcmp(out, "abc...") == 0, "spare pixels do not add half a char: '%s'", out);
    mui_aa_text_fit("abcdefgh", 30, adv10, NULL, out, (int)sizeof out);
    CHECK(strcmp(out, "...") == 0, "only the dots fit: '%s'", out);
    mui_aa_text_fit("abcdefgh", 29, adv10, NULL, out, (int)sizeof out);
    CHECK(out[0] == '\0', "dots do not fit: nothing drawn, got '%s'", out);
    mui_aa_text_fit("", 5, adv10, NULL, out, (int)sizeof out);
    CHECK(out[0] == '\0', "empty text stays empty");
    mui_aa_text_fit("abcdefgh", 1000, adv10, NULL, out, 5);
    CHECK(strlen(out) < 5, "output capped by cap: '%s'", out);
}

/* I667d mui-text-tone: tone -> token -> held pen slot, title = font + 4, label tones, alignment. */
static void test_text_tone(void) {
    CHECK(mui_aa_tone_token(MUI_AA_TONE_NORMAL) == SEL_GUI_TOKEN_TEXT, "normal tone is TEXT");
    CHECK(mui_aa_tone_token(MUI_AA_TONE_MUTED) == SEL_GUI_TOKEN_TEXT_MUTED, "muted tone is TEXT_MUTED");
    CHECK(mui_aa_tone_token(MUI_AA_TONE_TITLE) == SEL_GUI_TOKEN_TEXT, "title tone is TEXT");
    CHECK(mui_pens_aga_slot(mui_aa_tone_token(MUI_AA_TONE_NORMAL)) == MUI_PEN_TEXT, "normal tone holds the TEXT pen");
    CHECK(mui_pens_aga_slot(mui_aa_tone_token(MUI_AA_TONE_MUTED)) == MUI_PEN_TEXT_MUTED, "muted tone holds the TEXT_MUTED pen");
    CHECK(mui_aa_tone_font_px(MUI_AA_TONE_TITLE, 15) == 19, "title is font + 4: %d", mui_aa_tone_font_px(MUI_AA_TONE_TITLE, 15));
    CHECK(mui_aa_tone_font_px(MUI_AA_TONE_NORMAL, 15) == 15 && mui_aa_tone_font_px(MUI_AA_TONE_MUTED, 15) == 15, "other tones keep the font");
    CHECK(mui_aa_tone_font_px(MUI_AA_TONE_TITLE, 0) == 0, "bitmap tier stays on its font");
    CHECK(mui_aa_tone_font_px(MUI_AA_TONE_HEADING, 16) == 32 && mui_aa_tone_font_px(MUI_AA_TONE_HEADING, 0) == 0, "heading is twice the base (Mac 32 over 16), bitmap stays");
    CHECK(mui_aa_tone_token(MUI_AA_TONE_HEADING) == SEL_GUI_TOKEN_TEXT, "heading tone is TEXT");
    CHECK(mui_pens_label_tone(MUI_LBL_TITLE) == MUI_AA_TONE_TITLE, "title label");
    CHECK(mui_pens_label_slot(MUI_LBL_ALBUM) != MUI_PEN_TEXT_MUTED || mui_pens_label_tone(MUI_LBL_ALBUM) == MUI_AA_TONE_MUTED, "muted label slot gives muted tone");
    CHECK(mui_pens_label_tone(MUI_LBL_SECTION) == (mui_pens_label_slot(MUI_LBL_SECTION) == MUI_PEN_TEXT_MUTED ? MUI_AA_TONE_MUTED : MUI_AA_TONE_NORMAL), "section label tone follows its pen slot");
    CHECK(mui_aa_align_x(MUI_AA_ALIGN_LEFT, 100, 40) == 0 && mui_aa_align_x(MUI_AA_ALIGN_CENTRE, 100, 40) == 30 && mui_aa_align_x(MUI_AA_ALIGN_RIGHT, 100, 40) == 60,
          "align offsets");
}

static int count_of(const char* hay, const char* needle) {
    int n = 0;
    const char* p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        n++;
        p += strlen(needle);
    }
    return n;
}

/* I1368 dialog-source: the confirm texts and button labels live in the uimodel table (sel_uim_dlg_*); desktop, text and MUI read it and
 * hold no literal of their own. Counted from the sources: the literals are gone, each UI calls the table accessors. */
static void test_dialog_source(void) {
    char* mui = slurp(UI_SOURCE);
    char* dsk = slurp(DESKTOP_SOURCE);
    char* txt = slurp(TEXT_UI_SOURCE);
    char* tab = slurp(UIMODEL_FEATURES_SOURCE);
    CHECK(mui != NULL && dsk != NULL && txt != NULL && tab != NULL, "sources readable");
    if (mui == NULL || dsk == NULL || txt == NULL || tab == NULL) {
        return;
    }
    CHECK(strstr(tab, "\"Quit Selecta?\"") != NULL && strstr(tab, "\"Clear Library\", \"Clear Library\", \"Clear\"") != NULL, "table lacks the dialog rows");
    CHECK(count_of(mui, "Quit Selecta?\"") == 0 && count_of(mui, "\"*Quit|Cancel\"") == 0 && count_of(mui, "\"*Remove|Cancel\"") == 0 && count_of(mui, "\"*Clear|Cancel\"") == 0,
          "MUI holds a dialog literal");
    CHECK(count_of(mui, "SEL_UIM_DLG_QUIT") >= 2 && count_of(mui, "SEL_UIM_DLG_REMOVE") >= 1 && count_of(mui, "SEL_UIM_DLG_CLEAR") >= 1, "MUI does not read the table");
    CHECK(count_of(dsk, "\"Quit Selecta?\"") == 0 && count_of(dsk, "\"Clear Library\" : d->dlg_open") == 0 && count_of(dsk, "\"Remove from Library\";") == 0 &&
          count_of(dsk, "TOKEN_TRACK]), \"Cancel\", 14") == 0, "desktop holds a dialog literal");
    CHECK(count_of(dsk, "sel_uim_dlg_text(") >= 1 && count_of(dsk, "sel_uim_dlg_title(") >= 1 && count_of(dsk, "sel_uim_dlg_confirm_label(") >= 1 && count_of(dsk, "sel_uim_dlg_cancel_label(") >= 1,
          "desktop does not read the table");
    CHECK(count_of(txt, "\"Quit Selecta?\"") == 0 && count_of(txt, "Enter Quit") == 0 && count_of(txt, "sel_uim_dlg_text(") >= 1 && count_of(txt, "sel_uim_dlg_hint(") >= 1,
          "text UI holds a dialog literal or does not read the table");
    free(mui);
    free(dsk);
    free(txt);
    free(tab);
}

/* I667d mui-text-source: the MUI UI builds every text line through AAText: no MUIC_Text, TextObject or pen escape text left,
 * eight construction sites (counted from the source: the helper definition plus eight calls = 9 "mui_aatext(" spellings). */
static void test_text_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AATEXT_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "MUIC_Text") == 0, "MUIC_Text left in mui_ui.c: %d", count_of(ui, "MUIC_Text"));
    CHECK(count_of(ui, "TextObject") == 0, "TextObject left in mui_ui.c: %d", count_of(ui, "TextObject"));
    CHECK(count_of(ui, "MUIA_Text_Contents") == 0 && count_of(ui, "MUIA_Text_PreParse") == 0, "Text attribute left in mui_ui.c");
    CHECK(count_of(ui, "mui_aatext(") == 26, "text constructor sites: %d (I1223f eb470d22: + the Support Files row, the 26th; I1482 b0c0b722: + the source page status line, the 25th; I774n 9bb399c1: + the song info section heading in the section loop, the 24th; I1440q a49ca0d3: + the composer header value cell, 23; I1369 dcc9b5ec: - the dialog header title, now mui_aatext_whole, 22; I1357 a5c72d0b: - the sync offer row label, now mui_aatext_whole, back to 23; I1313d 4ed3039e: + the Players Turned Off heading, the 24th; I1308 ef77642a: + the sync offer check row label, the 23rd; I1180 006760bb: + 5 in the About window, heading, credits heading and the credit title, copyright and licence lines, the 22nd; I1166b f1cf602d: + the expanded-sidebar table cell in mui_side_cells, the 17th; I960c: + the compact Now Playing page heading; definition + the library filter label I670 + the dialog header title I730 + 7 + 2 collection page lines I794 + the Home shelf header I795 + the sidebar line helper mui_side_text + the Visualizer page empty note, I735; the eighth goes through mui_aatext_sized)", count_of(ui, "mui_aatext("));    /* 4 at I667f3 (definition, the mui_aatext wrapper, the attribute label, the subsong label); I1181 2e217b3a + 2 (Statistics label and value cells), I1182 ea812382 + 1 (sync offer row): 7. */
    /* I1223f eb470d22: + the Support Files status line, 8 sized sites. I1357 a5c72d0b: the sync offer title moved to mui_aatext_whole: 6 sized sites; whole = definition + offer title + offer row (3); cut = definition + sized + whole (3). */
    /* I1369 dcc9b5ec: + the dialog header title: whole = 4. I1469m 321b5766: + 6 in the account window (heading, body, no-TLS note, error, two field labels): 10. */
    CHECK(count_of(ui, "mui_aatext_whole(") == 10 && count_of(ui, "mui_aatext_cut(") == 3, "whole text sites: %d, cut sites %d", count_of(ui, "mui_aatext_whole("), count_of(ui, "mui_aatext_cut("));
    /* I1440q a49ca0d3: + the composer header label cell: 7 sized sites. */
    CHECK(count_of(ui, "mui_aatext_sized(") == 8 && count_of(ui, "mui_attr_fixwidth(") == 1, "sized text sites: %d, fixwidth sites %d (labels sized through mui_attr_fixwidth)", count_of(ui, "mui_aatext_sized("), count_of(ui, "mui_attr_fixwidth("));
    CHECK(strstr(cls, "mui_aa_text_maxw(d->fixed, d->defw)") != NULL, "class max width not decided by mui_aa_text_maxw");
    CHECK(count_of(ui, "mui_aatext_new(") == 1, "one AAText constructor call: %d", count_of(ui, "mui_aatext_new("));
    CHECK(strstr(cls, "mui_aa_text_fit(") != NULL && strstr(cls, "mui_aa_tone_token(") != NULL && strstr(cls, "mui_aa_tone_font_px(") != NULL && strstr(cls, "aa_text(") != NULL,
          "class does not draw through the shared tone, fit and text helpers");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "TT_") == NULL, "class holds no pen or ttengine code of its own");
    /* I685w run 6 regression: on the PLAIN backend (no ttengine, rig 2) aa_set_font_px returns early, so the heading tone drew in the
     * MUI font. The text class must hand the tone to aa_plain_font, and every PLAIN draw path must use aa_plain_textfont. */
    CHECK(strstr(cls, "aa_plain_font(&d->aa, obj, mui_aa_tone_font_px(d->tone,") != NULL, "text class does not size the PLAIN tone font");
    {
        char* dr = slurp(AADRAW_SOURCE);
        CHECK(dr != NULL && count_of(dr, "aa_plain_textfont(c, obj)") >= 4 && count_of(dr, "OpenDiskFont(") == 1 && strstr(dr, "CloseFont(c->plain)") != NULL,
              "PLAIN draw paths do not use the tone font: %d", dr != NULL ? count_of(dr, "aa_plain_textfont(c, obj)") : -1);
        free(dr);
    }
    CHECK(strstr(cm, "mui_aatext_class.c") != NULL, "class not in the build");
    /* I716b: the text is readable by GetAttr(UPA_Text_Contents) so wasabid's uitree lists it (rig check MUI-P3-1 waits for "Playing"). */
    CHECK(strstr(cls, "case OM_GET:") != NULL && strstr(cls, "msg->opg_AttrID == UPA_Text_Contents") != NULL && strstr(cls, "*msg->opg_Storage = (ULONG)(uintptr_t)d->text") != NULL,
          "AAText does not answer OM_GET UPA_Text_Contents");
    free(ui);
    free(cls);
    free(cm);
}

/* I667e mui-panel-source: the MUI UI builds every panel through AAPanel, counted from the source: no TH PANEL group left, the helper
 * definition plus six calls (sidebar, player, player art frame, main, detail, art frame) = 7 "mui_aapanel(" spellings, one AAPanel constructor call. */
static void test_panel_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AAPANEL_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "TH_TAGS(MUI_TH_PANEL") == 0, "TH PANEL group left in mui_ui.c: %d", count_of(ui, "TH_TAGS(MUI_TH_PANEL"));
    CHECK(count_of(ui, "MUIA_Frame, MUIV_Frame_Group") == 0, "plain art frame left in mui_ui.c");
    CHECK(count_of(ui, "mui_aapanel(") == 7, "panel constructor sites: %d (definition + 6: sidebar, player, main, detail, the I1308 ef77642a sync offer card, the I1469m 321b5766 account card; both art frames go through mui_aapanel_wh, I949d, I949e2)", count_of(ui, "mui_aapanel("));
    CHECK(count_of(ui, "mui_aapanel_new(") == 1, "one AAPanel constructor call: %d", count_of(ui, "mui_aapanel_new("));
    CHECK(strstr(cls, "mui_aa_panel_rgb(") != NULL && strstr(cls, "mui_aa_panel_radius(") != NULL && strstr(cls, "aa_round_corners(") != NULL,
          "class does not draw through the shared panel helpers");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "0x1") == NULL, "class holds no pen code or colour literal of its own");
    CHECK(strstr(cm, "mui_aapanel_class.c") != NULL, "class not in the build");
    /* I685e5 (design 4.1.1): the pad comes from the panel's own screen through a layout hook, not from creation-time inner offsets. */
    {
        char hpath[512];
        char* hdr;
        snprintf(hpath, sizeof hpath, "%s", AAPANEL_SOURCE);
        hpath[strlen(hpath) - 1] = 'h';
        hdr = slurp(hpath);
        const char* nw = cls != NULL ? strstr(cls, "Object* UP_NewPanel(") : NULL;
        const char* pad = cls != NULL ? strstr(cls, "mui_aa_panel_pad(") : NULL;
        CHECK(hdr != NULL && strstr(hdr, "aspect_q8") == NULL, "mui_aapanel_spec still has aspect_q8");
        CHECK(strstr(cls, "MUIA_Inner") == NULL, "the panel class still passes MUIA_Inner*");
        CHECK(count_of(cls, "mui_aa_panel_pad(") == 1 && pad != NULL && nw != NULL && pad < nw && strstr(cls, "mui_aa_panel_pad(d->aa.tok, d->aa.aspect_q8,") != NULL,
              "mui_aa_panel_pad must be called once, with d->aa.aspect_q8, outside UP_NewPanel: %d", count_of(cls, "mui_aa_panel_pad("));
        CHECK(nw != NULL && strstr(nw, "MUIA_Group_LayoutHook") != NULL && strstr(cls, "case OM_ADDMEMBER:") != NULL && strstr(cls, "case OM_REMMEMBER:") != NULL,
              "layout hook not passed in UP_NewPanel, or the dispatcher does not forward OM_ADDMEMBER / OM_REMMEMBER");
        /* I685w run 6 regression: UP-Demo builds panels by name (MUI_NewObject("UP-Panel.mcc")), and that OM_NEW path made no inner
         * group and no layout hook, so mui_aa_panel_pad never ran and the card pad never reached the screen. Both paths share one hook init. */
        {
            const char* bn = strstr(cls, "static ULONG aapanel_new_by_name(");
            const char* bn_end = bn != NULL ? strstr(bn, "\n}\n") : NULL;
            CHECK(bn != NULL && bn_end != NULL && count_of(cls, "aapanel_hook_init()") == 2, "by-name OM_NEW and UP_NewPanel do not share aapanel_hook_init");
            CHECK(bn != NULL && strstr(bn, "MUIA_Group_LayoutHook") != NULL && strstr(bn, "MUIA_Group_LayoutHook") < bn_end && strstr(bn, "OM_ADDMEMBER") < bn_end && strstr(bn, "d->inner =") < bn_end,
                  "by-name UP-Panel has no layout hook or inner group, so the pad never applies");
            CHECK(strstr(cls, "return aapanel_new_by_name(") != NULL, "OM_NEW does not route by-name panels through aapanel_new_by_name");
            CHECK(strstr(cls, "up_panel_gap(mui_aa_panel_spacing(d->aa.tok), d->aa.aspect_q8, d->role == MUI_AA_PANEL_PANEL,") != NULL, "panel group spacing not from up_panel_gap");
            CHECK(strstr(cls, "mui_aa_panel_role_pad(d->role, px, py)") != NULL, "panel pad not scaled by role");
            CHECK(strstr(cls, "aapanel_space(d->inner, gx, gy, 0)") != NULL, "the program's plain boxes in a panel keep MUI's prefs spacing");
            /* I685w run 6 regression (rig 2 shot): a plain Group passes the Role OM_GET on to its children, so a text in a by-name
             * panel erased in a nested card's colour (heading band 2A2A32 on the 141418 page). The walk must check Self first. */
            CHECK(strstr(cls, "og->opg_AttrID == UPA_Panel_Self") != NULL, "UP-Panel does not answer UPA_Panel_Self");
            {
                char* dr = slurp(AADRAW_SOURCE);
                CHECK(dr != NULL && strstr(dr, "GetAttr(UPA_Panel_Self, o, &self) && (Object*)self == o && GetAttr(UPA_Panel_Role, o, &role)") != NULL,
                      "ctx_bg takes a Role answer forwarded by a plain Group");
                free(dr);
            }
        }
        CHECK(strstr(ui, "sp.aspect_q8") == NULL, "mui_ui.c still sets sp.aspect_q8");
        free(hdr);
    }
    free(ui);
    free(cls);
    free(cm);
}

/* I667j mui-tabs: AATabs maths. The active index is set by a click (valid tab only) and by the Left/Right keys (clamped, no wrap); the
 * underline is 2 px (tier S 1) at the bottom of the active tab's box; colours ACCENT line, TEXT_MUTED idle, TEXT active; the TAB button role
 * paints TEXT_MUTED idle and TEXT when lit. The sentinel proves the shared helpers ran. */
static void test_tabs(void) {
    static const int fonts[4] = {0, 13, 15, 17};
    txt_theme th;
    uint32_t line, idle, act, face, text;
    uint32_t before = mui_aa_tabs_calls();
    int i, lx, ly, lw, lh;
    txt_theme_default(&th);
    CHECK(mui_aa_tabs_click(0, 3) == 0 && mui_aa_tabs_click(2, 3) == 2, "click on a tab picks it");
    CHECK(mui_aa_tabs_click(3, 3) == -1 && mui_aa_tabs_click(-1, 3) == -1 && mui_aa_tabs_click(0, 0) == -1, "click outside the strip changes nothing");
    CHECK(mui_aa_tabs_key(0x4E, 0, 3) == 1 && mui_aa_tabs_key(0x4E, 1, 3) == 2, "Right moves to the next tab");
    CHECK(mui_aa_tabs_key(0x4F, 2, 3) == 1 && mui_aa_tabs_key(0x4F, 1, 3) == 0, "Left moves to the previous tab");
    CHECK(mui_aa_tabs_key(0x4E, 2, 3) == 2 && mui_aa_tabs_key(0x4F, 0, 3) == 0, "keys clamp at both ends");
    CHECK(mui_aa_tabs_key(0x44, 1, 3) == 1 && mui_aa_tabs_key(0x4E, 0, 0) == 0, "other keys and an empty strip keep the index");
    for (i = 0; i < 4; i++) {
        mui_aa_tabs_line(fonts[i], 10, 20, 50, 24, &lx, &ly, &lw, &lh);
        CHECK(lx == 10 && lw == 50 && lh == (i == 0 ? 1 : 2) && ly == 20 + 24 - lh, "tier %d underline x %d y %d w %d h %d", i, lx, ly, lw, lh);
    }
    mui_aa_tabs_line(13, 0, 0, 5, 1, &lx, &ly, &lw, &lh);
    CHECK(lh == 1 && ly == 0, "underline never taller than the tab");
    mui_aa_tabs_rgb(th.token, &line, &idle, &act);
    CHECK(line == th.token[SEL_GUI_TOKEN_ACCENT] && line == 0x3B82F6u, "underline is ACCENT 3B82F6");
    CHECK(idle == th.token[SEL_GUI_TOKEN_TEXT_MUTED] && act == th.token[SEL_GUI_TOKEN_TEXT], "idle TEXT_MUTED, active TEXT");
    mui_aa_button_rgb(th.token, MUI_AA_ROLE_TAB, MUI_AA_NORMAL, &face, &text);
    CHECK(text == th.token[SEL_GUI_TOKEN_TEXT] && face == th.token[SEL_GUI_TOKEN_SURFACE_RAISED], "idle tab chip: TEXT on SURFACE_RAISED (I685w run 6)");
    mui_aa_button_rgb(th.token, MUI_AA_ROLE_TAB, MUI_AA_SELECTED, &face, &text);
    CHECK(text == th.token[SEL_GUI_TOKEN_ACCENT_TEXT] && face == th.token[SEL_GUI_TOKEN_ACCENT], "active tab chip: ACCENT face (I685w run 6)");
    CHECK(mui_aa_tabs_calls() > before, "tabs helpers did not run");
}

/* I667j mui-tabs-source: no stock Register is left in the MUI UI, the detail pane and the Visualizer page (I918) build their tabs through
 * two AATabs constructor calls, and the class draws through the shared helpers with no colour literal. */
static void test_tabs_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AATABS_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "MUIC_Register") == 0 && count_of(ui, "MUIA_Register_") == 0, "stock Register left in mui_ui.c");
    CHECK(count_of(ui, "mui_aatabs_new(") == 2, "AATabs constructor calls in mui_ui.c: %d", count_of(ui, "mui_aatabs_new("));
    CHECK(count_of(ui, "UPA_Tabs_Active") >= 1 && count_of(ui, "MUIA_Group_ActivePage") >= 1, "tab strip not wired to the page group");
    CHECK(count_of(ui, "mui_aatabs_class_free()") == 1, "class not freed at close");
    CHECK(strstr(cls, "mui_aa_tabs_line(") != NULL && strstr(cls, "mui_aa_tabs_rgb(") != NULL && strstr(cls, "mui_aa_tabs_key(") != NULL && strstr(cls, "mui_aa_tabs_click(") != NULL,
          "class does not run the shared tab helpers");
    CHECK(strstr(cls, "UPV_Button_Role_Tab") != NULL, "tabs are not TAB role buttons");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "0x1") == NULL, "class holds no pen code or colour literal of its own");
    CHECK(strstr(cm, "mui_aatabs_class.c") != NULL, "class not in the build");
    free(ui);
    free(cls);
    free(cm);
}

/* I667l mui-balance-geom: AABalance maths. Box width is the panel gap (SPACING 8, tier S 4), the line is 1 px wide, centred in the box,
 * inset by the gap top and bottom, clamped to inset 0 for a box shorter than two insets plus one; colours BACKGROUND box, DIVIDER line. */
static void test_balance_geom(void) {
    static const int fonts[4] = {0, 13, 15, 17};
    txt_theme th;
    uint32_t box, line, before = mui_aa_balance_calls();
    int i, lx, ly, lw, lh;
    txt_theme_default(&th);
    for (i = 0; i < 4; i++) {
        int gap = i == 0 ? 4 : 8;
        CHECK(mui_aa_balance_width(th.token, fonts[i]) == gap, "tier %d box width %d", i, mui_aa_balance_width(th.token, fonts[i]));
        mui_aa_balance_line(th.token, fonts[i], gap, 100, &lx, &ly, &lw, &lh);
        CHECK(lx == (gap - 1) / 2 && lw == 1 && ly == gap && lh == 100 - 2 * gap, "tier %d line x %d y %d w %d h %d", i, lx, ly, lw, lh);
    }
    mui_aa_balance_line(th.token, 13, 8, 10, &lx, &ly, &lw, &lh);
    CHECK(ly == 0 && lh == 10, "box shorter than two insets: no inset (y %d h %d)", ly, lh);
    mui_aa_balance_line(th.token, 13, 8, 0, &lx, &ly, &lw, &lh);
    CHECK(lh == 0, "empty box: no line height");
    mui_aa_balance_rgb(th.token, &box, &line);
    CHECK(box == th.token[SEL_GUI_TOKEN_BACKGROUND] && box == 0x121214u, "box is BACKGROUND 121214");
    CHECK(line == th.token[SEL_GUI_TOKEN_DIVIDER] && line == 0x2C2C34u, "line is DIVIDER 2C2C34");
    CHECK(mui_aa_balance_calls() > before, "balance helpers did not run");
}

/* I1544f mui-jam-source: the Jam window and the queue Added by suffix are wired in mui_ui.c to the engine's jam session and the shared
 * JAM_* lines (the Mac panel's calls), with full English labels and one control id per button. */
static void test_jam_source(void) {
    char* ui = slurp(UI_SOURCE);
    CHECK(ui != NULL, "mui_ui.c readable");
    if (ui == NULL) {
        return;
    }
    CHECK(count_of(ui, "sel_engine_jam(") >= 3 && count_of(ui, "sel_engine_jam_url(") == 1, "jam state not read from the engine");
    CHECK(count_of(ui, "\"JAM_START\"") >= 1 && count_of(ui, "\"JAM_END\"") >= 2 && count_of(ui, "\"JAM_KICK %u\"") == 1, "JAM_START / JAM_END / JAM_KICK lines");
    CHECK(count_of(ui, "\"jam_start\"") == 1, "File > Start Jam does not open the Jam window");
    CHECK(count_of(ui, "\"Start Jam\"") >= 1 && count_of(ui, "\"End Jam\"") >= 2 && count_of(ui, "\"Kick\"") >= 1 && count_of(ui, "\"Jam\"") == 1, "Jam labels");
    CHECK(count_of(ui, "Added by %s") == 1 && count_of(ui, "sel_jam_added_by(") == 1, "queue rows lack the Added by suffix");
    CHECK(count_of(ui, "mui_make_button_i(\"Start Jam\"") == 1 && count_of(ui, "CTL_JAM_TOGGLE") >= 3, "Queue scope row Start Jam button");
    CHECK(count_of(ui, "mui_qrarea_new()") == 1 && count_of(ui, "mui_qrarea_set(") == 1, "Jam window QR area not wired");
    free(ui);
    { /* the join URL's QR matrix is non-empty and its side is a valid encoder size (21 + 4 * (version - 1)), finder corner set */
        static uint8_t qr[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
        int n = qrcodegen_encodeText("http://192.168.100.100:8080/j/0123456789abcdef", tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                                     qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true) ? qrcodegen_getSize(qr) : 0;
        CHECK(n >= 21 && n <= 177 && (n - 17) % 4 == 0, "QR matrix empty or size not an encoder size");
        CHECK(qrcodegen_getModule(qr, 0, 0) && !qrcodegen_getModule(qr, 7, 0), "QR finder pattern");
    }
}

/* I667l mui-balance-source: no stock Balance left in mui_ui.c, both dividers come from one AABalance constructor, the class is freed at
 * close, draws through the shared helpers, never calls the super class for the draw, and holds no colour literal or pen code. */
static void test_balance_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AABALANCE_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "BalanceObject") == 0 && count_of(ui, "MUIC_Balance") == 0, "stock Balance left in mui_ui.c");
    CHECK(count_of(ui, "UP_NewBalance(NULL)") == 2, "AABalance constructor calls in mui_ui.c: %d", count_of(ui, "UP_NewBalance(NULL)"));
    CHECK(count_of(ui, "mui_aabalance_class_free()") == 1, "class not freed at close");
    CHECK(strstr(cls, "mui_aa_balance_width(") != NULL && strstr(cls, "mui_aa_balance_line(") != NULL && strstr(cls, "mui_aa_balance_rgb(") != NULL,
          "class does not run the shared balance helpers");
    CHECK(strstr(cls, "MUIC_Balance") != NULL && strstr(cls, "MUIV_Frame_None") != NULL, "class is not a frameless Balance subclass");
    /* Design 3.10: a refused subclass must fall back to a frameless stock Balance, never a NULL child that fails the window. */
    CHECK(count_of(cls, "return aabal_stock();") == 2 && strstr(cls, "return NULL;") == NULL, "constructor can return NULL instead of the stock Balance fallback");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "0x1") == NULL && strstr(cls, "0x2") == NULL, "class holds no pen code or colour literal of its own");
    CHECK(strstr(cm, "mui_aabalance_class.c") != NULL, "class not in the build");
    free(ui);
    free(cls);
    free(cm);
}

/* I667f mui-slider-geom: sizes per tier, colours per state, fill width and pointer -> value, progress fill, and the update paint plan
 * (I667f2): op 0 erases the full box, then track and fill, no knob. The sentinel proves the shared maths ran. */
static void test_slider_geom(void) {
    static const int fonts[4] = {0, 13, 15, 17};
    static const int heights[4] = {12, 16, 18, 20};
    static const int tracks[4] = {2, 6, 6, 6}; /* I685w run 6: 6 px track as the Mac */
    txt_theme th;
    uint32_t track, fill;
    uint32_t before = mui_aa_slider_calls();
    mui_aa_slider_op_t ops[MUI_AA_SLIDER_OPS];
    int i, n, w = 200;
    long v;
    txt_theme_default(&th);
    for (i = 0; i < 4; i++) {
        up_slider_t m;
        up_slider_metrics(fonts[i], 256, &m);
        CHECK(m.height == heights[i] && m.track_h == tracks[i] && m.radius == m.track_h / 2 && m.min_w == 80, "tier %d metrics height %d track %d", i, m.height, m.track_h);
    }
    CHECK(mui_aa_slider_fill_w(w, 0, 0, 100) == 0 && mui_aa_slider_fill_w(w, 100, 0, 100) == w && mui_aa_slider_fill_w(w, 50, 0, 100) == 100 &&
              mui_aa_slider_fill_w(w, 500, 0, 100) == w && mui_aa_slider_fill_w(w, -5, 0, 100) == 0 && mui_aa_slider_fill_w(w, 5, 0, 0) == 0,
          "fill width");
    CHECK(mui_aa_slider_value_at(w, -40, 0, 100) == 0 && mui_aa_slider_value_at(w, w + 40, 0, 100) == 100 && mui_aa_slider_value_at(w, 100, 0, 100) == 50,
          "pointer maps to value, clamped");
    for (v = 0; v <= 100; v++) {
        long back = mui_aa_slider_value_at(w, mui_aa_slider_fill_w(w, v, 0, 100), 0, 100);
        CHECK(back == v, "round trip value %ld -> %ld", v, back);
    }
    mui_aa_slider_rgb(th.token, MUI_AA_NORMAL, &track, &fill);
    CHECK(track == th.token[SEL_GUI_TOKEN_TRACK] && fill == th.token[SEL_GUI_TOKEN_ACCENT], "normal colours");
    mui_aa_slider_rgb(th.token, MUI_AA_DISABLED, &track, &fill);
    CHECK(track == th.token[SEL_GUI_TOKEN_TRACK] && fill == th.token[SEL_GUI_TOKEN_TEXT_DISABLED], "disabled colours");
    mui_aa_slider_rgb(th.token, MUI_AA_NORMAL, NULL, NULL);
    CHECK(mui_aa_progress_fill_w(200, 0, 100) == 0 && mui_aa_progress_fill_w(200, 100, 100) == 200 && mui_aa_progress_fill_w(200, 50, 100) == 100 &&
              mui_aa_progress_fill_w(200, 500, 100) == 200 && mui_aa_progress_fill_w(200, -3, 100) == 0 && mui_aa_progress_fill_w(200, 5, 0) == 0,
          "progress fill width");
    {
        up_slider_t m;
        int h = 16;
        up_slider_metrics(13, 256, &m);
        n = mui_aa_slider_plan(th.token, &m, MUI_AA_NORMAL, w, h, 50, 0, 100, ops);
        CHECK(n == 3 && ops[0].kind == MUI_AA_SLIDER_ERASE && ops[0].x == 0 && ops[0].y == 0 && ops[0].w == w && ops[0].h == h,
              "update plan starts with the full-box erase (n %d)", n);
        CHECK(ops[1].kind == MUI_AA_SLIDER_TRACK && ops[1].w == w && ops[1].rgb == th.token[SEL_GUI_TOKEN_TRACK] && ops[2].kind == MUI_AA_SLIDER_FILL &&
                  ops[2].w == 100 && ops[2].rgb == th.token[SEL_GUI_TOKEN_ACCENT],
              "track then accent fill");
        CHECK(ops[1].y == (h - m.track_h) / 2 && ops[1].y + ops[1].h <= h, "track centred in the box");
        n = mui_aa_slider_plan(th.token, &m, MUI_AA_NORMAL, w, h, 0, 0, 100, ops);
        CHECK(n == 2 && ops[0].kind == MUI_AA_SLIDER_ERASE && ops[1].kind == MUI_AA_SLIDER_TRACK, "empty fill: erase and track only");
    }
    CHECK(mui_aa_slider_calls() > before + 20, "sentinel: slider maths ran (%u)", (unsigned)(mui_aa_slider_calls() - before));
}

/* I667b4 mui-btn-align: where icon+caption start in a button. Centre is unchanged, left sits pad_x from the edge, right pad_x from the other
 * edge; content wider than the box never goes below the left pad. The sidebar doors are built left aligned, every other button centred. */
static void test_btn_align(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AABTN_SOURCE);
    CHECK(mui_aa_btn_content_x(MUI_AA_ALIGN_CENTRE, 100, 40, 8) == (100 - 40) / 2, "centre x");
    CHECK(mui_aa_btn_content_x(MUI_AA_ALIGN_LEFT, 100, 40, 8) == 8, "left x %d", mui_aa_btn_content_x(MUI_AA_ALIGN_LEFT, 100, 40, 8));
    CHECK(mui_aa_btn_content_x(MUI_AA_ALIGN_RIGHT, 100, 40, 8) == 100 - 40 - 8, "right x");
    /* I1341: a caption wider than its button is cut to the room inside the padding and the icon */
    CHECK(mui_aa_btn_text_room(100, 8, 16, 4, 1) == 100 - 16 - 16 - 4 && mui_aa_btn_text_room(100, 8, 16, 4, 0) == 84 && mui_aa_btn_text_room(20, 8, 16, 4, 1) == 0,
          "button caption room %d", mui_aa_btn_text_room(100, 8, 16, 4, 1));
    CHECK(mui_aa_btn_content_x(MUI_AA_ALIGN_LEFT, 30, 40, 8) >= 8, "wide content keeps the pad");
    CHECK(ui != NULL && cls != NULL, "sources readable");
    if (ui != NULL && cls != NULL) {
        CHECK(strstr(cls, "mui_aa_btn_content_x(") != NULL && strstr(cls, "(w - cw) / 2") == NULL, "class centres by hand instead of the shared helper");
        CHECK(count_of(ui, "mui_make_button_left(") == 4, "left aligned buttons: %d sites (definition + door row + the sidebar helper mui_side_button + the sidebar row title cell, I1480)", count_of(ui, "mui_make_button_left("));
        CHECK(count_of(ui, "sp.align = align;") == 2 && count_of(ui, "sp.align = MUI_AA_ALIGN_CENTRE;") == 2, "every button spec (checkbox + dialog close, I730) sets align");
        /* Johan rig 2 2026-10-29: the "> PROGDIR:" breadcrumb text ran past its button. The width was measured once at setup from the
         * blank first caption; a fit button (NULL widest) now re-measures at every layout from the caption it was last given. */
        CHECK(strstr(cls, "aabtn_measure(obj, d);") != NULL && count_of(cls, "aa_text_width(&d->aa, obj, d->widest)") == 1, "width not measured at layout");
        CHECK(strstr(cls, "d->fit = widest == NULL;") != NULL && strstr(cls, "if (d->fit) {\n        strncpy(d->widest, caption") != NULL,
              "fit button does not follow its caption");
        CHECK(strstr(ui, "mui_make_button_i(label, NULL, icon_key, NULL, id, weight, 0, MUI_AA_ROLE_GHOST)") != NULL &&
                  strstr(ui, "s->crumb_btn[k] = mui_make_button_w(") != NULL,
              "breadcrumb buttons are not fit buttons");
    }
    free(ui);
    free(cls);
}

/* I667b5 mui-transport-icons: every transport button (Stop too, Johan 2026-10-29) is icon-only (label = tooltip); Repeat and Shuffle are lit by state.
 * All six share the first row. */
static void test_transport_icons(void) {
    char* ui = slurp(UI_SOURCE);
    sel_uim_frame f;
    uint32_t b;
    memset(&f, 0, sizeof f);
    for (b = 0; b < MUI_BTN_COUNT; b++) {
        CHECK(mui_transport_icon_only(b) == 1, "button %u icon-only %d", (unsigned)b, mui_transport_icon_only(b));
    }
    CHECK(mui_transport_icon_only(MUI_BTN_COUNT) == 0, "no icon-only past the last button");
    CHECK(MUI_TRANSPORT_ROW1 == MUI_BTN_COUNT, "all transport buttons in the first row");
    CHECK(mui_transport_on(MUI_BTN_REPEAT, &f) == 0 && mui_transport_on(MUI_BTN_RANDOM, &f) == 0, "off at start");
    f.repeat_mode = 1;
    f.random_on = 1;
    CHECK(mui_transport_on(MUI_BTN_REPEAT, &f) == 1 && mui_transport_on(MUI_BTN_RANDOM, &f) == 1 && mui_transport_on(MUI_BTN_PLAY, &f) == 0, "lit by state");
    CHECK(ui != NULL, "ui source readable");
    if (ui != NULL) {
        CHECK(strstr(ui, "mui_make_button_fixed(s->btn_label[i], mui_transport_action(i, &zero)") != NULL && strstr(ui, "row1b") == NULL, "mui_player_group does not build icon-only buttons in one row");
        CHECK(strstr(ui, "mui_btn_on(") != NULL, "lit state not pushed to the buttons");
    }
    free(ui);
}

/* I739 mui-slider-partial: the song position bar must not blink. Drive 200 position ticks through the plan the class paints per tick and
 * count: exactly one partial draw per real fill change, none when the value (fill width) is unchanged, and no op ever erases the box. The
 * class source must route value-only draws through the update plan. */
static void test_slider_partial(void) {
    txt_theme th;
    up_slider_t m;
    mui_aa_slider_op_t ops[MUI_AA_SLIDER_OPS];
    int w = 200, h = 16, prev = -1, tick, n, changes = 0, paints = 0, erases = 0;
    uint32_t before = mui_aa_slider_partial_count();
    char* cls = slurp(AASLIDER_SOURCE);
    CHECK(cls != NULL, "cannot read the slider class");
    txt_theme_default(&th);
    up_slider_metrics(13, 256, &m);
    for (tick = 0; tick < 200; tick++) {
        long v = tick / 2; /* two ticks per value step: every second tick repeats the value */
        int fw = mui_aa_slider_fill_w(w, v, 0, 100);
        int i;
        if (prev >= 0 && fw != prev) {
            changes++;
        }
        n = mui_aa_slider_update_plan(th.token, &m, MUI_AA_NORMAL, w, h, prev, v, 0, 100, ops);
        if (prev >= 0 && fw == prev) {
            CHECK(n == 0, "tick %d: unchanged value painted %d ops", tick, n);
        }
        if (n > 0 && prev >= 0) {
            paints++;
        }
        for (i = 0; i < n; i++) {
            erases += ops[i].kind == MUI_AA_SLIDER_ERASE;
        }
        prev = fw;
    }
    CHECK(paints == changes && changes > 90, "partial draws %d vs real changes %d", paints, changes);
    CHECK(erases == 0, "box erase in a partial draw: %d", erases);
    CHECK(mui_aa_slider_partial_count() - before == (uint32_t)paints + 1, "sentinel: partial plans counted %u", (unsigned)(mui_aa_slider_partial_count() - before));
    n = mui_aa_slider_update_plan(th.token, &m, MUI_AA_NORMAL, w, h, 200, 20, 0, 100, ops); /* fill shrank 200 -> 40: track, then fill */
    CHECK(n == 2 && ops[0].kind == MUI_AA_SLIDER_TRACK && ops[1].kind == MUI_AA_SLIDER_FILL && ops[1].w == 40, "shrink: track then fill");
    n = mui_aa_slider_update_plan(th.token, &m, MUI_AA_NORMAL, w, h, 40, 30, 0, 100, ops); /* grew: fill only */
    CHECK(n == 1 && ops[0].kind == MUI_AA_SLIDER_FILL && ops[0].w == 60, "grow: fill only");
    CHECK(cls != NULL && strstr(cls, "mui_aa_slider_update_plan(") != NULL && strstr(cls, "MADF_DRAWOBJECT") != NULL, "class does not use the partial plan for value-only draws");
    free(cls);
}

/* I667f mui-slider-source: the MUI UI builds every slider through AASlider: no MUIC_Slider, gauge or prop left, the helper definition
 * plus three calls (volume, seek, settings) = 4 "mui_make_slider(" spellings, one AASlider constructor call. */
static void test_slider_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AASLIDER_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "MUIC_Slider") == 0 && count_of(ui, "MUIA_Slider_") == 0, "stock slider left in mui_ui.c");
    CHECK(count_of(ui, "MUIC_Gauge") == 0 && count_of(ui, "MUIC_Prop") == 0 && count_of(ui, "GaugeObject") == 0, "gauge or prop left in mui_ui.c");
    CHECK(count_of(ui, "mui_make_slider(") == 4, "slider constructor sites: %d (definition + 3)", count_of(ui, "mui_make_slider("));
    CHECK(count_of(ui, "mui_aaslider_new(") == 1, "one AASlider constructor call: %d", count_of(ui, "mui_aaslider_new("));
    CHECK(count_of(ui, "mui_aaslider_class_free(") == 1, "class freed in mui_close");
    CHECK(strstr(cls, "mui_aa_slider_plan(") != NULL && strstr(cls, "aa_erase(") != NULL && strstr(cls, "mui_aa_slider_value_at(") != NULL &&
              strstr(cls, "mui_aa_progress_fill_w(") != NULL && strstr(cls, "aa_round_fill(") != NULL,
          "class does not draw through the shared slider helpers");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "0x1") == NULL, "class holds no pen code or colour literal of its own");
    CHECK(strstr(cm, "mui_aaslider_class.c") != NULL, "class not in the build");
    free(ui);
    free(cls);
    free(cm);
}

/* I667g mui-cycle-step: Up/Down wrap, the valid range, sizes per tier, colours per state, chevron rows; the sentinel proves the shared
 * maths ran. */
static void test_cycle_step(void) {
    static const int fonts[4] = {0, 13, 15, 17};
    static const int counts[3] = {2, 3, 6};
    txt_theme th;
    uint32_t face, text, chev, pop, hov;
    uint32_t before = mui_aa_cycle_calls();
    int i, k, a;
    txt_theme_default(&th);
    for (i = 0; i < 3; i++) {
        int n = counts[i];
        CHECK(mui_aa_cycle_step(0, n, -1) == n - 1, "n %d: Up from the first wraps to the last", n);
        CHECK(mui_aa_cycle_step(n - 1, n, 1) == 0, "n %d: Down from the last wraps to the first", n);
        for (a = 0; a < n; a++) {
            CHECK(mui_aa_cycle_step(a, n, 1) == (a + 1) % n && mui_aa_cycle_step(mui_aa_cycle_step(a, n, 1), n, -1) == a, "n %d: step %d and back", n, a);
            CHECK(mui_aa_cycle_valid(a, n), "n %d: %d valid", n, a);
        }
        CHECK(!mui_aa_cycle_valid(-1, n) && !mui_aa_cycle_valid(n, n), "n %d: out of range refused", n);
    }
    CHECK(mui_aa_cycle_step(3, 0, 1) == 0 && !mui_aa_cycle_valid(0, 0), "empty cycle");
    CHECK(mui_aa_cycle_resolve(-1, 2, 3) == 0 && mui_aa_cycle_resolve(-2, 0, 3) == 2 && mui_aa_cycle_resolve(1, 0, 3) == 1 && mui_aa_cycle_resolve(-1, 0, 0) == 0,
          "stock MUIV_Cycle_Active_Next/Prev wrap, plain values pass");
    for (i = 0; i < 4; i++) {
        mui_aa_cycle_t m;
        up_metrics_t b;
        mui_aa_cycle_metrics(fonts[i], 256, &m);
        up_metrics(fonts[i], &b);
        CHECK(m.height == b.height && m.pad_x == b.pad_x && m.radius == b.radius, "tier %d shares the button metrics", i);
        CHECK(m.chev_w == (i == 0 ? 6 : 8) && m.chev_h == m.chev_w / 2 && m.gap == (i == 0 ? 6 : 8), "tier %d chevron %dx%d gap %d", i, m.chev_w, m.chev_h, m.gap);
        CHECK(mui_aa_cycle_min_w(&m, 50) == 2 * m.pad_x + 50 + m.gap + m.chev_w, "tier %d minimum width", i);
        for (k = 0; k < m.chev_h; k++) {
            int x, w;
            mui_aa_cycle_chevron_row(&m, k, &x, &w);
            CHECK(x == k && w == m.chev_w - 2 * k && w >= 1, "tier %d chevron row %d: x %d w %d", i, k, x, w);
        }
    }
    mui_aa_cycle_rgb(th.token, MUI_AA_NORMAL, &face, &text, &chev, &pop, &hov);
    CHECK(face == th.token[SEL_GUI_TOKEN_SURFACE_RAISED] && text == th.token[SEL_GUI_TOKEN_TEXT] && chev == th.token[SEL_GUI_TOKEN_TEXT_MUTED] &&
              pop == th.token[SEL_GUI_TOKEN_SURFACE] && hov == th.token[SEL_GUI_TOKEN_SURFACE_HOVER],
          "normal colours");
    mui_aa_cycle_rgb(th.token, MUI_AA_DISABLED, &face, &text, &chev, NULL, NULL);
    CHECK(text == th.token[SEL_GUI_TOKEN_TEXT_DISABLED] && chev == th.token[SEL_GUI_TOKEN_TEXT_DISABLED], "disabled text and chevron");
    mui_aa_cycle_rgb(th.token, MUI_AA_NORMAL, NULL, NULL, NULL, NULL, NULL);
    CHECK(mui_aa_cycle_calls() > before + 30, "sentinel: cycle maths ran (%u)", (unsigned)(mui_aa_cycle_calls() - before));
}

/* I667g mui-cycle-source: the MUI UI builds every cycle through AACycle: no MUIC_Cycle left; the helper definition plus three calls
 * (rating, subsong, settings, viz pick) = 5 "mui_make_cycle(" spellings, one AACycle constructor call. */
static void test_cycle_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AACYCLE_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "MUIC_Cycle") == 0 && count_of(ui, "MUIA_Cycle_") == 0, "stock cycle left in mui_ui.c");
    CHECK(count_of(ui, "mui_make_cycle(") == 8, "cycle constructor sites: %d (definition + 4 + the Visualizer page picker, I735; + the library mode cycle cyc_libmode, I1175 2cab9cf1; + the Queue scope cycle cyc_scope, I1176)", count_of(ui, "mui_make_cycle("));
    CHECK(count_of(ui, "mui_aacycle_new(") == 1, "one AACycle constructor call: %d", count_of(ui, "mui_aacycle_new("));
    CHECK(count_of(ui, "mui_aacycle_class_free(") == 1, "class freed in mui_close");
    CHECK(strstr(cls, "mui_aa_cycle_rgb(") != NULL && strstr(cls, "mui_aa_cycle_step(") != NULL && strstr(cls, "mui_aa_cycle_chevron_row(") != NULL &&
              strstr(cls, "aa_round_fill(") != NULL,
          "class does not draw through the shared cycle helpers");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "0x1") == NULL, "class holds no pen code or colour literal of its own");
    CHECK(strstr(cm, "mui_aacycle_class.c") != NULL, "class not in the build");
    /* The popup window names the cycle's screen; without it MUI opens the popup on the default public screen and Selecta's screen
     * drops behind it (rig 2, 2026-10-29). */
    CHECK(strstr(cls, "MUIC_Window, MUIA_Window_Screen, (ULONG)_screen(obj)") != NULL, "popup window does not open on the cycle's screen");
    free(ui);
    free(cls);
    free(cm);
}

/* I667n mui-aa-i667n: the four rig mismatches of I667k, each at its root. (1) AABalance paints after the super draw (clip region); (2) the
 * AAField inner String gets the face by an explicit set (the OM_NEW tag is ignored by the String class); (3) a volume below maximum
 * leaves TRACK 3A3A44 pixels beside the fill (at maximum the fill covers the whole track by design); (4) truecolour text is drawn in
 * the designed colour even where the pen contrast gate would refuse it (ACCENT_TEXT on ACCENT). */
static void test_i667n(void) {
    txt_theme th;
    up_slider_t m;
    mui_aa_slider_op_t ops[MUI_AA_SLIDER_OPS];
    int n, i, track_w = 0, fill_w = 0;
    char* bal = slurp(AABALANCE_SOURCE);
    char* fld = slurp(AAFIELD_SOURCE);
    txt_theme_default(&th);
    CHECK(bal != NULL && fld != NULL, "sources readable");
    if (bal != NULL) {
        const char* draw = strstr(bal, "static ULONG aabal_draw(");
        const char* sup = draw != NULL ? strstr(draw, "DoSuperMethodA(cl, obj, (Msg)msg);") : NULL;
        const char* fill = draw != NULL ? strstr(draw, "aa_rect(") : NULL;
        CHECK(sup != NULL && fill != NULL && sup < fill, "balance draws before the super draw: no clip region, nothing paints");
    }
    if (fld != NULL) {
        const char* mk = strstr(fld, "Object* UP_NewField(");
        CHECK(mk != NULL, "AAField constructor present");
    }
    up_slider_metrics(13, 256, &m);
    n = mui_aa_slider_plan(th.token, &m, MUI_AA_NORMAL, 83, 16, 50, 0, 100, ops);
    for (i = 0; i < n; i++) {
        if (ops[i].kind == MUI_AA_SLIDER_TRACK) {
            track_w = ops[i].w;
            CHECK(ops[i].rgb == 0x3A3A44u, "track colour %06X", (unsigned)ops[i].rgb);
        } else if (ops[i].kind == MUI_AA_SLIDER_FILL) {
            fill_w = ops[i].w;
        }
    }
    CHECK(track_w == 83 && fill_w > 0 && fill_w < track_w, "half volume leaves track beside fill: track %d fill %d", track_w, fill_w);
    CHECK(mui_theme_text_uses_token(1, 0, th.token[SEL_GUI_TOKEN_ACCENT_TEXT], th.token[SEL_GUI_TOKEN_ACCENT]), "truecolour: ACCENT_TEXT on ACCENT refused");
    CHECK(!mui_theme_text_uses_token(0, 0, th.token[SEL_GUI_TOKEN_ACCENT_TEXT], th.token[SEL_GUI_TOKEN_ACCENT]), "pen backend: the gate must still refuse the unreadable pair");
    CHECK(mui_theme_text_uses_token(0, 0, th.token[SEL_GUI_TOKEN_TEXT], th.token[SEL_GUI_TOKEN_SURFACE]) && !mui_theme_text_uses_token(1, 1, 0xFFFFFFu, 0u),
          "readable pair passes on pens; the plain backend never uses the token");
    free(bal);
    free(fld);
}

/* I667n mui-i667n-root (rig root causes): (1) MUI 3.8 String fills its box with the Intuition StringExtend background pen, so the
 * field face must go into Pens[1] / ActivePens[1] before every draw (MUIA_Background never shows there); (2) aa_pen asked ObtainBestPen
 * at GUI precision only, which matched ACCENT_TEXT E4E4EA to the held TEXT pen C8C8D0 on RTG: exact must come first, GUI last. */
static void test_i667n_root(void) {
    int prec[4] = {0, 0, 0, 0};
    char* fld = slurp(AAFIELD_SOURCE);
    char* drw = slurp(AADRAW_SOURCE);
    /* UPMCC-RESYNC: the string pen plan (mui_aa_field_string_bg/_gadget) moved into the up-mcc field class; up-mcc tests it. */
    CHECK(mui_theme_pen_precisions(prec, 4) == 2 && prec[0] == MUI_THEME_PRECISION_EXACT && prec[1] == MUI_THEME_PRECISION_GUI,
          "pen precisions exact then GUI: %d %d", prec[0], prec[1]);
    CHECK(fld != NULL && drw != NULL, "sources readable");
    if (drw != NULL) {
        const char* ob = strstr(drw, "static LONG obtain(");
        const char* end = ob != NULL ? strstr(ob, "\n}\n") : NULL;
        const char* use = ob != NULL ? strstr(ob, "mui_theme_pen_precisions(") : NULL;
        CHECK(use != NULL && end != NULL && use < end && strstr(drw, "PRECISION_GUI") == NULL, "aa_pen obtains through the precision plan, no fixed GUI precision");
    }
    if (drw != NULL) { /* I685w: every fill goes through the paint seam; the classes hold no pen of their own and call no RectFill */
        char* bal = slurp(AABALANCE_SOURCE);
        char* tab = slurp(AATABS_SOURCE);
        CHECK(strstr(drw, "mui_aa_paint_rect(") != NULL && strstr(drw, "mui_aa_paint_round_fill(") != NULL && strstr(drw, "p96_rect_fill(") != NULL &&
                  strstr(drw, "cgx_fill_pixel_array(") != NULL,
              "draw helpers bind the paint seam to p96RectFill and FillPixelArray");
        CHECK(bal != NULL && tab != NULL && strstr(bal, "SetAPen") == NULL && strstr(bal, "RectFill(") == NULL && strstr(tab, "SetAPen") == NULL && strstr(tab, "RectFill(") == NULL &&
                  strstr(bal, "aa_pen(") == NULL && strstr(tab, "aa_pen(") == NULL,
              "balance and tabs paint through aa_rect only");
        free(bal);
        free(tab);
    }
    free(fld);
    free(drw);
}

/* I667h mui-field-plan: AAField maths. Face SURFACE_RAISED 2A2A32 (I667h2: Johan, SURFACE matched the panel), outline TRACK 3A3A44, FOCUS_RING 93C5FD while active, radius 6 (tier S 4),
 * height as AAButton, pad 8, the text height widens the field, and every call counts on the sentinel the class reads. */
static void test_field_plan(void) {
    txt_theme th;
    mui_aa_field_t m, s;
    up_metrics_t b;
    mui_aa_check_op_t ops[MUI_AA_FIELD_OPS];
    uint32_t before = mui_aa_field_calls();
    txt_theme_default(&th);
    mui_aa_field_metrics(13, 256, &m);
    mui_aa_field_metrics(0, 256, &s);
    up_metrics(13, &b);
    CHECK(m.height == b.height && m.radius == 6 && m.pad_x == 8 && m.outline == 1, "tier M metrics: h %d r %d pad %d", m.height, m.radius, m.pad_x);
    CHECK(s.radius == 4 && s.pad_x == 8 && s.pad_x > s.radius, "tier S radius 4, pad 8 clears it");
    CHECK(mui_aa_field_plan(th.token, &m, 0, ops) == MUI_AA_FIELD_OPS, "op count");
    CHECK(ops[0].rgb == 0x3A3A44u && ops[0].inset == 0 && ops[0].radius == 6, "outline TRACK 3A3A44: %06X", (unsigned)ops[0].rgb);
    CHECK(ops[1].rgb == 0x2A2A32u && ops[1].inset == 1 && ops[1].radius == 5, "face SURFACE_RAISED 2A2A32 inside the outline: %06X", (unsigned)ops[1].rgb);
    mui_aa_field_plan(th.token, &m, 1, ops);
    CHECK(ops[0].rgb == 0x93C5FDu && ops[1].rgb == 0x2A2A32u, "focus outline FOCUS_RING 93C5FD, face unchanged: %06X", (unsigned)ops[0].rgb);
    CHECK(mui_aa_field_height(&m, 10) == m.height && mui_aa_field_height(&m, 40) == 40 + 2 * (m.pad_y + m.outline), "height grows only when the text needs it");
    {   /* I667h4: the text line is centred: equal room above and below (+-1 px) */
        int top = mui_aa_field_text_top(&m, 36, 13);
        int above = top, below = 36 - top - 13;
        CHECK(above - below >= -1 && above - below <= 1, "text line centred in a 36 px field: above %d below %d", above, below);
        CHECK(mui_aa_field_text_top(&m, 36, 40) == m.pad_y + m.outline, "no spare room: the line sits at the padding");
    }
    CHECK(mui_aa_field_calls() == before + 8, "sentinel counts the maths calls");
}

/* I667h mui-field-source: the MUI UI builds every string gadget through AAField, counted from the source: no stock MUIC_String left in
 * mui_ui.c, the helper definition plus the top bar site, the two tool-row sites and the settings site = 6 "mui_make_string(" spellings (I798: plus the palette filter), one AAField
 * constructor call, the class freed, drawn through the shared helpers and in the build. */
static void test_field_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cls = slurp(AAFIELD_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cls != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cls == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(ui, "MUIC_String") == 0, "stock string left in mui_ui.c: %d", count_of(ui, "MUIC_String"));
    CHECK(count_of(ui, "TH_TAGS(MUI_TH_FIELD") == 0, "stock string frame left in mui_ui.c");
    CHECK(count_of(ui, "mui_make_string(") == 9, "string constructor sites: %d (definition + 8: top bar, command line, palette, name prompt, tool rows, settings, drill filter, I1469m account username; the password goes through mui_make_string_s)", count_of(ui, "mui_make_string("));
    CHECK(count_of(ui, "mui_aafield_new(") == 1, "one AAField constructor call: %d", count_of(ui, "mui_aafield_new("));
    CHECK(count_of(ui, "mui_aafield_class_free(") == 1, "class freed in mui_close");
    CHECK(strstr(cls, "mui_aa_field_plan(") != NULL && strstr(cls, "mui_aa_field_height(") != NULL && strstr(cls, "aa_round_fill_hole(") != NULL,
          "class does not draw through the shared field helpers");
    CHECK(strstr(cls, "MUIV_Frame_None") != NULL && strstr(cls, "MUIV_Frame_String") == NULL, "inner string must have no stock frame");
    CHECK(strstr(cls, "ObtainBestPenA") == NULL && strstr(cls, "0x1") == NULL, "class holds no pen code or colour literal of its own");
    CHECK(strstr(cm, "mui_aafield_class.c") != NULL, "class not in the build");
    free(ui);
    free(cls);
    free(cm);
}


/* Field and panel faces paint (Johan rig 2 2026-10-29: the search and command fields showed only the window background).
 * MUI fills MUIP_Draw.flags only inside the Area super call, and a Group super fills the gaps between its children with the
 * background, so anything painted before DoSuperMethodA is either skipped or painted over. Invariant, per *_draw function of every
 * AA class: no msg->flags test before the super call. The Group subclasses paint around their children: AAField around the inner
 * String (aa_round_fill_hole), AAPanel only its corners (aa_round_corners). */
static void check_draw_order(const char* path) {
    char* src = slurp(path);
    const char *p, *end, *flags, *super;
    int draws = 0;
    CHECK(src != NULL, "source readable: %s", path);
    if (src == NULL) {
        return;
    }
    for (p = strstr(src, "_draw(struct IClass*"); p != NULL; p = strstr(end, "_draw(struct IClass*")) {
        end = strstr(p, "\n}\n");
        if (end == NULL) {
            break;
        }
        draws++;
        flags = strstr(p, "msg->flags");
        super = strstr(p, "DoSuperMethodA");
        CHECK(flags == NULL || flags > end || (super != NULL && super < flags), "%s: msg->flags tested before DoSuperMethodA", path);
    }
    CHECK(draws >= 1, "%s: no draw function found", path);
    free(src);
}

static void test_field_draw_flags(void) {
    char* fld = slurp(AAFIELD_SOURCE);
    char* pnl = slurp(AAPANEL_SOURCE);
    check_draw_order(AABTN_SOURCE);
    check_draw_order(AACYCLE_SOURCE);
    check_draw_order(AAFIELD_SOURCE);
    check_draw_order(AALIST_SOURCE);
    check_draw_order(AAPANEL_SOURCE);
    check_draw_order(AASCROLLER_SOURCE);
    check_draw_order(AASLIDER_SOURCE);
    check_draw_order(AATEXT_SOURCE);
    CHECK(fld != NULL && strstr(fld, "aa_round_fill_hole(") != NULL && strstr(fld, "_width(d->str)") != NULL, "AAField does not paint around the inner String");
    CHECK(pnl != NULL && strstr(pnl, "aa_round_corners(") != NULL, "AAPanel does not round its corners after the super");
    free(fld);
    free(pnl);
}

/* I733 mui-aa-field-placeholder: (1) the shared hint function gives the top bar and the facet hints the desktop UI shows; (2) the
 * placeholder plan is TEXT_MUTED for empty + unfocused only; (3) the AAField draw runs it after the super call and the sentinel counts it;
 * (4) the spec carries the placeholder and every string site passes one (hint, command, pref label). */
static void test_field_placeholder(void) {
    txt_theme th;
    char hint[64];
    uint32_t rgb = 0, n0 = mui_aa_field_placeholders();
    char* cls = slurp(AAFIELD_SOURCE);
    char* ui = slurp(UI_SOURCE);
    const char* draw;
    const char* sup;
    const char* ph;
    txt_theme_default(&th);
    sel_uim_search_hint(1, sel_uim_search_facets, SEL_UIM_SEARCH_FACETS, hint, sizeof hint);
    CHECK(!strcmp(hint, "What do you want to play?"), "top bar hint: %s", hint);
    sel_uim_search_hint(0, sel_uim_search_facets, SEL_UIM_SEARCH_FACETS, hint, sizeof hint);
    CHECK(!strcmp(hint, "Search songs, albums, artists"), "facet hint: %s", hint);
    CHECK(mui_aa_field_placeholder(th.token, "", 0, &rgb) == 1 && rgb == th.token[SEL_GUI_TOKEN_TEXT_MUTED], "empty unfocused: TEXT_MUTED %06X", (unsigned)rgb);
    CHECK(mui_aa_field_placeholder(th.token, NULL, 0, &rgb) == 1, "NULL contents counts as empty");
    CHECK(mui_aa_field_placeholder(th.token, "abc", 0, &rgb) == 0, "contents set: none");
    CHECK(mui_aa_field_placeholder(th.token, "", 1, &rgb) == 0, "active object: none");
    CHECK(mui_aa_field_placeholders() == n0 + 2u, "sentinel counts the painted placeholders: %u", (unsigned)(mui_aa_field_placeholders() - n0));
    CHECK(cls != NULL && ui != NULL, "sources readable");
    if (cls != NULL && ui != NULL) {
        draw = strstr(cls, "static ULONG aafield_draw(");
        sup = draw != NULL ? strstr(draw, "DoSuperMethodA(") : NULL;
        ph = draw != NULL ? strstr(draw, "mui_aa_field_placeholder(") : NULL;
        CHECK(sup != NULL && ph != NULL && sup < ph, "AAField draw paints the placeholder after the super call");
        CHECK(ph != NULL && strstr(ph, "aa_text(") != NULL, "placeholder drawn through aa_text");
        CHECK(strstr(cls, "MUIA_String_Contents, MUIV_EveryTime") != NULL, "repaint on contents change");
        CHECK(count_of(ui, "sel_uim_search_hint(") == 1 && count_of(ui, "SEL_UIM_CMD_HINT") == 1 && count_of(ui, "r->label);") >= 1, "string sites pass hints");
        CHECK(count_of(ui, "mui_make_string(") == 9, "string constructor sites: %d", count_of(ui, "mui_make_string("));
    }
    free(cls);
    free(ui);
}

/* I667i mui-scroller-geom (design 3.5): thumb geometry, colour tokens, widths and the sentinel. */
static void test_scroller_geom(void) {
    up_scroller_t m, ms;
    txt_theme th;
    int ty, th_h;
    uint32_t track, thumb, calls0 = mui_aa_scroller_calls();
    txt_theme_default(&th);
    up_scroller_metrics(13, 256, &m);
    up_scroller_metrics(0, 256, &ms);
    CHECK(m.width == 10 && ms.width == 6 && m.radius == 4 && ms.radius == 2 && m.min_thumb == 20 && m.min_h == 80, "metrics %d/%d %d/%d %d", m.width, ms.width, m.radius, ms.radius, m.min_thumb);
    CHECK(mui_aa_scroller_geom(&m, 200, 0, 20, 20, &ty, &th_h) == 0 && th_h == 0, "no thumb when everything fits");
    CHECK(mui_aa_scroller_geom(&m, 200, 0, 10, 100, &ty, &th_h) == 1 && ty == 0 && th_h == 20, "top thumb %d %d (min 20)", ty, th_h);
    CHECK(mui_aa_scroller_geom(&m, 200, 90, 10, 100, &ty, &th_h) == 1 && ty + th_h == 200, "bottom thumb ends at the track end: %d+%d", ty, th_h);
    CHECK(mui_aa_scroller_geom(&m, 200, 500, 10, 100, &ty, &th_h) == 1 && ty + th_h == 200, "first clamped");
    CHECK(mui_aa_scroller_geom(&m, 200, 0, 50, 100, &ty, &th_h) == 1 && th_h == 100, "half visible gives half track: %d", th_h);
    CHECK(mui_aa_scroller_first_at(&m, 200, 10, -50, 10, 100) == 0 && mui_aa_scroller_first_at(&m, 200, 10, 900, 10, 100) == 90, "drag ends clamp");
    mui_aa_scroller_rgb(th.token, MUI_AA_NORMAL, &track, &thumb);
    CHECK(track == th.token[SEL_GUI_TOKEN_SURFACE] && thumb == th.token[SEL_GUI_TOKEN_TEXT_DISABLED] && thumb == 0x62626Eu, "normal colours %06X %06X", (unsigned)track, (unsigned)thumb);
    mui_aa_scroller_rgb(th.token, MUI_AA_HOVER, &track, &thumb);
    CHECK(thumb == th.token[SEL_GUI_TOKEN_TEXT_MUTED] && thumb == 0xA0A0ACu, "hover thumb %06X", (unsigned)thumb);
    CHECK(mui_aa_scroller_calls() > calls0, "sentinel did not move");
}

/* I667i mui-list-rows (design 3.6, Johan 2026-10-29): row metrics, key moves, clamps, row colours and the padding of the text. */
static void test_list_rows(void) {
    up_list_t m, ms;
    txt_theme th;
    uint32_t face, text, calls0 = mui_aa_list_calls();
    int w[3] = {120, 80, 40}, k;
    long a;
    txt_theme_default(&th);
    up_list_metrics(13, 256, &m);
    up_list_metrics(0, 256, &ms);
    CHECK(m.row_h == 21 && ms.row_h == 10 && m.pad_x == 10 && m.gap == 8 && m.pad_y >= 2, "metrics %d %d %d %d %d", m.row_h, ms.row_h, m.pad_x, m.gap, m.pad_y);
    up_list_metrics(15, 256, &ms);
    CHECK(ms.row_h == 23, "L row %d", ms.row_h);
    up_list_metrics(17, 256, &ms);
    CHECK(ms.row_h == 25, "XL row %d", ms.row_h);
    /* Johan: text sat 5 px from the frame and from the dividers. First column at least the left pad, 8 px each side of a divider. */
    CHECK(mui_aa_list_col_x(&m, 0, w) >= 10, "first column text x %d", mui_aa_list_col_x(&m, 0, w));
    for (k = 1; k < 3; k++) {
        int gap_after = mui_aa_list_col_x(&m, k, w) - (mui_aa_list_col_x(&m, k - 1, w) + w[k - 1]);
        CHECK(gap_after >= 2 * 8, "text to text across divider %d: %d (8 each side)", k, gap_after);
    }
    CHECK(up_list_delta(&m) >= 16, "stock list DELTA %d centres the BAR, 8 each side", up_list_delta(&m));
    CHECK(mui_aa_list_visible(&m, 2 * m.pad_y + 5 * m.row_h) == 5 && mui_aa_list_visible(&m, 3) == 0, "visible rows");
    CHECK(mui_aa_list_row_at(&m, 0, 0, 10) == -1 && mui_aa_list_row_at(&m, m.pad_y, 0, 10) == 0 && mui_aa_list_row_at(&m, m.pad_y + m.row_h, 3, 10) == 4 &&
              mui_aa_list_row_at(&m, m.pad_y + 20 * m.row_h, 0, 10) == -1,
          "row_at");
    { /* I1542: the row action strip; five icons right-aligned at 300, each icon owns half the gap on both sides */
        up_list_t s0;
        mui_aa_list_act_t act, s0a;
        int x4, x0, half;
        mui_aa_list_act_metrics(13, 256, &act);
        x4 = mui_aa_list_act_x(&act, 300, 5, 4), x0 = mui_aa_list_act_x(&act, 300, 5, 0), half = act.gap / 2;
        CHECK(act.px > 0 && act.h > 0 && act.h <= m.row_h - 2, "act box %dx%d in row %d", act.px, act.h, m.row_h);
        CHECK(x4 == 300 - act.px && x0 == 300 - 5 * act.px - 4 * act.gap, "act x %d %d", x0, x4);
        CHECK(mui_aa_list_act_at(&act, 300, 5, x0) == 0 && mui_aa_list_act_at(&act, 300, 5, x4 + act.px - 1) == 4 &&
                  mui_aa_list_act_at(&act, 300, 5, mui_aa_list_act_x(&act, 300, 5, 2) + act.px / 2) == 2,
              "act at icons");
        CHECK(mui_aa_list_act_at(&act, 300, 5, x0 - half - 1) == -1 && mui_aa_list_act_at(&act, 300, 5, 300 + half) == -1 && mui_aa_list_act_at(&act, 300, 0, 299) == -1,
              "act at outside the strip");
        CHECK(mui_aa_list_act_at(&act, 300, 5, mui_aa_list_act_x(&act, 300, 5, 1) - 1) == (half >= 1 ? 1 : 0), "gap left half goes to the next icon");
        up_list_metrics(0, 256, &s0);
        mui_aa_list_act_metrics(0, 256, &s0a);
        CHECK(s0a.h <= s0.row_h - 2 && s0a.px > 0, "S tier act box %dx%d in row %d", s0a.px, s0a.h, s0.row_h);
    }
    CHECK(mui_aa_list_clamp_active(5, 0) == -1 && mui_aa_list_clamp_active(-3, 4) == 0 && mui_aa_list_clamp_active(9, 4) == 3, "active clamp");
    CHECK(mui_aa_list_clamp_first(7, 5, 10) == 5 && mui_aa_list_clamp_first(3, 5, 4) == 0 && mui_aa_list_clamp_first(-1, 5, 10) == 0, "first clamp");
    CHECK(mui_aa_list_move(0, 0, 5, MUI_AA_LIST_KEY_DOWN) == -1, "empty list has no active row");
    CHECK(mui_aa_list_move(0, 1, 5, MUI_AA_LIST_KEY_DOWN) == 0 && mui_aa_list_move(0, 1, 5, MUI_AA_LIST_KEY_UP) == 0, "one row stays");
    CHECK(mui_aa_list_move(0, 100, 10, MUI_AA_LIST_KEY_UP) == 0 && mui_aa_list_move(99, 100, 10, MUI_AA_LIST_KEY_DOWN) == 99, "no wrap");
    a = mui_aa_list_move(50, 100, 10, MUI_AA_LIST_KEY_PAGEDOWN);
    CHECK(a > 50 && a <= 60 && mui_aa_list_move(50, 100, 10, MUI_AA_LIST_KEY_PAGEUP) < 50, "page moves %ld", a);
    CHECK(mui_aa_list_move(50, 100, 10, MUI_AA_LIST_KEY_HOME) == 0 && mui_aa_list_move(50, 100, 10, MUI_AA_LIST_KEY_END) == 99, "home end");
    CHECK(mui_aa_list_scroll_to(0, 10, 100, 25) == 16 && mui_aa_list_scroll_to(40, 10, 100, 25) == 25 && mui_aa_list_scroll_to(5, 10, 100, 7) == 5, "scroll_to");
    mui_aa_list_row_rgb(th.token, MUI_AA_NORMAL, 0, &face, &text);
    CHECK(face == th.token[SEL_GUI_TOKEN_SURFACE] && text == th.token[SEL_GUI_TOKEN_TEXT], "normal row");
    mui_aa_list_row_rgb(th.token, MUI_AA_HOVER, 0, &face, NULL);
    CHECK(face == th.token[SEL_GUI_TOKEN_SURFACE_HOVER], "hover row");
    mui_aa_list_row_rgb(th.token, MUI_AA_SELECTED, 1, &face, &text);
    CHECK(face == th.token[SEL_GUI_TOKEN_SURFACE_PRESSED] && text == th.token[SEL_GUI_TOKEN_ACCENT], "selected playing row");
    CHECK(mui_aa_list_calls() > calls0, "sentinel did not move");
    {
        char f[160];
        uint32_t bp;
        for (bp = 0; bp < 4; bp++) {
            const char* p;
            int n = 0;
            mui_columns_format(bp, f, sizeof f, 256);
            for (p = f; (p = strstr(p, "DELTA=16 BAR")) != NULL; p++) {
                n++;
            }
            CHECK(n == (int)mui_columns_for(bp, (uint8_t[8]){0}) - 1 || n >= 1, "format '%s' DELTA count %d", f, n);
            CHECK(strstr(f, "DELTA=16") != NULL, "format '%s' carries DELTA=16", f);
        }
    }
}

/* I667i2 mui-list-cols (design 3.6): column widths from weights and fixed samples, title row height, header colours, lyrics lines. */
static void test_list_cols(void) {
    up_list_t m;
    txt_theme th;
    uint32_t calls0 = mui_aa_list_calls(), muted = 0, divider = 0;
    int weight[3] = {40, 25, 25}, fixed[3] = {0, 0, 0}, out[3], sum, k;
    int wf[5] = {40, 25, 0, 0, 0}, ff[5] = {0, 0, 0, 56, 48}, o5[5];
    int w[MUI_COL_COUNT];
    char f[160], line[16];
    uint32_t bp, n;
    txt_theme_default(&th);
    up_list_metrics(13, 256, &m);
    mui_aa_list_col_widths(&m, 600, 3, weight, fixed, out);
    sum = out[0] + out[1] + out[2];
    /* I1079b: the shared splitter hands the integer remainder to the last weighted column, so the row is filled to the pixel. */
    CHECK(out[0] > out[1] && out[2] >= out[1] && out[2] - out[1] <= 2 && sum + 2 * (2 * m.gap + 1) + 2 * m.pad_x == 600, "weighted widths %d %d %d (sum %d)", out[0], out[1], out[2], sum);
    mui_aa_list_col_widths(&m, 600, 5, wf, ff, o5);
    CHECK(o5[3] == 56 && o5[4] == 48 && o5[0] > o5[1] && o5[0] + o5[1] + o5[3] + o5[4] <= 600, "fixed columns keep their width: %d %d %d", o5[0], o5[3], o5[4]);
    mui_aa_list_col_widths(&m, 20, 3, weight, fixed, out);
    CHECK(out[0] >= 0 && out[1] >= 0 && out[2] >= 0, "a narrow list never gets a negative width");
    CHECK(mui_aa_list_title_h(&m, 1) == m.row_h && mui_aa_list_title_h(&m, 0) == 0, "title row is one row high, none without a title");
    mui_aa_list_header_rgb(th.token, &muted, &divider);
    CHECK(muted == th.token[SEL_GUI_TOKEN_TEXT_MUTED] && divider == th.token[SEL_GUI_TOKEN_DIVIDER], "header colours are the TEXT_MUTED and DIVIDER tokens");
    CHECK(mui_aa_list_calls() > calls0, "sentinel did not move");
    for (bp = 0; bp < 4; bp++) {
        n = mui_columns_weights(bp, w);
        mui_columns_format(bp, f, sizeof f, 256);
        CHECK(n == mui_columns_for(bp, (uint8_t[MUI_COL_COUNT]){0}) && n >= 1 && n <= MUI_COL_COUNT, "bp %u columns %u", (unsigned)bp, (unsigned)n);
        for (k = 0; k < (int)n; k++) {
            char want[16];
            snprintf(want, sizeof want, "W=%d", w[k]);
            CHECK(w[k] >= 0 && (w[k] == 0 || strstr(f, want) != NULL), "bp %u: weight %d of column %d not in format '%s'", (unsigned)bp, w[k], k, f);
        }
    }
    CHECK(mui_text_lines(NULL) == 0 && mui_text_lines("") == 0 && mui_text_lines("a") == 1 && mui_text_lines("a\nb") == 2 && mui_text_lines("a\nb\n") == 2 && mui_text_lines("a\n\nb") == 3, "line count");
    mui_text_line("one\ntwo\nthree", 1, line, sizeof line);
    CHECK(strcmp(line, "two") == 0, "line 1 '%s'", line);
    mui_text_line("one\ntwo\nthree", 2, line, sizeof line);
    CHECK(strcmp(line, "three") == 0, "line 2 '%s'", line);
    mui_text_line("one\ntwo", 5, line, sizeof line);
    CHECK(line[0] == '\0', "past the last line is empty");
    mui_text_line("abcdefghijklmnop", 0, line, 6);
    CHECK(strcmp(line, "abcde") == 0, "cut to the buffer: '%s'", line);
}

/* I667i mui-list-source: the cycle popup is an AAList, the lists of the middle column carry the left pad, both classes are built, freed once,
 * drawn through the shared helpers, hold no colour literal and no pen code. */
static void test_list_source(void) {
    char* ui = slurp(UI_SOURCE);
    char* cy = slurp(AACYCLE_SOURCE);
    char* ls = slurp(AALIST_SOURCE);
    char* sc = slurp(AASCROLLER_SOURCE);
    char* cm = slurp(MUI_CMAKE);
    CHECK(ui != NULL && cy != NULL && ls != NULL && sc != NULL && cm != NULL, "sources readable");
    if (ui == NULL || cy == NULL || ls == NULL || sc == NULL || cm == NULL) {
        return;
    }
    CHECK(count_of(cy, "MUIC_List") == 0 && count_of(cy, "UP_NewList(") == 1, "popup must be an AAList: stock %d, aalist %d", count_of(cy, "MUIC_List"), count_of(cy, "UP_NewList("));
    CHECK(count_of(cy, "UPA_List_Picked") >= 1, "popup listens to UPA_List_Picked");
    CHECK(count_of(ui, "mui_aalist_class_free(") == 1, "AAList class freed once in mui_close");
    /* I667i2 (design 3.6): main, info, tracks, help and lyrics lists are AALists; no stock list, floattext or listview is left. */
    CHECK(count_of(ui, "MUIC_List") == 0 && count_of(ui, "MUIC_Floattext") == 0 && count_of(ui, "MUIC_Listview") == 0, "stock list classes left in mui_ui.c: %d %d %d",
          count_of(ui, "MUIC_List"), count_of(ui, "MUIC_Floattext"), count_of(ui, "MUIC_Listview"));
    CHECK(count_of(ui, "MUIM_List_") == 0 && count_of(ui, "MUIA_List_") == 0 && count_of(ui, "mui_list_pad_x") == 0, "stock list calls left in mui_ui.c");
    CHECK(count_of(ui, "mui_aalist_new(") == 6 && /* I1175 2cab9cf1: + the Sources page list src_list, the 6th */  count_of(ui, "mui_string_aalist(") == 6, /* I774n 9bb399c1: + the song info section lists built in a loop (info_list became si_list[k]), the 6th */ "AAList builders: new %d, string %d", count_of(ui, "mui_aalist_new("), count_of(ui, "mui_string_aalist("));
    CHECK(count_of(ui, "sp.cols = &s->main_cols;") == 1 && count_of(ui, "sp.title = 1;") == 1 && count_of(ui, "sp.double_pick = 1;") == 3 && count_of(ui, "sp.no_select = 1;") == 1,          "main list columns, title row, double pick and lyrics no_select");
    CHECK(count_of(ui, "UPA_List_Columns") == 1 && count_of(ui, "UPA_List_Playing") == 1 && count_of(ui, "UPA_List_Picked") == 13, /* I774n 9bb399c1: + the song info section list pick notify; I1175 2cab9cf1: + src_list notify and read-back; I1440q2: + info_list notify and read-back */ "columns %d, playing %d, picked %d", count_of(ui, "UPA_List_Columns"),
          count_of(ui, "UPA_List_Playing"), count_of(ui, "UPA_List_Picked"));
    /* I1542: the main list carries the Mac hover row action strip; AAList draws it with the shared icon helper and hit-tests it with act_at. */
    CHECK(count_of(ui, "UPA_List_RowActs") == 1 && count_of(ui, "CTL_ROW_ACT") == 3 && count_of(ui, "\"play\", \"heart\", \"list\", \"plus\", \"ellipsis\"") == 1,
          "main list row actions: acts %d, id %d", count_of(ui, "UPA_List_RowActs"), count_of(ui, "CTL_ROW_ACT"));
    CHECK(count_of(ls, "aa_icon(") == 1 && count_of(ls, "mui_aa_list_act_at(") == 1 && count_of(ls, "UPA_List_RowAct") >= 3, "AAList row action strip draw or hit test missing");
    CHECK(count_of(ui, "mui_list_display(&g_list_hook") == 2 && strstr(ui, "static const char* mui_main_cell(") != NULL, "cells come from the display hook");
    CHECK(strstr(ui, "mui_text_lines(s->np_lyric_buf)") != NULL && strstr(ui, "mui_text_line(s->np_lyric_buf") != NULL, "lyrics rows from the pure line helpers");
    CHECK(strstr(ui, "aa_live(") == NULL || strstr(ui, "_win(obj) != NULL") == NULL, "aa_live, not _win, guards a live object");
    {
        char* lv = slurp(LISTVIEW_SOURCE);
        CHECK(lv != NULL && strstr(lv, "MUIC_Group") != NULL && strstr(lv, "MUIC_Listview") == NULL && strstr(lv, "MUIA_Group_Child") != NULL && strstr(lv, "ReturnID") != NULL,
              "Selecta_Listview is a Group around the AAList and still sends the song menu ReturnID");
        free(lv);
    }
    CHECK(strstr(ls, "mui_aa_list_row_rgb(") != NULL && strstr(ls, "mui_aa_list_move(") != NULL && strstr(ls, "mui_aa_list_col_x(") != NULL && strstr(ls, "aa_round_fill(") != NULL,
          "list does not draw through the shared helpers");
    CHECK(strstr(sc, "mui_aa_scroller_geom(") != NULL && strstr(sc, "mui_aa_scroller_rgb(") != NULL && strstr(sc, "aa_round_fill(") != NULL, "scroller does not draw through the shared helpers");
    CHECK(strstr(ls, "UP_NewScroller(") != NULL && strstr(ls, "mui_aascroller_class_free(") != NULL, "list builds and frees its scroller");
    CHECK(strstr(ls, "ObtainBestPenA") == NULL && strstr(ls, "0x1") == NULL && strstr(sc, "ObtainBestPenA") == NULL && strstr(sc, "0x3") == NULL, "no pen code or colour literal in the classes");
    CHECK(strstr(cm, "mui_aalist_class.c") != NULL && strstr(cm, "mui_aascroller_class.c") != NULL, "classes not in the build");
    free(ui);
    free(cy);
    free(ls);
    free(sc);
    free(cm);
}

/* I667m (design 3.11): the tier icon table and the icon:text ratio, with a baked body for every icon at every tier size. */
static void test_icon_ratio(void) {
    static const int rows[4] = {256, 600, 800, 1024}, want_icon[4] = {12, 18, 20, 24}, want_font[4] = {8, 13, 15, 17};
    int t;
    uint32_t i, before;
    for (t = 0; t < 4; t++) {
        up_metrics_t m;
        up_metrics(up_font_px(rows[t], 640), &m);
        CHECK(m.icon_px == want_icon[t] && m.font_px == want_font[t], "tier rows %d: icon %d font %d", rows[t], m.icon_px, m.font_px);
        if (t > 0) {
            CHECK(m.icon_px * 10 >= m.font_px * 13 && m.icon_px * 10 <= m.font_px * 15, "tier rows %d: icon %d to font %d is outside 1.3 to 1.5", rows[t], m.icon_px, m.font_px);
        }
        CHECK(t == 0 || m.height == (m.font_px > m.icon_px ? m.font_px : m.icon_px) + 2 * m.pad_y, "height formula tier %d", t);
        for (i = 0; i < mui_icon_body_count; i++) {
            CHECK(mui_icon_body((int)i, m.icon_px) != NULL, "icon %u has no %d px body", (unsigned)i, m.icon_px);
        }
    }
    before = mui_icon_body_lookups(18);
    CHECK(mui_icon_body(0, 18) != NULL && mui_icon_body_lookups(18) == before + 1, "sentinel: the 18 px body set is the one looked up on tier M");
}

/* I965: list, slider and scroller metrics read the screen aspect like button, cycle, field and panel; tight at 512, square values unchanged at 256. */
static void test_tight_pad(void) {
    up_list_t l;
    up_slider_t s;
    up_scroller_t sc;
    up_metrics_t b;
    uint32_t tok[SEL_GUI_TOKEN_COUNT] = {0};
    int px, py;
    tok[SEL_GUI_TOKEN_SPACING] = 8;
    up_list_metrics(0, 256, &l);
    up_slider_metrics(0, 256, &s);
    up_scroller_metrics(0, 256, &sc);
    CHECK(l.pad_x == 6 && l.pad_y == 2 && l.gap == 6, "square list pad %d,%d gap %d", l.pad_x, l.pad_y, l.gap);
    CHECK(s.height == 12 && s.track_h == 2, "square slider height %d track %d", s.height, s.track_h);
    CHECK(sc.width == 6, "square scroller width %d", sc.width);
    up_metrics_aspect(0, 512, &b);
    up_list_metrics(0, 512, &l);
    up_slider_metrics(0, 512, &s);
    up_scroller_metrics(0, 512, &sc);
    CHECK(l.pad_x == b.pad_x && l.pad_x == 4, "tight list pad_x %d (button %d)", l.pad_x, b.pad_x);
    CHECK(l.pad_y == 1 && l.gap == b.icon_gap && l.gap == 4, "tight list pad_y %d gap %d", l.pad_y, l.gap);
    CHECK(s.height == 6 && s.track_h == 1, "tight slider height %d track %d", s.height, s.track_h);
    CHECK(sc.width == 4, "tight scroller width %d", sc.width);
    {
        /* I685e1: the aspect is an argument, not a global: one process answers 256 and 512 side by side, for all five metrics and the icons. */
        mui_aa_cycle_t c1, c2;
        mui_aa_field_t f1, f2;
        up_list_t l1, l2;
        up_slider_t s1, s2;
        up_scroller_t k1, k2;
        mui_aa_cycle_metrics(0, 256, &c1);
        mui_aa_cycle_metrics(0, 512, &c2);
        mui_aa_field_metrics(0, 256, &f1);
        mui_aa_field_metrics(0, 512, &f2);
        up_list_metrics(0, 256, &l1);
        up_list_metrics(0, 512, &l2);
        up_slider_metrics(0, 256, &s1);
        up_slider_metrics(0, 512, &s2);
        up_scroller_metrics(0, 256, &k1);
        up_scroller_metrics(0, 512, &k2);
        CHECK(c1.height == 14 && c1.pad_x == 6 && c2.height == 12 && c2.pad_x == 4, "cycle 256: %d,%d 512: %d,%d", c1.height, c1.pad_x, c2.height, c2.pad_x);
        CHECK(f1.height == 14 && f2.height == 12 && f1.pad_x == 8 && f2.pad_x == 8 && f1.pad_y == 2 && f2.pad_y == 2, "field 256: %d 512: %d", f1.height, f2.height);
        CHECK(l1.pad_x == 6 && l1.pad_y == 2 && l1.gap == 6 && l2.pad_x == 4 && l2.pad_y == 1 && l2.gap == 4, "list 256/512 side by side");
        CHECK(s1.height == 12 && s1.track_h == 2 && s2.height == 6 && s2.track_h == 1, "slider 256/512 side by side");
        CHECK(k1.width == 6 && k2.width == 4, "scroller 256: %d 512: %d", k1.width, k2.width);
        CHECK(mui_model_icon_px(256) == 18 && mui_model_icon_h(256) == 18 && mui_model_icon_px(512) == 16 && mui_model_icon_h(512) == 8, "icon 256: %dx%d 512: %dx%d",
              mui_model_icon_px(256), mui_model_icon_h(256), mui_model_icon_px(512), mui_model_icon_h(512));
    }
    mui_aa_panel_pad(tok, 512, &px, &py);
    CHECK(mui_aa_balance_width(tok, 0) == mui_aa_panel_spacing(tok) / 2, "balance width %d is half the SPACING token", mui_aa_balance_width(tok, 0));
    /* I685w run 5: card pad is 3 SPACING units (Mac 24 px over 8); tall pixels pack across by half. */
    CHECK(px == 12 && py == up_rows(24, 512), "tight panel pad %d,%d", px, py);
    mui_aa_panel_pad(tok, 256, &px, &py);
    CHECK(px == 24 && py == 24, "square panel pad %d,%d is the Mac 24 px", px, py);
    mui_aa_panel_role_pad(MUI_AA_PANEL_SURFACE, &px, &py);
    CHECK(px == 12 && py == 12, "nested Surface card pad %d,%d is the Mac 12 px", px, py);
    px = py = 24;
    mui_aa_panel_role_pad(MUI_AA_PANEL_RAISED, &px, &py);
    CHECK(px == 24 && py == 24, "Raised card pad %d,%d changed", px, py);
    /* I685w run 6: group gaps 8 inside a card, 16 between cards (Mac 8/16 over SPACING 8); tall pixels pack across by half. */
    up_panel_gap(mui_aa_panel_spacing(tok), 256, 0, &px, &py);
    CHECK(px == 8 && py == 8, "card gap %d,%d", px, py);
    up_panel_gap(mui_aa_panel_spacing(tok), 256, 1, &px, &py);
    CHECK(px == 16 && py == 16, "page gap %d,%d", px, py);
    up_panel_gap(mui_aa_panel_spacing(tok), 512, 1, &px, &py);
    CHECK(px == 8 && py == up_rows(16, 512), "tight page gap %d,%d", px, py);
}

/* I972: on RTG 800x600 the text stayed 8 px: the own screen kept the Workbench font, and MUI's stock objects and the PLAIN
 * backend (rig 2 has no ttengine) draw in it. The screen font follows up_font_px, and mui_screen_open passes it as SA_Font. */
static void test_screen_font(void) {
    up_screen_font_t f = {NULL, 0};
    char* ui;
    CHECK(up_screen_font(up_font_px(256, 640), &f) == 0, "256 rows keep the Workbench font");
    CHECK(up_screen_font(up_font_px(600, 800), &f) == 1 && f.ysize == 13 && strcmp(f.name, "helvetica.font") == 0,
          "800x600: helvetica 13, got %d", f.ysize);
    CHECK(up_screen_font(up_font_px(480, 640), &f) == 1 && f.ysize == 13, "640x480: 13, got %d", f.ysize);
    CHECK(up_screen_font(up_font_px(768, 1024), &f) == 1 && f.ysize == 15, "1024x768: 15, got %d", f.ysize);
    CHECK(up_screen_font(up_font_px(1024, 1280), &f) == 1 && f.ysize == 18, "1280x1024: 18, got %d", f.ysize);
    CHECK(up_screen_font(4, &f) == 1 && f.ysize == 9, "smallest stock size is the floor, got %d", f.ysize);
    ui = slurp(UI_SOURCE);
    CHECK(ui != NULL && strstr(ui, "up_screen_font(up_font_px(") != NULL && strstr(ui, "SA_Font : TAG_IGNORE, (ULONG)font") != NULL &&
              strstr(ui, "OpenDiskFont(") != NULL,
          "mui_screen_open opens the tier font and passes it to OpenScreenTags");
    /* I972c: MUI ignores the screen font; the window roots carry MUIA_Font = the tier TextFont, kept open until the screen closes. */
    CHECK(ui != NULL && strstr(ui, "WindowContents, s->root = VGroup, TH_FONT TH_TAGS(") != NULL,
          "the main window root group gets the tier font (TH_FONT)");
    CHECK(ui != NULL && strstr(ui, "col = MUI_NewObject((char*)MUIC_Group, TH_FONT TAG_DONE)") != NULL,
          "the dialog window root column gets the tier font");
    CHECK(ui != NULL && strstr(ui, "g_scr_font == NULL) {\n        return (ULONG)TAG_IGNORE;") != NULL &&
              strstr(ui, "g_font_applied++;\n    return (ULONG)MUIA_Font;") != NULL,
          "no tier font: TAG_IGNORE; with one: MUIA_Font and the applied count moves");
    CHECK(ui != NULL && strstr(ui, "tier font on %d window roots") != NULL, "the sentinel line reports the applied count");
    {
        const char* dispose = ui != NULL ? strstr(ui, "MUI_DisposeObject(s->app); /* closes the window") : NULL;
        const char* close_scr = dispose != NULL ? strstr(dispose, "mui_screen_close();") : NULL;
        CHECK(close_scr != NULL && close_scr - dispose < 1200, "the font closes (mui_screen_close) only after the app is disposed");
    }
    free(ui);
}

int main(int argc, char** argv) {
    const char* t = argc > 1 ? argv[1] : "";
    if (!strcmp(t, "screen-font")) {
        test_screen_font();
    } else if (!strcmp(t, "tight-pad")) {
        test_tight_pad();
    } else if (!strcmp(t, "icon-ratio")) {
        test_icon_ratio();
    } else if (!strcmp(t, "round")) {
        test_round();
    } else if (!strcmp(t, "ramp")) {
        test_ramp();
    } else if (!strcmp(t, "state")) {
        test_state();
    } else if (!strcmp(t, "tokens")) {
        test_tokens();
    } else if (!strcmp(t, "check")) {
        test_check();
    } else if (!strcmp(t, "text-maxw")) {
        test_text_maxw();
    } else if (!strcmp(t, "text-fit")) {
        test_text_fit();
    } else if (!strcmp(t, "text-tone")) {
        test_text_tone();
    } else if (!strcmp(t, "dialog-source")) {
        test_dialog_source();
    } else if (!strcmp(t, "text-source")) {
        test_text_source();
    } else if (!strcmp(t, "panel-source")) {
        test_panel_source();
    } else if (!strcmp(t, "tabs")) {
        test_tabs();
    } else if (!strcmp(t, "tabs-source")) {
        test_tabs_source();
    } else if (!strcmp(t, "balance-geom")) {
        test_balance_geom();
    } else if (!strcmp(t, "jam-source")) {
        test_jam_source();
    } else if (!strcmp(t, "balance-source")) {
        test_balance_source();
    } else if (!strcmp(t, "slider-partial")) {
        test_slider_partial();
    } else if (!strcmp(t, "slider-geom")) {
        test_slider_geom();
    } else if (!strcmp(t, "btn-align")) {
        test_btn_align();
    } else if (!strcmp(t, "transport-icons")) {
        test_transport_icons();
    } else if (!strcmp(t, "slider-source")) {
        test_slider_source();
    } else if (!strcmp(t, "cycle-step")) {
        test_cycle_step();
    } else if (!strcmp(t, "cycle-source")) {
        test_cycle_source();
    } else if (!strcmp(t, "i667n")) {
        test_i667n();
    } else if (!strcmp(t, "i667n-root")) {
        test_i667n_root();
    } else if (!strcmp(t, "field-plan")) {
        test_field_plan();
    } else if (!strcmp(t, "field-source")) {
        test_field_source();
    } else if (!strcmp(t, "field-placeholder")) {
        test_field_placeholder();
    } else if (!strcmp(t, "field-draw-flags")) {
        test_field_draw_flags();
    } else if (!strcmp(t, "scroller-geom")) {
        test_scroller_geom();
    } else if (!strcmp(t, "list-rows")) {
        test_list_rows();
    } else if (!strcmp(t, "list-cols")) {
        test_list_cols();
    } else if (!strcmp(t, "list-source")) {
        test_list_source();
    } else {
        printf("usage: round|ramp|state|tokens\n");
        return 2;
    }
    if (failures) {
        return 1;
    }
    printf("ok %s\n", t);
    return 0;
}
