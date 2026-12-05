/* I1442b: the shared drill rules lifted into src/uimodel/drill.c (key round-trip, crumbs, engine-find, filterable, count). */
#include <selecta/engine.h>
#include <selecta/uimodel/browse.h>
#include <selecta/uimodel/drill.h>

#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            g_fail++; \
            printf("FAIL line %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

static void roundtrip(const char* src, const char* path, uint32_t skip, const char* find) {
    char key[192], s[64], p[160], f[64];
    uint32_t sk = 99u;
    sel_uim_drill_key(src, path, skip, find, key, sizeof key);
    sel_uim_drill_key_parse(key, s, sizeof s, p, sizeof p, &sk, f, sizeof f);
    CHECK(strcmp(s, src) == 0 && strcmp(p, path) == 0 && sk == skip && strcmp(f, find) == 0, "roundtrip [%s][%s] -> [%s][%s] %u [%s]", src, path, s, p, (unsigned)sk, f);
}

static void crumb_src(const char* src, const char* path, uint32_t want_n, const char* last_label, const char* last_path) {
    char l[4][96], c[4][160];
    uint32_t n = sel_uim_drill_crumbs(src, "Modland", path, l, c);
    CHECK(n == want_n && strcmp(l[n - 1u], last_label) == 0 && strcmp(c[n - 1u], last_path) == 0, "crumbs %s [%s] last [%s] [%s]", src, path, l[n - 1u], c[n - 1u]);
}

static void crumb(const char* path, uint32_t want_n, const char* last_label, const char* last_path) {
    char l[4][96], c[4][160];
    uint32_t n = sel_uim_drill_crumbs("modland", "Modland", path, l, c);
    CHECK(n == want_n && strcmp(l[0], "Modland") == 0, "crumbs [%s] n=%u", path, (unsigned)n);
    CHECK(n == want_n && strcmp(l[n - 1u], last_label) == 0 && strcmp(c[n - 1u], last_path) == 0, "crumbs [%s] last [%s] [%s]", path, l[n - 1u], c[n - 1u]);
}

int main(void) {
    char out[64];
    roundtrip("hvsc", "", 0u, "");
    roundtrip("hvsc", "formats", 0u, "");
    roundtrip("hvsc", "formats", 200u, "");
    roundtrip("hvsc", "format\x1f" "Protracker", 0u, "pro");
    roundtrip("hvsc", "format\x1f" "Protracker\x1f" "Artist 1", 400u, "x y");
    crumb("", 1u, "Modland", "");
    crumb("formats", 2u, "Formats", "formats");
    crumb("radio", 2u, "Radio", "radio"); /* RADIO-UNDER-SOURCE-8C4F: Modules.pl > Radio read "Modules.pl > New" */
    crumb("format\x1f" "Protracker", 3u, "Protracker", "format\x1f" "Protracker");
    crumb("format\x1f" "Protracker\x1f" "Artist 1", 4u, "Artist 1", "format\x1f" "Protracker\x1f" "Artist 1");
    crumb("platform\x1f" "amiga", 3u, "Amiga", "platform\x1f" "amiga");
    crumb("tags", 2u, "Tags", "tags");
    { /* I1521c: the browse facets */
        char ch[160], up[160], lab[96], rl[420];
        CHECK(sel_uim_drill_child("modland", "years", SEL_DRILL_PAGE_GROUPS, "2005", ch, sizeof ch) && strcmp(ch, "year\x1f" "2005") == 0, "years child [%s]", ch);
        CHECK(sel_uim_drill_child("modland", "year\x1f" "2005", SEL_DRILL_PAGE_GROUPS, "Jogeir", ch, sizeof ch) && strcmp(ch, "year\x1f" "2005\x1f" "Jogeir") == 0, "year artist child [%s]", ch);
        CHECK(sel_uim_drill_child("deepsid", "year\x1f" "1991", SEL_DRILL_PAGE_GROUPS, "X", ch, sizeof ch) && strcmp(ch, "event\x1f" "X") == 0, "deepsid compo year child [%s]", ch);
        CHECK(sel_uim_drill_child("modland", "letters", SEL_DRILL_PAGE_GROUPS, "M", ch, sizeof ch) && strcmp(ch, "letter\x1f" "M") == 0, "letters child [%s]", ch);
        CHECK(sel_uim_drill_child("modland", "chips", SEL_DRILL_PAGE_GROUPS, "6581", ch, sizeof ch) && strcmp(ch, "chip\x1f" "6581") == 0, "chips child [%s]", ch);
        CHECK(sel_uim_drill_child("modland", "albums", SEL_DRILL_PAGE_GROUPS, "Zak", ch, sizeof ch) && strcmp(ch, "album\x1f" "Zak") == 0, "albums child [%s]", ch);
        sel_uim_drill_up("letter\x1f" "M\x1f" "Mr X", up, sizeof up);
        CHECK(strcmp(up, "letter\x1f" "M") == 0, "up songs [%s]", up);
        sel_uim_drill_up("letter\x1f" "M", up, sizeof up);
        CHECK(strcmp(up, "letters") == 0, "up letter [%s]", up);
        sel_uim_drill_up("group\x1f" "Fairlight", up, sizeof up);
        CHECK(strcmp(up, "groups") == 0, "up group [%s]", up);
        sel_uim_drill_label("modland", SEL_DRILL_PAGE_GROUPS, "letters", "#", lab, sizeof lab);
        CHECK(strcmp(lab, "# (other)") == 0, "letter hash label [%s]", lab);
        sel_uim_drill_label("modland", SEL_DRILL_PAGE_GROUPS, "year\x1f" "2005", "", lab, sizeof lab);
        CHECK(strcmp(lab, "Unknown artist") == 0, "year unknown artist [%s]", lab);
        crumb("years", 2u, "Years", "years");
        crumb("year\x1f" "2005\x1f" "Jogeir", 4u, "Jogeir", "year\x1f" "2005\x1f" "Jogeir");
        CHECK(sel_uim_drill_engine_find("years") && sel_uim_drill_engine_find("letters") && sel_uim_drill_engine_find("letter\x1f" "M") &&
                  !sel_uim_drill_engine_find("letter\x1f" "M\x1f" "X") && !sel_uim_drill_engine_find("groups") && !sel_uim_drill_engine_find("album\x1f" "X"), "facet engine find");
        sel_uim_drill_radio_line("modland", "artist\x1f" "A \"B\"", rl, sizeof rl);
        CHECK(strcmp(rl, "DRILL_RADIO \"modland\x1f" "artist\x1f" "A \\\"B\\\"\"") == 0, "radio line [%s]", rl);
        sel_uim_drill_radio_line("deepsid", "", rl, sizeof rl);
        CHECK(rl[0] == '\0', "no radio for deepsid");
    }
    crumb_src("hvsc", "formats", 2u, "Categories", "formats"); /* I1559: HVSC formats are its top folders */
    crumb_src("hvsc", "format\x1f" "HVSC - Games", 3u, "HVSC - Games", "format\x1f" "HVSC - Games");
    sel_uim_drill_label("hvsc", SEL_DRILL_PAGE_ROOT, "", "formats", out, sizeof out);
    CHECK(strcmp(out, "Categories") == 0, "hvsc root [%s]", out);
    sel_uim_drill_label("modland", SEL_DRILL_PAGE_ROOT, "", "formats", out, sizeof out);
    CHECK(strcmp(out, "Formats") == 0, "modland root [%s]", out);
    sel_uim_drill_label("hvsc", SEL_DRILL_PAGE_ROOT, "", "artists", out, sizeof out);
    CHECK(strcmp(out, "Artists") == 0, "hvsc artists root [%s]", out);
    CHECK(sel_uim_drill_engine_find("formats") && sel_uim_drill_engine_find("artists") && sel_uim_drill_engine_find("format\x1f" "X"), "engine find yes");
    CHECK(!sel_uim_drill_engine_find("platforms") && !sel_uim_drill_engine_find("") && !sel_uim_drill_engine_find("format\x1f" "X\x1f" "Y") &&
              !sel_uim_drill_engine_find("formatsx") && !sel_uim_drill_engine_find("tags"), "engine find no");
    CHECK(sel_uim_drill_filterable(SEL_DRILL_PAGE_GROUPS, "formats", 200u, 200u, ""), "engine level any window");
    CHECK(!sel_uim_drill_filterable(SEL_DRILL_PAGE_GROUPS, "formats", 0u, 0u, ""), "engine level empty hidden");
    CHECK(sel_uim_drill_filterable(SEL_DRILL_PAGE_GROUPS, "formats", 0u, 0u, "zz"), "engine level kept while a find is active");
    CHECK(sel_uim_drill_filterable(SEL_DRILL_PAGE_GROUPS, "platforms", 20u, 0u, ""), "local level one window");
    CHECK(!sel_uim_drill_filterable(SEL_DRILL_PAGE_GROUPS, "platforms", 200u, 0u, ""), "local level full window hidden");
    CHECK(!sel_uim_drill_filterable(SEL_DRILL_PAGE_GROUPS, "platforms", 20u, 200u, ""), "local level skipped hidden");
    /* HVSCFILTER-D4F7: the category page filters its loaded rows like a one-window group list (Johan: typing there did nothing) */
    CHECK(sel_uim_drill_filterable(SEL_DRILL_PAGE_ROOT, "", 4u, 0u, ""), "root filters its rows");
    CHECK(!sel_uim_drill_filterable(SEL_DRILL_PAGE_ROOT, "", 0u, 0u, ""), "empty root has no field");
    sel_uim_drill_count(SEL_DRILL_PAGE_ROOT, "4", out, sizeof out);
    CHECK(strcmp(out, "4") == 0, "root count [%s]", out);
    sel_uim_drill_count(SEL_DRILL_PAGE_GROUPS, "1333", out, sizeof out);
    CHECK(strcmp(out, "1333 songs") == 0, "group count [%s]", out);
    sel_uim_drill_count(SEL_DRILL_PAGE_GROUPS, "", out, sizeof out);
    CHECK(out[0] == '\0', "unknown count");
    if (g_fail == 0) {
        printf("uim_drill_ok\n");
    }
    return g_fail != 0;
}
