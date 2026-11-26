/* I285o4b: the cover square cut. A video thumbnail (16:9, or 4:3 hqdefault with baked bars) fills the square with its 16:9
 * picture centred, never squashed; a plain cut takes the short side. */
#include <selecta/gui/gui_image.h>

#include <stdint.h>
#include <stdio.h>

static int fails;

static void crop(int32_t w, int32_t h, int video, int32_t ex, int32_t ey, int32_t es) {
    int32_t x0, y0, s;
    sel_gui_image_square_crop(w, h, video, &x0, &y0, &s);
    if (x0 != ex || y0 != ey || s != es) {
        printf("FAIL: %dx%d video=%d -> %d,%d side %d, want %d,%d side %d\n", (int)w, (int)h, video, (int)x0, (int)y0, (int)s, (int)ex,
               (int)ey, (int)es);
        fails++;
    }
}

int main(void) {
    static uint32_t img[480 * 360], px[4 * 4];
    int32_t x, y;

    crop(1280, 720, 1, 280, 0, 720); /* maxresdefault */
    crop(480, 360, 1, 105, 45, 270); /* hqdefault: the bars are cut away */
    crop(360, 284, 0, 38, 0, 284);   /* plain cut of a wide picture */
    crop(200, 300, 0, 0, 50, 200);   /* tall */
    crop(100, 100, 1, 22, 22, 56);   /* square frame, video: the 16:9 band */
    for (y = 0; y < 360; y++) { /* hqdefault: black bars 45 px, picture inside */
        for (x = 0; x < 480; x++) {
            img[y * 480 + x] = (y < 45 || y >= 315) ? 0xFF000000u : 0xFF336699u;
        }
    }
    if (!sel_gui_image_fill_square(img, 480, 360, px, 4, 1) || px[0] != 0xFF336699u || px[15] != 0xFF336699u) {
        printf("FAIL: fill kept a bar pixel %08x %08x\n", (unsigned)px[0], (unsigned)px[15]);
        fails++;
    }
    if (fails == 0) puts("OK image_square_crop");
    return fails != 0;
}
