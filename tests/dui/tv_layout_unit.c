/* dui-tv-layout (I1522 T1, T20): the TV grid scales by height / 1080, a 21:9 canvas keeps side margins, keys 1-6 pick the
 * scenes, Escape leaves and G toggles the grid. */
#include "tv_layout.h"

#include <stdio.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int safe_is(int32_t w, int32_t h, int32_t x, int32_t y, int32_t sw, int32_t sh) {
    sel_tv_layout L;
    sel_tv_layout_make(&L, w, h);
    return L.sx == x && L.sy == y && L.sw == sw && L.sh == sh;
}

int main(void) {
    static const int sizes[] = {11, 12, 13, 14, 15, 16, 18, 22, 24, 32};
    sel_tv_layout L;
    int32_t x, w;
    int scene = -1, k;
    CHECK(safe_is(1920, 1080, 96, 60, 1728, 960));
    CHECK(safe_is(2560, 1440, 128, 80, 2304, 1280));
    CHECK(safe_is(3840, 2160, 192, 120, 3456, 1920));
    CHECK(safe_is(2560, 1080, 320 + 96, 60, 1728, 960)); /* 21:9: the 16:9 frame centred, 320 px margins each side */
    CHECK(safe_is(1440, 1080, 72, 180, 1296, 720));      /* 4:3: scaled by width (0.75), letterboxed */
    sel_tv_layout_make(&L, 1920, 1080);
    sel_tv_cols(&L, 0, 12, &x, &w);
    CHECK(x == 96 && w == 1728);
    sel_tv_cols(&L, 11, 1, &x, &w);
    CHECK(x == 1702 && w == 122);
    CHECK(sel_tv_token(&L, 8) == 16 && sel_tv_token(&L, 6) == 12); /* TV value = desktop token x 2 */
    CHECK(sel_tv_font(&L, 36, 65536, sizes, 10) == 32 && sel_tv_font(&L, 26, 65536, sizes, 10) == 24);
    sel_tv_layout_make(&L, 3840, 2160);
    sel_tv_cols(&L, 3, 6, &x, &w);
    CHECK(x == 2 * (96 + 3 * 146) && w == 2 * (6 * 146 - 24));
    CHECK(sel_tv_font(&L, 26, 2 * 65536, sizes, 10) == 24); /* 4K on a Retina scale of 2 */
    for (k = 0; k < SEL_TV_SCENES; k++) {
        CHECK(sel_tv_key('1' + (uint32_t)k, &scene) == SEL_TV_KEY_SCENE && scene == k);
    }
    CHECK(sel_tv_key('7', &scene) == SEL_TV_KEY_NONE && scene == SEL_TV_SCENES - 1);
    CHECK(sel_tv_key(27u, &scene) == SEL_TV_KEY_EXIT && sel_tv_key('g', &scene) == SEL_TV_KEY_GRID);
    printf(fails ? "dui-tv-layout FAIL\n" : "dui-tv-layout OK\n");
    return fails != 0;
}
