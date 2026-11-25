/* I285g-4 (design doc section 4): the pure part of the video follow. The engine is the clock: target = position - output
 * latency, clamped at 0. A position jump beyond the expected advance is a seek (seek bar, keyboard, subsong): the UI then
 * drops its held frame so the old picture never shows at the new time. No SDK, so a host test covers it. */
#ifndef SELECTA_DESKTOP_VIDEO_SYNC_H
#define SELECTA_DESKTOP_VIDEO_SYNC_H
#include <stdint.h>

#define SEL_VIDEO_SEEK_JUMP_MS 1000u

typedef struct sel_video_sync {
    uint32_t last_target; /* target of the previous step */
    uint32_t last_tick;   /* wall clock ms of the previous step */
    int primed;
} sel_video_sync;

/* target_out gets the media time to show. Returns 1 when the target jumped (a seek), else 0. */
static inline int sel_video_sync_step(sel_video_sync* s, uint32_t position_ms, uint32_t out_latency_ms, int playing, uint32_t tick_ms,
                                      uint32_t* target_out) {
    uint32_t target = position_ms > out_latency_ms ? position_ms - out_latency_ms : 0u;
    int jump = 0;
    if (s->primed) {
        uint32_t expect = s->last_target + (playing ? tick_ms - s->last_tick : 0u);
        uint32_t d = target > expect ? target - expect : expect - target;
        jump = d > SEL_VIDEO_SEEK_JUMP_MS;
    }
    s->last_target = target;
    s->last_tick = tick_ms;
    s->primed = 1;
    *target_out = target;
    return jump;
}

#endif
