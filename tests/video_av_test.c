/* I285g-5-mac: the Mac video shim (plugins/ui/desktop/macos/video_av.m) feeds two surfaces of different sizes in the same frame
 * (the Now Playing cover square and the Video visualizer). Both must get frames from one output, and no frame call may block
 * the UI thread (an output re-attached per size held the player lock: beach ball, then only the cover).
 * argv: ffmpeg path, scratch mp4 path. Prints video_av_ok. */
#include "../plugins/ui/desktop/video_av.h"

#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static uint32_t px_a[192u * 108u], px_b[64u * 36u];

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

int main(int argc, char** argv) {
    char cmd[2048], url[1100];
    double t0, worst = 0.0;
    uint32_t got_a = 0u, got_b = 0u;
    void* v;
    sel_video_stats_t st;

    if (argc < 3) {
        return 2;
    }
    snprintf(cmd, sizeof cmd,
             "'%s' -v error -y -f lavfi -i testsrc=size=320x180:rate=30 -t 4 -c:v libx264 -pix_fmt yuv420p '%s' || "
             "'%s' -v error -y -f lavfi -i testsrc=size=320x180:rate=30 -t 4 -c:v h264_videotoolbox '%s'",
             argv[1], argv[2], argv[1], argv[2]);
    if (system(cmd) != 0) {
        fprintf(stderr, "video_av_test: ffmpeg could not make the clip\n");
        return 1;
    }
    snprintf(url, sizeof url, "file://%s", argv[2]);
    v = sel_video_new();
    sel_video_open(v, url);
    t0 = now_ms();
    while (now_ms() - t0 < 6000.0 && (got_a < 10u || got_b < 10u)) {
        uint32_t target = (uint32_t)(now_ms() - t0) % 3000u;
        double c = now_ms();
        got_a += (uint32_t)sel_video_frame(v, target, 1, 192u, 108u, px_a); /* the bigger surface */
        got_b += (uint32_t)sel_video_frame(v, target, 1, 64u, 36u, px_b);   /* the smaller one, same frame */
        c = now_ms() - c;
        worst = c > worst ? c : worst;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.016, false); /* the frame gap; AVFoundation's main-queue callbacks land here */
    }
    sel_video_stats(v, &st);
    sel_video_free(v);
    printf("video_av_test: frames a=%u b=%u seeks=%u state=%u worst_call_ms=%.1f\n", got_a, got_b, st.seeks, st.state, worst);
    if (got_a < 10u || got_b < 10u) {
        fprintf(stderr, "video_av_test: two surface sizes did not both get frames (the cover would show)\n");
        return 1;
    }
    if (worst > 100.0) {
        fprintf(stderr, "video_av_test: a frame call held the UI thread %.1f ms\n", worst);
        return 1;
    }
    puts("video_av_ok");
    return 0;
}
