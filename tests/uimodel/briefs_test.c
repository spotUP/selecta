/* I1306b: the collection page song titles of the shared briefs model (src/uimodel/briefs.c), read from a filled answer buffer. The posted
 * read itself is driven end to end by home-view (text UI); this test covers which row gets which title and when no title is given. */
#include <selecta/uimodel/briefs.h>
#include <stdio.h>
#include <string.h>

static int g_fail;

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

int main(void) {
    /* answer: "title\0artist\0album\0album id\0year\0group\0" per song; song 1 has no title */
    static const char answer[] = "mk tune\0Ann\0Heroes\0" "7\0" "1994\0" "Razor\0" "\0Bob\0\0\0\0\0" "test tune\0\0\0\0\0\0";
    char buf[sizeof answer];
    sel_collection_page pg;
    sel_uim_briefs b;
    const char* t;
    memcpy(buf, answer, sizeof answer);
    memset(&pg, 0, sizeof pg);
    pg.serial = 5u;
    pg.songs = 3u;
    pg.rows = "a.mod\0" "0\0b.mod\0" "0\0c.mod\0" "0\0";
    memset(&b, 0, sizeof b);
    b.buf = buf;
    b.cap = sizeof buf;
    b.serial = 5u;
    b.done = 3u;
    t = sel_uim_briefs_title(&b, &pg, 0);
    CHECK(t != NULL && strcmp(t, "mk tune") == 0);
    /* a song without a catalogued title falls back to the caller's file name */
    CHECK(sel_uim_briefs_title(&b, &pg, 1) == NULL);
    t = sel_uim_briefs_title(&b, &pg, 2);
    CHECK(t != NULL && strcmp(t, "test tune") == 0);
    /* I1521a-DRILLCOL: year and group (songs.publisher) for the Year and Group columns; empty fields and bad field ids give NULL */
    t = sel_uim_briefs_field(&b, &pg, 0, SEL_UIM_BRIEF_YEAR);
    CHECK(t != NULL && strcmp(t, "1994") == 0);
    t = sel_uim_briefs_field(&b, &pg, 0, SEL_UIM_BRIEF_GROUP);
    CHECK(t != NULL && strcmp(t, "Razor") == 0);
    t = sel_uim_briefs_field(&b, &pg, 1, SEL_UIM_BRIEF_ARTIST);
    CHECK(t != NULL && strcmp(t, "Bob") == 0);
    CHECK(sel_uim_briefs_field(&b, &pg, 1, SEL_UIM_BRIEF_YEAR) == NULL);
    CHECK(sel_uim_briefs_field(&b, &pg, 2, SEL_UIM_BRIEF_GROUP) == NULL);
    CHECK(sel_uim_briefs_field(&b, &pg, 0, SEL_UIM_BRIEF_FIELDS) == NULL);
    /* rows past the answer, an answer for another page, and a read still in flight give no title */
    CHECK(sel_uim_briefs_title(&b, &pg, 3) == NULL);
    b.done = 1u;
    CHECK(sel_uim_briefs_title(&b, &pg, 2) == NULL);
    b.done = 3u;
    pg.serial = 6u;
    CHECK(sel_uim_briefs_title(&b, &pg, 0) == NULL);
    pg.serial = 5u;
    b.inflight = 1u;
    CHECK(sel_uim_briefs_title(&b, &pg, 0) == NULL);
    b.inflight = 0u;
    CHECK(sel_uim_briefs_title(NULL, &pg, 0) == NULL);
    /* the buffer bound per song is the desktop's */
    CHECK(sel_uim_briefs_cap(&pg) == 3u * 448u + 16u && sel_uim_briefs_cap(NULL) == 0u);
    /* I1388L-MUIGRID E1: shown-order tile rows, title fallback to the file name, album id, windows */
    {
        static const char ans2[] = "T0\0A0\0\0" "5\0\0\0" "\0\0\0\0\0\0" "T2\0A2\0\0" "9\0\0\0";
        uint32_t ord[3] = {2u, 0u, 1u};
        sel_view_row rows[4];
        char txt[4][128];
        size_t n;
        pg.rows = "dir/a.mod\0" "0\0b:b.mod\0" "0\0c.mod\0" "0\0";
        pg.order = ord;
        pg.shown = 3u;
        b.buf = (char*)ans2;
        b.cap = sizeof ans2;
        n = sel_uim_col_tile_rows(&pg, &b, 0u, 4u, rows, txt);
        CHECK(n == 3u && strcmp(rows[0].text, "T2") == 0 && rows[0].art_id == 9u && strcmp(rows[0].key, "c.mod") == 0);
        CHECK(strcmp(rows[1].text, "T0") == 0 && rows[1].art_id == 5u && strcmp(rows[1].artist, "A0") == 0 && rows[1].id == 1u);
        CHECK(strcmp(rows[2].text, "b.mod") == 0 && rows[2].artist == NULL && rows[2].art_id == 0u && rows[2].kind == (uint32_t)SEL_ROW_HOME);
        pg.shown = 2u; /* a filter hides the last shown row */
        CHECK(sel_uim_col_tile_rows(&pg, &b, 0u, 4u, rows, txt) == 2u);
        CHECK(sel_uim_col_tile_rows(&pg, &b, 1u, 1u, rows, txt) == 1u && strcmp(rows[0].text, "T0") == 0 && rows[0].id == 1u);
        CHECK(sel_uim_col_tile_rows(&pg, &b, 2u, 4u, rows, txt) == 0u);
        pg.shown = 0u;
        CHECK(sel_uim_col_tile_rows(&pg, &b, 0u, 4u, rows, txt) == 0u);
        pg.order = NULL;
        pg.songs = 0u;
        CHECK(sel_uim_col_tile_rows(&pg, NULL, 0u, 4u, rows, txt) == 0u);
        CHECK(sel_uim_col_tile_base(0u, 200u, 64u) == 0u && sel_uim_col_tile_base(100u, 200u, 64u) == 68u);
        CHECK(sel_uim_col_tile_base(199u, 200u, 64u) == 136u && sel_uim_col_tile_base(5u, 10u, 64u) == 0u);
        CHECK(sel_uim_col_view_parse("2") == 2u && sel_uim_col_view_parse("3") == 0u && sel_uim_col_view_parse("12") == 0u &&
              sel_uim_col_view_parse(NULL) == 0u);
    }
    if (g_fail == 0) {
        printf("uim_briefs_ok\n");
    }
    return g_fail != 0;
}
