// I1390d1 probe: does tvOS play a live fMP4 HLS stream that the Mac writes with AVAssetWriter (segment mode),
// serves on the LAN, and hands to an AVPlayer with external playback (AirPlay video)? Standalone, not linked into
// Selecta. Design: thoughts/shared/designs/2026-11-25-i1390d-airplay-video.md, section 4 row d1.
//
// Flags: --codec alac|aac (default alac, falls back to aac if the writer rejects ALAC), --port N (8099),
//        --ip A.B.C.D (default: first IPv4 on en*), --log PATH, --sound (unmute locally), --quit-after SECONDS.
// Local playback is muted unless --sound; it unmutes while externalPlaybackActive is YES (playing on the TV).
#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <AVKit/AVKit.h>
#import <CoreText/CoreText.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>

enum { W = 1280, H = 720, FPS = 30, RATE = 48000, SPF = RATE / FPS, KEEP = 6 };

static NSFileHandle *g_log;
static void plog(NSString *fmt, ...) NS_FORMAT_FUNCTION(1, 2);
static void plog(NSString *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    NSString *msg = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    static NSDateFormatter *df;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ df = [NSDateFormatter new]; df.dateFormat = @"HH:mm:ss.SSS"; });
    NSString *line = [NSString stringWithFormat:@"%@ %@\n", [df stringFromDate:[NSDate date]], msg];
    @synchronized([NSFileHandle class]) {
        [g_log writeData:[line dataUsingEncoding:NSUTF8StringEncoding]];
        fputs(line.UTF8String, stderr);
    }
}

static NSString *lan_ipv4(void) {
    struct ifaddrs *ifs = NULL, *i;
    NSString *ip = nil;
    if (getifaddrs(&ifs) != 0) return nil;
    for (i = ifs; i && !ip; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) ||
            !(i->ifa_flags & IFF_UP) || strncmp(i->ifa_name, "en", 2) != 0)
            continue;
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, buf, sizeof buf);
        ip = @(buf);
    }
    freeifaddrs(ifs);
    return ip;
}

// ---- segment store + playlist (in memory; names are dictionary keys, so no filesystem path can be reached)
static NSMutableDictionary<NSString *, NSData *> *g_files;
static NSMutableArray<NSString *> *g_segNames;
static NSMutableArray<NSNumber *> *g_segDurs;
static NSMutableArray<NSDate *> *g_segDates;  // wall clock of each segment's first frame (PROGRAM-DATE-TIME)
static NSDate *g_t0;                         // wall clock of writer frame 0
static long g_firstSeq, g_segCount;

static void store_playlist(void) {
    // caller holds @synchronized(g_files)
    double maxd = 1;
    for (NSNumber *d in g_segDurs) maxd = MAX(maxd, d.doubleValue);
    NSMutableString *m = [NSMutableString stringWithFormat:
        @"#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:%d\n#EXT-X-MEDIA-SEQUENCE:%ld\n"
        @"#EXT-X-INDEPENDENT-SEGMENTS\n#EXT-X-MAP:URI=\"init.mp4\"\n", (int)ceil(maxd), g_firstSeq];
    static NSISO8601DateFormatter *iso;
    if (!iso) {
        iso = [NSISO8601DateFormatter new];
        iso.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
    }
    for (NSUInteger k = 0; k < g_segNames.count; k++)
        [m appendFormat:@"#EXT-X-PROGRAM-DATE-TIME:%@\n#EXTINF:%.3f,\n%@\n", [iso stringFromDate:g_segDates[k]],
                        g_segDurs[k].doubleValue, g_segNames[k]];
    g_files[@"live.m3u8"] = [m dataUsingEncoding:NSUTF8StringEncoding];
}

// ---- HTTP: GET/HEAD of the in-memory files, Connection: close.
// shortcut: no Range support; HLS without EXT-X-BYTERANGE fetches whole segments. Add ranges if tvOS asks for them.
static void http_serve(int fd, NSString *peer) {
    char buf[4096];
    ssize_t n = recv(fd, buf, sizeof buf - 1, 0);
    if (n <= 0) { close(fd); return; }
    buf[n] = 0;
    char method[8] = {0}, path[256] = {0};
    sscanf(buf, "%7s %255s", method, path);
    NSString *name = [@(path) lastPathComponent];
    NSData *body = nil;
    @synchronized(g_files) { body = (path[0] == '/' && strchr(path + 1, '/') == NULL) ? g_files[name] : nil; }
    BOOL head = strcmp(method, "HEAD") == 0;
    NSString *hdr;
    if (!body || (!head && strcmp(method, "GET") != 0)) {
        hdr = @"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        body = nil;
    } else {
        NSString *type = [name hasSuffix:@".m3u8"] ? @"application/vnd.apple.mpegurl" : @"video/mp4";
        hdr = [NSString stringWithFormat:@"HTTP/1.1 200 OK\r\nContent-Type: %@\r\nContent-Length: %lu\r\n"
                                         @"Cache-Control: no-cache\r\nConnection: close\r\n\r\n",
                                         type, (unsigned long)body.length];
    }
    plog(@"http %@ %s %s -> %@ %lu bytes", peer, method, path, body ? @"200" : @"404", (unsigned long)body.length);
    NSMutableData *out = [[hdr dataUsingEncoding:NSUTF8StringEncoding] mutableCopy];
    if (body && !head) [out appendData:body];
    const char *p = out.bytes;
    size_t left = out.length;
    while (left > 0) {
        ssize_t w = send(fd, p, left, 0);
        if (w <= 0) break;
        p += w; left -= (size_t)w;
    }
    close(fd);
}

static BOOL http_start(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {.sin_len = sizeof a, .sin_family = AF_INET, .sin_port = htons(port),
                            .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 16) != 0) {
        plog(@"ERROR http bind/listen port %d: %s", port, strerror(errno));
        return NO;
    }
    [NSThread detachNewThreadWithBlock:^{
        for (;;) {
            struct sockaddr_in pa;
            socklen_t pl = sizeof pa;
            int c = accept(s, (struct sockaddr *)&pa, &pl);
            if (c < 0) continue;
            setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &pa.sin_addr, ip, sizeof ip);
            NSString *peer = @(ip);
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ http_serve(c, peer); });
        }
    }];
    return YES;
}

// ---- writer + player
@interface Probe : NSObject <NSApplicationDelegate, AVAssetWriterDelegate>
@end

@implementation Probe {
    NSString *_codec, *_url;
    BOOL _sound;
    double _quitAfter;
    dispatch_queue_t _q;
    dispatch_source_t _timer;
    AVAssetWriter *_writer;
    AVAssetWriterInput *_vin, *_ain;
    AVAssetWriterInputPixelBufferAdaptor *_adaptor;
    CMAudioFormatDescriptionRef _afmt;
    long _frame, _drops;
    BOOL _failedLogged;
    AVPlayer *_player;
    NSTextField *_status;
    NSWindow *_win;
    id _timeObs;
}

- (instancetype)initWithCodec:(NSString *)codec sound:(BOOL)sound quitAfter:(double)q url:(NSString *)url {
    if ((self = [super init])) {
        _codec = codec; _sound = sound; _quitAfter = q; _url = url;
        _q = dispatch_queue_create("probe.writer", DISPATCH_QUEUE_SERIAL);
        AudioStreamBasicDescription asbd = {.mSampleRate = RATE, .mFormatID = kAudioFormatLinearPCM,
            .mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, .mBytesPerPacket = 4,
            .mFramesPerPacket = 1, .mBytesPerFrame = 4, .mChannelsPerFrame = 2, .mBitsPerChannel = 16};
        CMAudioFormatDescriptionCreate(NULL, &asbd, 0, NULL, 0, NULL, NULL, &_afmt);
    }
    return self;
}

- (BOOL)makeWriter {
    NSDictionary *aset = [_codec isEqualToString:@"alac"]
        ? @{AVFormatIDKey: @(kAudioFormatAppleLossless), AVSampleRateKey: @(RATE), AVNumberOfChannelsKey: @2,
            AVEncoderBitDepthHintKey: @16}
        : @{AVFormatIDKey: @(kAudioFormatMPEG4AAC), AVSampleRateKey: @(RATE), AVNumberOfChannelsKey: @2,
            AVEncoderBitRateKey: @256000};
    NSDictionary *vset = @{AVVideoCodecKey: AVVideoCodecTypeH264, AVVideoWidthKey: @(W), AVVideoHeightKey: @(H),
        AVVideoCompressionPropertiesKey: @{AVVideoAverageBitRateKey: @4000000, AVVideoMaxKeyFrameIntervalKey: @(FPS),
                                           AVVideoExpectedSourceFrameRateKey: @(FPS)}};
    _writer = [[AVAssetWriter alloc] initWithContentType:UTTypeMPEG4Movie];
    _writer.outputFileTypeProfile = AVFileTypeProfileMPEG4AppleHLS;
    _writer.preferredOutputSegmentInterval = CMTimeMake(1, 1);
    _writer.initialSegmentStartTime = kCMTimeZero;
    _writer.delegate = self;
    _vin = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:vset];
    _vin.expectsMediaDataInRealTime = YES;
    _adaptor = [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:_vin
        sourcePixelBufferAttributes:@{(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                      (id)kCVPixelBufferWidthKey: @(W), (id)kCVPixelBufferHeightKey: @(H)}];
    if (![_writer canApplyOutputSettings:aset forMediaType:AVMediaTypeAudio]) {
        plog(@"codec %@: writer cannot apply audio settings %@", _codec, aset);
        return NO;
    }
    _ain = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:aset];
    _ain.expectsMediaDataInRealTime = YES;
    if (![_writer canAddInput:_vin] || ![_writer canAddInput:_ain]) {
        plog(@"codec %@: writer refuses inputs", _codec);
        return NO;
    }
    [_writer addInput:_vin];
    [_writer addInput:_ain];
    if (![_writer startWriting]) {
        plog(@"codec %@: startWriting failed: %@", _codec, _writer.error);
        return NO;
    }
    [_writer startSessionAtSourceTime:kCMTimeZero];
    plog(@"codec chosen: %@ audio settings %@", _codec, aset);
    return YES;
}

- (void)startWriter {
    _frame = 0;
    _failedLogged = NO;
    if (![self makeWriter]) {
        if (![_codec isEqualToString:@"alac"]) { plog(@"ERROR no usable codec, giving up"); return; }
        plog(@"ALAC rejected, falling back to AAC 256 kbit/s");
        _codec = @"aac";
        if (![self makeWriter]) { plog(@"ERROR AAC also rejected, giving up"); return; }
    }
}

- (void)drawFrame:(CVPixelBufferRef)pb {
    CVPixelBufferLockBaseAddress(pb, 0);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef cg = CGBitmapContextCreate(CVPixelBufferGetBaseAddress(pb), W, H, 8, CVPixelBufferGetBytesPerRow(pb),
                                            cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    BOOL flash = (_frame % FPS) < 3;
    CGContextSetRGBFillColor(cg, flash ? 1 : 0.05, flash ? 1 : 0.08, flash ? 1 : 0.2, 1);
    CGContextFillRect(cg, CGRectMake(0, 0, W, H));
    CGContextSetRGBFillColor(cg, 1, 0.55, 0.1, 1);
    CGContextFillRect(cg, CGRectMake((double)(_frame % (FPS * 4)) / (FPS * 4) * (W - 80), 0, 80, H));
    NSDateFormatter *df = [NSDateFormatter new];
    df.dateFormat = @"HH:mm:ss.SSS";
    NSString *txt = [NSString stringWithFormat:@"frame %ld   %@   %@", _frame, [df stringFromDate:[NSDate date]],
                                               _codec.uppercaseString];
    CTFontRef font = CTFontCreateWithName(CFSTR("Menlo-Bold"), 56, NULL);
    CGColorRef col = CGColorCreateGenericGray(flash ? 0 : 1, 1);
    NSAttributedString *as = [[NSAttributedString alloc] initWithString:txt
        attributes:@{(id)kCTFontAttributeName: (__bridge id)font, (id)kCTForegroundColorAttributeName: (__bridge id)col}];
    CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)as);
    CGContextSetTextPosition(cg, 60, H / 2 - 20);
    CTLineDraw(line, cg);
    CFRelease(line); CGColorRelease(col); CFRelease(font);
    CGContextRelease(cg); CGColorSpaceRelease(cs);
    CVPixelBufferUnlockBaseAddress(pb, 0);
}

- (CMSampleBufferRef)audioForFrame CF_RETURNS_RETAINED {
    // 440 Hz beep for the first 150 ms of each second, in step with the white flash (sync check on the TV).
    int16_t pcm[SPF * 2];
    for (int k = 0; k < SPF; k++) {
        long s = _frame * SPF + k;
        double v = (s % RATE) < RATE * 15 / 100 ? 0.25 * sin(2 * M_PI * 440.0 * s / RATE) : 0;
        pcm[2 * k] = pcm[2 * k + 1] = (int16_t)(v * 32767);
    }
    CMBlockBufferRef bb = NULL;
    CMBlockBufferCreateWithMemoryBlock(NULL, NULL, sizeof pcm, NULL, NULL, 0, sizeof pcm, 0, &bb);
    CMBlockBufferReplaceDataBytes(pcm, bb, 0, sizeof pcm);
    CMSampleTimingInfo t = {.duration = CMTimeMake(1, RATE), .presentationTimeStamp = CMTimeMake(_frame * SPF, RATE),
                            .decodeTimeStamp = kCMTimeInvalid};
    size_t sz = 4;
    CMSampleBufferRef sb = NULL;
    CMSampleBufferCreate(NULL, bb, true, NULL, NULL, _afmt, SPF, 1, &t, 1, &sz, &sb);
    CFRelease(bb);
    return sb;
}

- (void)tick {
    if (!_writer) return;
    if (_writer.status == AVAssetWriterStatusFailed) {
        if (_failedLogged) return;
        _failedLogged = YES;
        plog(@"ERROR writer failed (codec %@, segments %ld): %@", _codec, g_segCount, _writer.error);
        if ([_codec isEqualToString:@"alac"] && g_segCount == 0) {
            plog(@"ALAC failed before the first media segment, restarting with AAC 256 kbit/s");
            _codec = @"aac";
            @synchronized(g_files) { [g_files removeAllObjects]; }
            [self startWriter];
        }
        return;
    }
    if (_writer.status != AVAssetWriterStatusWriting) return;
    CMTime pts = CMTimeMake(_frame, FPS);
    if (_frame == 0) g_t0 = [NSDate date];
    if (_vin.readyForMoreMediaData) {
        CVPixelBufferRef pb = NULL;
        CVPixelBufferPoolCreatePixelBuffer(NULL, _adaptor.pixelBufferPool, &pb);
        if (pb) {
            [self drawFrame:pb];
            if (![_adaptor appendPixelBuffer:pb withPresentationTime:pts]) plog(@"video append failed: %@", _writer.error);
            CVPixelBufferRelease(pb);
        }
    } else if (++_drops % 30 == 1) plog(@"video input not ready, drops %ld", _drops);
    if (_ain.readyForMoreMediaData) {
        CMSampleBufferRef sb = [self audioForFrame];
        if (![_ain appendSampleBuffer:sb]) plog(@"audio append failed: %@", _writer.error);
        CFRelease(sb);
    } else if (++_drops % 30 == 1) plog(@"audio input not ready, drops %ld", _drops);
    _frame++;
}

- (void)assetWriter:(AVAssetWriter *)writer didOutputSegmentData:(NSData *)data segmentType:(AVAssetSegmentType)type
      segmentReport:(AVAssetSegmentReport *)report {
    if (type == AVAssetSegmentTypeInitialization) {
        @synchronized(g_files) { g_files[@"init.mp4"] = data; }
        plog(@"segment init.mp4 %lu bytes", (unsigned long)data.length);
        return;
    }
    double dur = 1, start = 0;
    for (AVAssetSegmentTrackReport *tr in report.trackReports)
        if ([tr.mediaType isEqualToString:AVMediaTypeVideo]) {
            dur = CMTimeGetSeconds(tr.duration);
            start = CMTimeGetSeconds(tr.earliestPresentationTimeStamp);
        }
    long n;
    @synchronized(g_files) {
        n = g_segCount++;
        NSString *name = [NSString stringWithFormat:@"seg%ld.m4s", n];
        g_files[name] = data;
        [g_segNames addObject:name];
        [g_segDurs addObject:@(dur)];
        [g_segDates addObject:[g_t0 dateByAddingTimeInterval:start]];
        while (g_segNames.count > KEEP) {
            [g_files removeObjectForKey:g_segNames[0]];
            [g_segNames removeObjectAtIndex:0];
            [g_segDurs removeObjectAtIndex:0];
            [g_segDates removeObjectAtIndex:0];
            g_firstSeq++;
        }
        if (g_segNames.count >= 3) store_playlist();
    }
    plog(@"segment seg%ld.m4s %lu bytes %.3f s", n, (unsigned long)data.length, dur);
    if (n == 3) dispatch_async(dispatch_get_main_queue(), ^{ [self startPlayer]; });
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    _win = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 960, 600)
                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                 NSWindowStyleMaskResizable
                                         backing:NSBackingStoreBuffered defer:NO];
    _win.title = @"AirPlay video probe (I1390d1)";
    [_win makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [self startWriter];
    _timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, _q);
    dispatch_source_set_timer(_timer, dispatch_time(DISPATCH_TIME_NOW, 0), NSEC_PER_SEC / FPS, NSEC_PER_MSEC);
    dispatch_source_set_event_handler(_timer, ^{ [self tick]; });
    dispatch_resume(_timer);
    if (_quitAfter > 0)
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(_quitAfter * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            plog(@"SELFCHECK codec=%@ segments=%ld frames=%ld itemStatus=%ld currentTime=%.2f", self->_codec, g_segCount,
                 self->_frame, (long)self->_player.currentItem.status, CMTimeGetSeconds(self->_player.currentTime));
            [NSApp terminate:nil];
        });
}

- (void)startPlayer {
    plog(@"player URL %@", _url);
    _player = [AVPlayer playerWithURL:[NSURL URLWithString:_url]];
    _player.allowsExternalPlayback = YES;
    _player.muted = !_sound;
    for (NSString *k in @[@"status", @"timeControlStatus", @"externalPlaybackActive", @"currentItem.status"])
        [_player addObserver:self forKeyPath:k options:NSKeyValueObservingOptionInitial context:NULL];
    NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
    [nc addObserverForName:AVPlayerItemNewErrorLogEntryNotification object:nil queue:nil usingBlock:^(NSNotification *n) {
        AVPlayerItemErrorLogEvent *e = [(AVPlayerItem *)n.object errorLog].events.lastObject;
        plog(@"ERROR item error log: %ld %@ %@ uri %@", (long)e.errorStatusCode, e.errorDomain, e.errorComment, e.URI);
    }];
    [nc addObserverForName:AVPlayerItemFailedToPlayToEndTimeNotification object:nil queue:nil
                usingBlock:^(NSNotification *n) { plog(@"ERROR failed to play to end: %@", n.userInfo); }];
    [nc addObserverForName:AVPlayerItemPlaybackStalledNotification object:nil queue:nil
                usingBlock:^(NSNotification *n) { plog(@"playback stalled"); }];
    __weak Probe *ws = self;
    _timeObs = [_player addPeriodicTimeObserverForInterval:CMTimeMake(5, 1) queue:dispatch_get_main_queue()
                                                usingBlock:^(CMTime t) { [ws logTimes]; }];

    AVPlayerView *pv = [[AVPlayerView alloc] initWithFrame:NSMakeRect(0, 40, 960, 560)];
    pv.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    pv.controlsStyle = AVPlayerViewControlsStyleNone;
    pv.player = _player;
    AVRoutePickerView *rp = [[AVRoutePickerView alloc] initWithFrame:NSMakeRect(8, 4, 32, 32)];
    rp.player = _player;
    _status = [NSTextField labelWithString:@"starting"];
    _status.frame = NSMakeRect(48, 10, 900, 20);
    _status.autoresizingMask = NSViewWidthSizable;
    NSView *root = _win.contentView;
    [root addSubview:pv];
    [root addSubview:rp];
    [root addSubview:_status];
    [_player play];
}

- (void)logTimes {
    AVPlayerItem *it = _player.currentItem;
    double cur = CMTimeGetSeconds(it.currentTime), edge = 0;
    NSValue *last = it.seekableTimeRanges.lastObject;
    if (last) edge = CMTimeGetSeconds(CMTimeRangeGetEnd(last.CMTimeRangeValue));
    __block long frames;
    dispatch_sync(_q, ^{ frames = self->_frame; });
    // latency = wall clock now minus the wall clock at which the frame now playing was written
    double lat = it.currentDate ? -it.currentDate.timeIntervalSinceNow : -1;
    plog(@"time player %.2f live edge %.2f (behind edge %.2f s) writer frames %ld latency %.2f s external %d",
         cur, edge, edge - cur, frames, lat, _player.externalPlaybackActive);
}

- (void)observeValueForKeyPath:(NSString *)kp ofObject:(id)o change:(NSDictionary *)c context:(void *)ctx {
    dispatch_async(dispatch_get_main_queue(), ^{
        AVPlayer *p = self->_player;
        if ([kp isEqualToString:@"externalPlaybackActive"]) {
            plog(@"externalPlaybackActive = %d", p.externalPlaybackActive);
            p.muted = !(self->_sound || p.externalPlaybackActive);  // sound only on the TV unless --sound
        } else if ([kp isEqualToString:@"currentItem.status"]) {
            plog(@"item status %ld error %@", (long)p.currentItem.status, p.currentItem.error);
        } else if ([kp isEqualToString:@"status"]) {
            plog(@"player status %ld error %@", (long)p.status, p.error);
        } else {
            plog(@"timeControlStatus %ld reason %@", (long)p.timeControlStatus, p.reasonForWaitingToPlay);
        }
        self->_status.stringValue = [NSString stringWithFormat:@"%@   codec %@   external %@   muted %@", self->_url,
            self->_codec.uppercaseString, p.externalPlaybackActive ? @"YES (on TV)" : @"no", p.muted ? @"yes" : @"no"];
    });
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app { return YES; }
@end

int main(int argc, const char **argv) {
    @autoreleasepool {
        NSString *codec = @"alac", *ip = nil, *logPath = [NSHomeDirectory()
            stringByAppendingPathComponent:@"Library/Logs/airplay-video-probe.log"];
        int port = 8099;
        BOOL sound = NO;
        double quitAfter = 0;
        for (int k = 1; k < argc; k++) {
            NSString *a = @(argv[k]), *v = k + 1 < argc ? @(argv[k + 1]) : nil;
            if ([a isEqualToString:@"--codec"] && v) { codec = v.lowercaseString; k++; }
            else if ([a isEqualToString:@"--port"] && v) { port = v.intValue; k++; }
            else if ([a isEqualToString:@"--ip"] && v) { ip = v; k++; }
            else if ([a isEqualToString:@"--log"] && v) { logPath = v; k++; }
            else if ([a isEqualToString:@"--quit-after"] && v) { quitAfter = v.doubleValue; k++; }
            else if ([a isEqualToString:@"--sound"]) sound = YES;
        }
        if (![codec isEqualToString:@"alac"] && ![codec isEqualToString:@"aac"]) {
            fprintf(stderr, "--codec must be alac or aac\n");
            return 2;
        }
        [[NSFileManager defaultManager] createFileAtPath:logPath contents:nil attributes:nil];
        g_log = [NSFileHandle fileHandleForWritingAtPath:logPath];
        g_files = [NSMutableDictionary new];
        g_segNames = [NSMutableArray new];
        g_segDurs = [NSMutableArray new];
        g_segDates = [NSMutableArray new];
        if (!ip) ip = lan_ipv4();
        if (!ip) { plog(@"ERROR no LAN IPv4 on en*; pass --ip"); return 1; }
        NSString *url = [NSString stringWithFormat:@"http://%@:%d/live.m3u8", ip, port];
        plog(@"probe start codec=%@ url=%@ log=%@ sound=%d", codec, url, logPath, sound);
        if (!http_start(port)) return 1;
        NSApplication *app = [NSApplication sharedApplication];
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        Probe *probe = [[Probe alloc] initWithCodec:codec sound:sound quitAfter:quitAfter url:url];
        app.delegate = probe;
        [app run];
    }
    return 0;
}
