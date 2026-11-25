/* dui-video-sync (I285g-4): target = position - latency (clamped), a jump over 1 s is a seek, paused time does not advance. */
#include "video_sync.h"

#include <stdio.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void) {
    sel_video_sync s = {0};
    uint32_t t = 0;
    CHECK(sel_video_sync_step(&s, 100, 250, 1, 0, &t) == 0 && t == 0);      /* clamp at 0, first step never a seek */
    CHECK(sel_video_sync_step(&s, 5250, 250, 1, 5000, &t) == 0 && t == 5000); /* real time advanced as much */
    CHECK(sel_video_sync_step(&s, 5300, 250, 1, 5050, &t) == 0 && t == 5050);
    CHECK(sel_video_sync_step(&s, 60250, 250, 1, 5100, &t) == 1 && t == 60000); /* seek bar jump */
    CHECK(sel_video_sync_step(&s, 60250, 250, 0, 9000, &t) == 0);            /* paused: wall time does not advance the target */
    CHECK(sel_video_sync_step(&s, 10250, 250, 0, 9100, &t) == 1 && t == 10000); /* seek while paused */
    printf(fails ? "dui-video-sync FAIL\n" : "dui-video-sync OK\n");
    return fails != 0;
}
