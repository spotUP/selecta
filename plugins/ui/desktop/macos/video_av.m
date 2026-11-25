/* I285g-3 (design doc sections 3-5): AVPlayer + AVPlayerItemVideoOutput (BGRA at the video's own size; vImage scales it to each
 * drawn rect, so the Now Playing cover square and the Video visualizer share one output). The engine is the clock: every
 * sel_video_frame call carries the target time; drift above 120 ms seeks with zero tolerance (one seek in flight at a time), a
 * pause holds rate 0. The UI thread only reads a pixel buffer; loading, decoding and teardown run on other queues. A timer closes
 * the player after 2 s with no frame call (surface hidden) and the next call reopens it. ARC.
 * I285g-5-mac: an output sized to the drawn rect was re-attached on every call when two surfaces drew different sizes; each
 * re-attach invalidated the video chain on the player queue while the UI thread's currentTime waited on its lock (sampled:
 * ~43% of the main thread in -[AVPlayerItem currentTime] mutex waits), and the size check then showed the cover. */
#include "../video_av.h"

#import <AVFoundation/AVFoundation.h>
#import <Accelerate/Accelerate.h>
#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>

#define IDLE_CLOSE_S 2.0
#define DRIFT_SEEK_MS 120

@interface SelVideo : NSObject
@property(nonatomic, copy) NSString* url;        /* wanted url, kept across an idle close */
@property(nonatomic, strong) AVPlayer* player;   /* nil while closed */
@property(nonatomic, strong) AVPlayerItemVideoOutput* output;
@property(nonatomic) CVPixelBufferRef last;      /* newest decoded frame, kept for a paused redraw */
@property(nonatomic) CFTimeInterval last_call;
@property(nonatomic) BOOL failed;
@property(nonatomic) BOOL was_playing;
@property(nonatomic) BOOL opening;      /* a player is being built off the UI thread */
@property(nonatomic) BOOL seeking;      /* a drift seek is in flight: no new one until it completes */
@property(nonatomic) uint32_t seek_lead_ms; /* how long the last seek took: a drift seek while playing lands that far ahead */
@property(nonatomic) sel_video_stats_t stats;
@property(nonatomic, strong) dispatch_source_t timer;
@end

@implementation SelVideo
- (void)dropLocked {
    AVPlayer* p = self.player;
    if (p != nil) { /* teardown of a streaming item can wait on its loader: never on the UI thread, never under this lock */
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            [p pause];
            [p replaceCurrentItemWithPlayerItem:nil];
        });
    }
    self.player = nil;
    self.output = nil;
    self.seeking = NO;
    self.seek_lead_ms = 0;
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

/* A zero-tolerance seek to target; the next one waits for its completion (a seek per frame restarted the fetch forever). */
static void seek_to(SelVideo* v, uint32_t target_ms) {
    __weak SelVideo* wv = v;
    AVPlayer* p = v.player;
    CFTimeInterval t0 = CACurrentMediaTime();
    v.seeking = YES;
    [v.player seekToTime:CMTimeMake(target_ms, 1000)
         toleranceBefore:kCMTimeZero
          toleranceAfter:kCMTimeZero
       completionHandler:^(BOOL finished) {
           SelVideo* s = wv;
           (void)finished;
           if (s != nil) {
               @synchronized(s) {
                   if (s.player == p) { /* a dropped player's cancelled seek leaves the new player's flag alone */
                       CFTimeInterval took = CACurrentMediaTime() - t0;
                       s.seeking = NO;
                       s.seek_lead_ms = took < 5.0 ? (uint32_t)(took * 1000.0) : 5000u; /* a remote seek refetches: chase less */
                   }
               }
           }
       }];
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
        if (v.player == nil) { /* first call, or reopened after the idle close */
            /* Building the first AVPlayer loads the media stack (sampled 60-945 ms in video_av_test): never on the UI
             * thread. It starts at the target of the call that asked; the drift check catches up from there. */
            if (!v.opening) {
                __weak SelVideo* wv = v;
                NSString* u = v.url;
                v.opening = YES;
                dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                    AVPlayerItem* it = [AVPlayerItem playerItemWithURL:[NSURL URLWithString:u]];
                    AVPlayerItemVideoOutput* o = [[AVPlayerItemVideoOutput alloc]
                        initWithPixelBufferAttributes:@{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)}];
                    [it addOutput:o];
                    AVPlayer* pl = [AVPlayer playerWithPlayerItem:it];
                    pl.muted = YES;
                    SelVideo* s = wv;
                    if (s == nil) {
                        return;
                    }
                    @synchronized(s) {
                        s.opening = NO;
                        if (s.player == nil && [u isEqualToString:s.url]) { /* a url change while building drops it */
                            s.player = pl;
                            s.output = o;
                            s.was_playing = NO;
                            seek_to(s, target_ms);
                        }
                    }
                });
            }
            sel_video_stats_t st = v.stats;
            st.state = 1;
            v.stats = st;
            return 0;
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
        CMTime now = [v.output itemTimeForHostTime:CACurrentMediaTime()]; /* the output's timebase: no player-queue lock */
        int64_t cur_ms = CMTIME_IS_NUMERIC(now) ? (int64_t)(CMTimeGetSeconds(now) * 1000.0) : (int64_t)target_ms;
        int64_t drift = cur_ms - (int64_t)target_ms;
        st.drift_ms = (int32_t)drift;
        if (!v.seeking && (drift > DRIFT_SEEK_MS || drift < -DRIFT_SEEK_MS || (playing != v.was_playing && playing))) {
            seek_to(v, playing ? target_ms + v.seek_lead_ms : target_ms);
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
        if (pb == NULL) {
            v.stats = st;
            return 0;
        }
        CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        vImage_Buffer src = {CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetHeight(pb), CVPixelBufferGetWidth(pb),
                             CVPixelBufferGetBytesPerRow(pb)};
        vImage_Buffer dst = {px, h, w, (size_t)w * 4u};
        vImage_Error ve = vImageScale_ARGB8888(&src, &dst, NULL, kvImageNoFlags); /* 4 channels, order kept: BGRA in, BGRA out */
        CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        if (ve != kvImageNoError) {
            v.stats = st;
            return 0;
        }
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
