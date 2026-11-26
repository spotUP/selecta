/* I285g-3 (design doc section 3): the song's video track on the Mac desktop. Plain C interface; macos/video_av.m decodes with
 * AVFoundation (hardware H.264), posix/video_none.c answers "no frame" everywhere else. The audio engine is the clock: the UI
 * passes the target media time on every drawn frame and the shim follows it (section 4). Nothing here blocks the caller. */
#ifndef SELECTA_DESKTOP_VIDEO_AV_H
#define SELECTA_DESKTOP_VIDEO_AV_H
#include <stdint.h>

typedef struct sel_video_stats_t {
    uint32_t frames;   /* frames handed to the UI */
    uint32_t seeks;    /* drift seeks (section 4) */
    int32_t drift_ms;  /* player time minus target at the last frame call */
    uint32_t state;    /* 0 closed, 1 loading, 2 ready, 3 failed */
} sel_video_stats_t;

void* sel_video_new(void);
void sel_video_free(void* v);
/* url NULL closes. Idempotent for the same url. Never blocks: AVPlayer loads on its own queue. */
void sel_video_open(void* v, const char* url);
/* Called by the UI each drawn frame: target media time (ms), playing or paused. Returns 1 and fills px (w*h BGRA) when a
 * frame for that time exists; 0 shows the cover. The player closes itself after 2 s with no call and reopens on the next. */
int sel_video_frame(void* v, uint32_t target_ms, int playing, uint32_t w, uint32_t h, uint32_t* px);
void sel_video_stats(void* v, sel_video_stats_t* out);

#endif
