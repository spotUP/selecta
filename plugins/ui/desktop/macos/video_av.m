/* I285g-3 (design doc sections 3-5): AVPlayer + AVPlayerItemVideoOutput (BGRA, scaled to the drawn rect by AVFoundation).
 * The engine is the clock: every sel_video_frame call carries the target time; drift above 120 ms seeks with zero tolerance,
 * a pause holds rate 0. The UI thread only reads a pixel buffer (non-blocking); loading and decoding run on AVFoundation's
 * queues. A timer closes the player after 2 s with no frame call (surface hidden) and the next call reopens it. ARC. */
#include "../video_av.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>

#define IDLE_CLOSE_S 2.0
#define DRIFT_SEEK_MS 120

@interface SelVideo : NSObject
@property(nonatomic, copy) NSString* url;        /* wanted url, kept across an idle close */
@property(nonatomic, strong) AVPlayer* player;   /* nil while closed */
@property(nonatomic, strong) AVPlayerItemVideoOutput* output;
@property(nonatomic) uint32_t out_w, out_h;
@property(nonatomic) CVPixelBufferRef last;      /* newest decoded frame, kept for a paused redraw */
@property(nonatomic) CFTimeInterval last_call;
@property(nonatomic) BOOL failed;
@property(nonatomic) BOOL was_playing;
@property(nonatomic) sel_video_stats_t stats;
@property(nonatomic, strong) dispatch_source_t timer;
@end

@implementation SelVideo
- (void)dropLocked {
    [self.player pause];
    [self.player replaceCurrentItemWithPlayerItem:nil];
    self.player = nil;
    self.output = nil;
    self.out_w = self.out_h = 0;
    if (self.last != NULL) {
        CVPixelBufferRelease(self.last);
        self.last = NULL;
    }
}
- (void)dealloc {
    if (self.last != NULL) {
        CVPixelBufferRelease(self.last);
    }
}
@end

void* sel_video_new(void) {
    SelVideo* v = [SelVideo new];
    __weak SelVideo* wv = v;
    v.timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    dispatch_source_set_timer(v.timer, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), NSEC_PER_SEC / 2, NSEC_PER_SEC / 10);
    dispatch_source_set_event_handler(v.timer, ^{
        SelVideo* s = wv;
        if (s == nil) {
            return;
        }
        @synchronized(s) {
            if (s.player != nil && CACurrentMediaTime() - s.last_call > IDLE_CLOSE_S) {
                [s dropLocked];
            }
        }
    });
    dispatch_resume(v.timer);
    return (void*)CFBridgingRetain(v);
}

void sel_video_free(void* p) {
    if (p == NULL) {
        return;
    }
    SelVideo* v = CFBridgingRelease(p);
    dispatch_source_cancel(v.timer);
    @synchronized(v) {
        [v dropLocked];
    }
}

void sel_video_open(void* p, const char* url) {
    if (p == NULL) {
        return;
    }
    SelVideo* v = (__bridge SelVideo*)p;
    @synchronized(v) {
        NSString* u = url != NULL ? [NSString stringWithUTF8String:url] : nil;
        if ((u == nil && v.url == nil) || [u isEqualToString:v.url]) {
            return;
        }
        [v dropLocked];
        v.url = u;
        v.failed = NO;
        v.was_playing = NO;
        sel_video_stats_t z = {0};
        v.stats = z;
    }
}

/* Attach (or re-attach at a new size) the BGRA output; AVFoundation scales to w x h. */
static void attach_output(SelVideo* v, uint32_t w, uint32_t h) {
    NSDictionary* attrs = @{
        (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
        (id)kCVPixelBufferWidthKey : @(w),
        (id)kCVPixelBufferHeightKey : @(h),
    };
    AVPlayerItem* item = v.player.currentItem;
    if (v.output != nil) {
        [item removeOutput:v.output];
    }
    v.output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:attrs];
    [item addOutput:v.output];
    v.out_w = w;
    v.out_h = h;
    if (v.last != NULL) {
        CVPixelBufferRelease(v.last);
        v.last = NULL;
    }
}

int sel_video_frame(void* p, uint32_t target_ms, int playing, uint32_t w, uint32_t h, uint32_t* px) {
    if (p == NULL || px == NULL || w == 0 || h == 0) {
        return 0;
    }
    SelVideo* v = (__bridge SelVideo*)p;
    @synchronized(v) {
        v.last_call = CACurrentMediaTime();
        if (v.url == nil || v.failed) {
            return 0;
        }
        if (v.player == nil) { /* first call, or reopened after the idle close: start at the target */
            AVPlayerItem* item = [AVPlayerItem playerItemWithURL:[NSURL URLWithString:v.url]];
            v.player = [AVPlayer playerWithPlayerItem:item];
            v.player.muted = YES;
            [v.player seekToTime:CMTimeMake(target_ms, 1000) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
            v.was_playing = NO;
        }
        AVPlayerItem* item = v.player.currentItem;
        sel_video_stats_t st = v.stats;
        if (item.status == AVPlayerItemStatusFailed) {
            v.failed = YES;
            st.state = 3;
            v.stats = st;
            return 0;
        }
        if (item.status != AVPlayerItemStatusReadyToPlay) {
            st.state = 1;
            v.stats = st;
            return 0;
        }
        st.state = 2;
        if (v.output == nil || v.out_w != w || v.out_h != h) {
            attach_output(v, w, h);
        }
        CMTime now = v.player.currentTime;
        int64_t cur_ms = (int64_t)(CMTimeGetSeconds(now) * 1000.0);
        int64_t drift = cur_ms - (int64_t)target_ms;
        st.drift_ms = (int32_t)drift;
        if (drift > DRIFT_SEEK_MS || drift < -DRIFT_SEEK_MS || (playing != v.was_playing && playing)) {
            [v.player seekToTime:CMTimeMake(target_ms, 1000) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
            st.seeks++;
        }
        if (playing && v.player.rate == 0.0f) {
            [v.player play];
        } else if (!playing && v.player.rate != 0.0f) {
            [v.player pause];
        }
        v.was_playing = playing != 0;
        CVPixelBufferRef nb = [v.output copyPixelBufferForItemTime:CMTimeMake(target_ms, 1000) itemTimeForDisplay:NULL];
        if (nb != NULL) {
            if (v.last != NULL) {
                CVPixelBufferRelease(v.last);
            }
            v.last = nb;
        }
        CVPixelBufferRef pb = v.last;
        if (pb == NULL || CVPixelBufferGetWidth(pb) != w || CVPixelBufferGetHeight(pb) != h) {
            v.stats = st;
            return 0;
        }
        CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        const uint8_t* src = CVPixelBufferGetBaseAddress(pb);
        size_t bpr = CVPixelBufferGetBytesPerRow(pb);
        for (uint32_t y = 0; y < h; y++) {
            memcpy(px + (size_t)y * w, src + y * bpr, (size_t)w * 4u);
        }
        CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        st.frames++;
        v.stats = st;
        return 1;
    }
}

void sel_video_stats(void* p, sel_video_stats_t* out) {
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    if (p != NULL) {
        SelVideo* v = (__bridge SelVideo*)p;
        @synchronized(v) {
            *out = v.stats;
        }
    }
}
