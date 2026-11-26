/* I1390d2: live HLS playlist golden text, window roll at segment 4 (window 3), MEDIA-SEQUENCE, entry lookup. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hls/hls_live.h"

static int fails;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            fails++;                                    \
        }                                               \
    } while (0)

int main(void) {
    sel_hls_live h;
    char pl[1024];
    unsigned char* d = NULL;
    size_t len = 0;
    const char* mime = NULL;
    int n;

    sel_hls_live_init(&h, 0, -1);
    CHECK(h.window == 3);
    CHECK(sel_hls_live_playlist(&h, pl, sizeof pl) < 0); /* nothing yet */
    CHECK(sel_hls_live_set_init(&h, "INIT", 4) == 0);
    CHECK(sel_hls_live_add(&h, "A", 1, 1.0) == 0);
    CHECK(sel_hls_live_add(&h, "BB", 2, 1.3) == 0);
    n = sel_hls_live_playlist(&h, pl, sizeof pl);
    CHECK(n > 0 && strcmp(pl, "#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:2\n#EXT-X-MEDIA-SEQUENCE:0\n"
                              "#EXT-X-INDEPENDENT-SEGMENTS\n#EXT-X-MAP:URI=\"init.mp4\"\n"
                              "#EXT-X-START:TIME-OFFSET=-1.500\n#EXTINF:1.000,\ns0.m4s\n#EXTINF:1.300,\ns1.m4s\n") == 0);
    CHECK(sel_hls_live_add(&h, "C", 1, 1.0) == 0);
    CHECK(sel_hls_live_add(&h, "D", 1, 1.0) == 0); /* 4th: s0 rolls out */
    n = sel_hls_live_playlist(&h, pl, sizeof pl);
    CHECK(n > 0 && strstr(pl, "#EXT-X-MEDIA-SEQUENCE:1\n") != NULL && strstr(pl, "s0.m4s") == NULL &&
          strstr(pl, "s3.m4s") != NULL && strstr(pl, "#EXT-X-ENDLIST") == NULL);
    CHECK(sel_hls_live_get(&h, "s0.m4s", &d, &len, &mime) == -1);
    CHECK(sel_hls_live_get(&h, "s1.m4s", &d, &len, &mime) == 0 && len == 2 && memcmp(d, "BB", 2) == 0 &&
          strcmp(mime, "video/iso.segment") == 0);
    free(d);
    CHECK(sel_hls_live_get(&h, "init.mp4", &d, &len, &mime) == 0 && len == 4 && strcmp(mime, "video/mp4") == 0);
    free(d);
    CHECK(sel_hls_live_get(&h, "live.m3u8", &d, &len, &mime) == 0 && len == (size_t)n &&
          strcmp(mime, "application/vnd.apple.mpegurl") == 0);
    free(d);
    CHECK(sel_hls_live_get(&h, "s1.m4sx", &d, &len, &mime) == -1);
    CHECK(sel_hls_live_get(&h, "other", &d, &len, &mime) == -1);
    CHECK(sel_hls_live_playlist(&h, pl, 40) == -1); /* too small */
    sel_hls_live_free(&h);
    sel_hls_live_init(&h, 99, 0);
    CHECK(h.window == SEL_HLS_WINDOW_MAX && h.start == 0);
    sel_hls_live_free(&h);
    if (fails == 0) {
        printf("hls_live_ok\n");
    }
    return fails != 0;
}
