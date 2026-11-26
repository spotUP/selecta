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
    { /* I1522-LOOK: mockup boxes map to the canvas; Now Playing art 600 at 96,156, the progress bar spans 96..1824 */
        int32_t b[4];
        sel_tv_box(&L, 96, 156, 600, 600, b);
        CHECK(b[0] == 192 && b[1] == 312 && b[2] == 1200 && b[3] == 1200);
        sel_tv_layout_make(&L, 2560, 1080);
        sel_tv_box(&L, 96, 944, 1728, 8, b);
        CHECK(b[0] == 320 + 96 && b[1] == 944 && b[2] == 1728 && b[3] == 8);
        sel_tv_layout_make(&L, 1366, 768); /* a non-integer scale: edges round on both sides, so boxes tile without gaps */
        sel_tv_box(&L, 96, 0, 600, 1, b);
        x = b[0] + b[2];
        sel_tv_box(&L, 696, 0, 64, 1, b);
        CHECK(b[0] == x);
        CHECK(sel_tv_queue_rows() == 7); /* rows 276 + 7 x 100 = 976, inside the safe bottom 1020 */
        CHECK(SEL_TV_QUEUE_TOP + sel_tv_queue_rows() * SEL_TV_QUEUE_ROW <= SEL_TV_FRAME_H - SEL_TV_SAFE_Y);
    }
    for (k = 0; k < SEL_TV_SCENES; k++) {
        CHECK(sel_tv_key('1' + (uint32_t)k, &scene) == SEL_TV_KEY_SCENE && scene == k);
    }
    CHECK(sel_tv_key('7', &scene) == SEL_TV_KEY_NONE && scene == SEL_TV_SCENES - 1);
    /* LOOK6: Tab is the next scene, Shift-Tab the previous one, both wrap */
    CHECK(sel_tv_key(9u, &scene) == SEL_TV_KEY_SCENE && scene == 0);
    CHECK(sel_tv_key(9u, &scene) == SEL_TV_KEY_SCENE && scene == 1);
    CHECK(sel_tv_key(SEL_TV_CODE_BACK_TAB, &scene) == SEL_TV_KEY_SCENE && scene == 0);
    CHECK(sel_tv_key(SEL_TV_CODE_BACK_TAB, &scene) == SEL_TV_KEY_SCENE && scene == SEL_TV_SCENES - 1);
    CHECK(sel_tv_key(27u, &scene) == SEL_TV_KEY_EXIT && sel_tv_key('g', &scene) == SEL_TV_KEY_GRID);
    /* I1522 LOOK7: the fade curve starts at 0, is half way at half time, ends at 1 and stays there; no length = done */
    CHECK(sel_tv_ease(0u, 700u) == 0 && sel_tv_ease(350u, 700u) == 32768 && sel_tv_ease(700u, 700u) == 65536);
    CHECK(sel_tv_ease(175u, 700u) < 16384 && sel_tv_ease(525u, 700u) > 49152 && sel_tv_ease(9000u, 700u) == 65536);
    CHECK(sel_tv_ease(5u, 0u) == 65536);
    printf(fails ? "dui-tv-layout FAIL\n" : "dui-tv-layout OK\n");
    return fails != 0;
}
