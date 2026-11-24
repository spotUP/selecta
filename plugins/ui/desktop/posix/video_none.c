/* I285g-3 (design doc section 3): no video decoder on this platform; every call answers "no frame" so the cover shows. */
#include "../video_av.h"

#include <string.h>

void* sel_video_new(void) { return NULL; }
void sel_video_free(void* v) { (void)v; }
void sel_video_open(void* v, const char* url) { (void)v; (void)url; }
int sel_video_frame(void* v, uint32_t t, int playing, uint32_t w, uint32_t h, uint32_t* px) {
    (void)v; (void)t; (void)playing; (void)w; (void)h; (void)px;
    return 0;
}
void sel_video_stats(void* v, sel_video_stats_t* out) {
    (void)v;
    if (out != NULL) {
        memset(out, 0, sizeof *out);
    }
}
