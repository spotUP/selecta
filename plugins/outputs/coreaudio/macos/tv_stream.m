/* I1390d: the real AirPlay video stream of the CoreAudio output (see tv_stream.h). Compiled with ARC.
 * The writer setup, the s16 sample buffers and the segment delegate are the ones the I1390d1 probe measured on Johan's
 * Apple TV (tools/airplay-video-probe on branch i1390d-delay, try B: 1 s segments, window 3, start 1.5 s back, about
 * 4.7 s glass-to-glass). OS headers are allowed here by RULES.md rule 3 (plugins, os subdirectory). */
#include "tv_stream.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cast/cast_http.h"
#include "hls/hls_live.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#define TV_W 1920u
#define TV_H 1080u
#define TV_FPS 30u

/* The HLS ring and its HTTP server; the server thread reads the ring while the writer's delegate fills it. */
typedef struct tv_net {
    pthread_mutex_t lock;
    sel_hls_live hls;
    sel_cast_http http;
    pthread_t thread;
    int thread_on;
    volatile int quit;
} tv_net;

/* One live stream at a time feeds the hooks; g_lock guards g_live, g_frame and g_url. */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static void* g_live;              /* the SelTvStream the hooks feed, unretained */
static CVPixelBufferRef g_frame;  /* the newest TV screen frame at TV_W x TV_H, kept across streams */
static char g_url[256];

static uint64_t tv_now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* The Mac's IPv4 address on Wi-Fi or Ethernet (en*), the address the Apple TV reaches it on. */
static int tv_lan_ipv4(char* out, size_t cap) {
    struct ifaddrs* ifs = NULL;
    struct ifaddrs* i;
    int found = 0;
    if (getifaddrs(&ifs) != 0) {
        return 0;
    }
    for (i = ifs; i != NULL && !found; i = i->ifa_next) {
        if (i->ifa_addr == NULL || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) ||
            !(i->ifa_flags & IFF_UP) || strncmp(i->ifa_name, "en", 2) != 0) {
            continue;
        }
        found = inet_ntop(AF_INET, &((struct sockaddr_in*)i->ifa_addr)->sin_addr, out, (socklen_t)cap) != NULL;
    }
    freeifaddrs(ifs);
    return found;
}

static int tv_net_get(void* ctx, const char* name, unsigned char** data, size_t* len, const char** mime) {
    tv_net* n = (tv_net*)ctx;
    int r;
    pthread_mutex_lock(&n->lock);
    r = sel_hls_live_get(&n->hls, name, data, len, mime);
    pthread_mutex_unlock(&n->lock);
    return r;
}

static void* tv_net_thread(void* arg) {
    tv_net* n = (tv_net*)arg;
    while (!n->quit) {
        (void)sel_cast_http_poll(&n->http, 200u);
    }
    return NULL;
}

@interface SelTvStream : NSObject <AVAssetWriterDelegate>
@end

@implementation SelTvStream {
  @public
    AVAssetWriter* _writer;
    AVAssetWriterInput* _vin;
    AVAssetWriterInput* _ain;
    AVAssetWriterInputPixelBufferAdaptor* _adaptor;
    CMAudioFormatDescriptionRef _afmt;
    BOOL _alac;
    BOOL _segments; /* the writer emitted a media segment: the codec works */
    uint32_t _rate;
    int64_t _base;  /* engine pts (frames) of writer time 0 */
    int64_t _vnext; /* engine pts of the next video frame */
    int _clock_on;
    int64_t _anchor_pts;
    uint64_t _anchor_ns;
    tv_net* _net;
}

- (void)dealloc {
    if (_afmt != NULL) {
        CFRelease(_afmt);
    }
}

- (BOOL)makeWriter {
    NSDictionary* aset = _alac ? @{AVFormatIDKey : @(kAudioFormatAppleLossless), AVSampleRateKey : @(_rate),
                                   AVNumberOfChannelsKey : @2, AVEncoderBitDepthHintKey : @16}
                               : @{AVFormatIDKey : @(kAudioFormatMPEG4AAC), AVSampleRateKey : @(_rate),
                                   AVNumberOfChannelsKey : @2, AVEncoderBitRateKey : @256000};
    NSDictionary* vset = @{
        AVVideoCodecKey : AVVideoCodecTypeH264,
        AVVideoWidthKey : @(TV_W),
        AVVideoHeightKey : @(TV_H),
        AVVideoCompressionPropertiesKey : @{
            AVVideoAverageBitRateKey : @4000000,
            AVVideoMaxKeyFrameIntervalKey : @(TV_FPS), /* one keyframe per 1 s segment */
            AVVideoExpectedSourceFrameRateKey : @(TV_FPS)
        }
    };
    _writer = [[AVAssetWriter alloc] initWithContentType:UTTypeMPEG4Movie];
    _writer.outputFileTypeProfile = AVFileTypeProfileMPEG4AppleHLS;
    _writer.preferredOutputSegmentInterval = CMTimeMake(1, 1);
    _writer.initialSegmentStartTime = kCMTimeZero;
    _writer.delegate = self;
    _vin = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:vset];
    _vin.expectsMediaDataInRealTime = YES;
    _adaptor = [AVAssetWriterInputPixelBufferAdaptor
        assetWriterInputPixelBufferAdaptorWithAssetWriterInput:_vin
                                   sourcePixelBufferAttributes:@{
                                       (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
                                       (id)kCVPixelBufferWidthKey : @(TV_W),
                                       (id)kCVPixelBufferHeightKey : @(TV_H)
                                   }];
    if (![_writer canApplyOutputSettings:aset forMediaType:AVMediaTypeAudio]) {
        return NO;
    }
    _ain = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:aset];
    _ain.expectsMediaDataInRealTime = YES;
    if (![_writer canAddInput:_vin] || ![_writer canAddInput:_ain]) {
        return NO;
    }
    [_writer addInput:_vin];
    [_writer addInput:_ain];
    if (![_writer startWriting]) {
        return NO;
    }
    [_writer startSessionAtSourceTime:kCMTimeZero];
    return YES;
}

/* ALAC first (lossless on the TV); AAC 256 kbit/s when the writer refuses ALAC. */
- (BOOL)startWriter {
    _alac = YES;
    if ([self makeWriter]) {
        return YES;
    }
    _alac = NO;
    return [self makeWriter];
}

/* The writer failed before any segment (ALAC accepted at setup but not in HLS): restart it on AAC from `pts`. */
- (void)recoverAt:(int64_t)pts {
    if (_writer.status != AVAssetWriterStatusFailed || _segments || !_alac) {
        return;
    }
    _alac = NO;
    [_writer cancelWriting];
    if ([self makeWriter]) {
        _base = pts;
        _vnext = pts;
    }
}

- (void)assetWriter:(AVAssetWriter*)writer
    didOutputSegmentData:(NSData*)data
             segmentType:(AVAssetSegmentType)type
           segmentReport:(AVAssetSegmentReport*)report {
    double dur = 1.0;
    (void)writer;
    if (type == AVAssetSegmentTypeInitialization) {
        pthread_mutex_lock(&_net->lock);
        (void)sel_hls_live_set_init(&_net->hls, data.bytes, data.length);
        pthread_mutex_unlock(&_net->lock);
        return;
    }
    for (AVAssetSegmentTrackReport* tr in report.trackReports) {
        if ([tr.mediaType isEqualToString:AVMediaTypeVideo]) {
            dur = CMTimeGetSeconds(tr.duration);
        }
    }
    _segments = YES;
    pthread_mutex_lock(&_net->lock);
    (void)sel_hls_live_add(&_net->hls, data.bytes, data.length, dur);
    pthread_mutex_unlock(&_net->lock);
}

/* One video frame at engine pts `pts`: the newest TV screen frame, or black before the first. */
- (void)appendVideoAt:(int64_t)pts {
    CVPixelBufferRef pb = NULL;
    if (!_vin.readyForMoreMediaData || _adaptor.pixelBufferPool == NULL ||
        CVPixelBufferPoolCreatePixelBuffer(NULL, _adaptor.pixelBufferPool, &pb) != kCVReturnSuccess) {
        return; /* the encoder is behind: drop this frame, the next one carries the picture */
    }
    CVPixelBufferLockBaseAddress(pb, 0);
    {
        unsigned char* dst = (unsigned char*)CVPixelBufferGetBaseAddress(pb);
        size_t dstride = CVPixelBufferGetBytesPerRow(pb);
        uint32_t y;
        pthread_mutex_lock(&g_lock);
        if (g_frame != NULL) {
            const unsigned char* src;
            size_t sstride;
            CVPixelBufferLockBaseAddress(g_frame, kCVPixelBufferLock_ReadOnly);
            src = (const unsigned char*)CVPixelBufferGetBaseAddress(g_frame);
            sstride = CVPixelBufferGetBytesPerRow(g_frame);
            for (y = 0; y < TV_H; y++) {
                memcpy(dst + y * dstride, src + y * sstride, (size_t)TV_W * 4u);
            }
            CVPixelBufferUnlockBaseAddress(g_frame, kCVPixelBufferLock_ReadOnly);
        } else {
            memset(dst, 0, dstride * TV_H);
        }
        pthread_mutex_unlock(&g_lock);
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    [_adaptor appendPixelBuffer:pb withPresentationTime:CMTimeMake(pts - _base, (int32_t)_rate)];
    CVPixelBufferRelease(pb);
}
@end

static void tv_destroy(void* av);

static void* tv_create(uint32_t rate) {
    @autoreleasepool {
        SelTvStream* s = [[SelTvStream alloc] init];
        AudioStreamBasicDescription asbd;
        char ip[INET_ADDRSTRLEN];
        char url[sizeof g_url];
        tv_net* n;
        void* ref;
        size_t ul;
        memset(&asbd, 0, sizeof asbd);
        asbd.mSampleRate = (Float64)rate;
        asbd.mFormatID = kAudioFormatLinearPCM;
        asbd.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
        asbd.mBytesPerPacket = 4;
        asbd.mFramesPerPacket = 1;
        asbd.mBytesPerFrame = 4;
        asbd.mChannelsPerFrame = 2;
        asbd.mBitsPerChannel = 16;
        if (!tv_lan_ipv4(ip, sizeof ip) ||
            CMAudioFormatDescriptionCreate(kCFAllocatorDefault, &asbd, 0, NULL, 0, NULL, NULL, &s->_afmt) != noErr) {
            return NULL;
        }
        n = (tv_net*)calloc(1, sizeof *n);
        if (n == NULL) {
            return NULL;
        }
        pthread_mutex_init(&n->lock, NULL);
        sel_hls_live_init(&n->hls, 0u, -1.0);
        n->http.lh = -1;
        s->_net = n;
        s->_rate = rate;
        ref = (__bridge_retained void*)s;
        if (sel_cast_http_open_entries(&n->http, tv_net_get, n) != 0 ||
            sel_cast_http_url(&n->http, ip, url, sizeof url) != 0 || (ul = strlen(url)) + 11u > sizeof url ||
            ![s startWriter]) {
            tv_destroy(ref);
            return NULL;
        }
        memcpy(url + ul, "/live.m3u8", 11u);
        if (pthread_create(&n->thread, NULL, tv_net_thread, n) != 0) {
            tv_destroy(ref);
            return NULL;
        }
        n->thread_on = 1;
        pthread_mutex_lock(&g_lock);
        g_live = ref;
        memcpy(g_url, url, sizeof g_url);
        pthread_mutex_unlock(&g_lock);
        return ref;
    }
}

static void tv_destroy(void* av) {
    @autoreleasepool {
        SelTvStream* s = (__bridge_transfer SelTvStream*)av;
        tv_net* n = s->_net;
        pthread_mutex_lock(&g_lock);
        if (g_live == av) {
            g_live = NULL;
            g_url[0] = '\0';
        }
        pthread_mutex_unlock(&g_lock);
        if (s->_writer != nil && s->_writer.status == AVAssetWriterStatusWriting) {
            [s->_writer cancelWriting]; /* a live stream has no end to finish */
        }
        /* No delegate = nil here: AVAssetWriter throws when the delegate is set past status Unknown, and the
           property is weak, so the writer never calls a freed stream. */
        if (n != NULL) {
            if (n->thread_on) {
                n->quit = 1;
                pthread_join(n->thread, NULL);
            }
            if (n->http.lh >= 0) {
                sel_cast_http_close(&n->http);
            }
            sel_hls_live_free(&n->hls);
            pthread_mutex_destroy(&n->lock);
            free(n);
            s->_net = NULL;
        }
        s = nil;
    }
}

static int tv_ready(void* av) {
    SelTvStream* s = (__bridge SelTvStream*)av;
    if (s->_writer.status == AVAssetWriterStatusFailed) {
        [s recoverAt:s->_vnext];
    }
    return s->_writer.status == AVAssetWriterStatusWriting && s->_ain.readyForMoreMediaData;
}

static int tv_enqueue(void* av, const int16_t* pcm, uint32_t frames, int64_t pts) {
    @autoreleasepool {
        SelTvStream* s = (__bridge SelTvStream*)av;
        size_t bytes = (size_t)frames * 4u;
        CMBlockBufferRef bb = NULL;
        CMSampleBufferRef sb = NULL;
        CMSampleTimingInfo t;
        size_t sz = 4;
        int64_t step = (int64_t)(s->_rate / TV_FPS);
        BOOL ok;
        if (s->_vnext < s->_base) {
            s->_vnext = pts;
        }
        if (CMBlockBufferCreateWithMemoryBlock(NULL, NULL, bytes, NULL, NULL, 0, bytes, 0, &bb) != noErr) {
            return 0;
        }
        if (CMBlockBufferReplaceDataBytes(pcm, bb, 0, bytes) != noErr) {
            CFRelease(bb);
            return 0;
        }
        t.duration = CMTimeMake(1, (int32_t)s->_rate);
        t.presentationTimeStamp = CMTimeMake(pts - s->_base, (int32_t)s->_rate);
        t.decodeTimeStamp = kCMTimeInvalid;
        if (CMSampleBufferCreate(NULL, bb, true, NULL, NULL, s->_afmt, (CMItemCount)frames, 1, &t, 1, &sz, &sb) !=
            noErr) {
            CFRelease(bb);
            return 0;
        }
        CFRelease(bb);
        ok = [s->_ain appendSampleBuffer:sb];
        CFRelease(sb);
        if (!ok) {
            return 0;
        }
        /* The picture rides the audio frontier: each frame due inside this chunk gets the newest TV screen frame,
         * which the engine drew from this same PCM (no TV delay while streaming), so the TV shows them together. */
        while (s->_vnext < pts + (int64_t)frames) {
            [s appendVideoAt:s->_vnext];
            s->_vnext += step;
        }
        return 1;
    }
}

/* A wall clock in frames, anchored at each start. The writer encodes in real time, so this paces the pull. coreaudio
 * starts it at the first buffer and again after a flush or an underrun (a pause stops the pump); the pts it passes
 * keep counting up, so the stream stays one timeline and only the wall-clock anchor moves. */
static int64_t tv_played(void* av) {
    SelTvStream* s = (__bridge SelTvStream*)av;
    if (!s->_clock_on) {
        return 0;
    }
    return s->_anchor_pts + (int64_t)((tv_now_ns() - s->_anchor_ns) * s->_rate / 1000000000ull);
}

static void tv_start(void* av, int64_t pts) {
    SelTvStream* s = (__bridge SelTvStream*)av;
    s->_anchor_pts = pts;
    s->_anchor_ns = tv_now_ns();
    s->_clock_on = 1;
}

/* A seek or a song change: the stream keeps running (the TV would rebuffer on a gap); the new position follows within
 * the 250 ms lead plus the stream delay. */
static void tv_flush(void* av) {
    (void)av;
}

const ca_av_backend ca_tv_stream = {tv_create, tv_destroy, tv_ready, tv_enqueue, tv_played, tv_start, tv_flush};

/* Nearest-neighbour scale into the kept TV_W x TV_H frame (letterboxed edges stay black). */
int ca_tv_video_frame(const void* bgra, uint32_t w, uint32_t h, uint32_t stride) {
    int took = 0;
    if (bgra == NULL || w == 0u || h == 0u || stride < w * 4u) {
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    if (g_live != NULL && g_frame == NULL) {
        NSDictionary* attrs = @{(id)kCVPixelBufferIOSurfacePropertiesKey : @{}};
        if (CVPixelBufferCreate(NULL, TV_W, TV_H, kCVPixelFormatType_32BGRA, (__bridge CFDictionaryRef)attrs,
                                &g_frame) != kCVReturnSuccess) {
            g_frame = NULL;
        }
    }
    if (g_live != NULL && g_frame != NULL) {
        unsigned char* dst;
        size_t dstride;
        uint32_t y;
        CVPixelBufferLockBaseAddress(g_frame, 0);
        dst = (unsigned char*)CVPixelBufferGetBaseAddress(g_frame);
        dstride = CVPixelBufferGetBytesPerRow(g_frame);
        if (w == TV_W && h == TV_H) {
            for (y = 0; y < TV_H; y++) {
                memcpy(dst + y * dstride, (const unsigned char*)bgra + (size_t)y * stride, (size_t)TV_W * 4u);
            }
        } else {
            for (y = 0; y < TV_H; y++) {
                const uint32_t* srow = (const uint32_t*)((const unsigned char*)bgra + (size_t)(y * h / TV_H) * stride);
                uint32_t* drow = (uint32_t*)(dst + y * dstride);
                uint32_t x;
                for (x = 0; x < TV_W; x++) {
                    drow[x] = srow[x * w / TV_W];
                }
            }
        }
        CVPixelBufferUnlockBaseAddress(g_frame, 0);
        took = 1;
    }
    pthread_mutex_unlock(&g_lock);
    return took;
}

int ca_tv_stream_url(char* out, size_t cap) {
    int live;
    if (out == NULL || cap == 0u) {
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    live = g_live != NULL && g_url[0] != '\0' && strlen(g_url) < cap;
    snprintf(out, cap, "%s", live ? g_url : "");
    pthread_mutex_unlock(&g_lock);
    return live;
}
