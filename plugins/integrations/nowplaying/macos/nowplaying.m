/* macOS Now Playing integration (plan M1.2 phase 6, row I81). Publishes title,
 * artist, duration, position and play state to MPNowPlayingInfoCenter and
 * turns the media keys and Control Center buttons (MPRemoteCommandCenter)
 * into protocol lines. Objective-C lives only in this plugin.
 *
 * Remote command handlers run on the main thread's run loop. INT_POLL spins
 * that run loop for zero seconds once per shell turn, so every handler runs
 * inside INT_POLL and queues its line there, never from INT_ON_EVENT. */
#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <MediaPlayer/MediaPlayer.h>

#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/integration.h>
#include <selecta/plugin.h>
#include <selecta/tags.h>

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct np_state {
    sel_int_host ih;
    __strong id targets[6]; /* command handler tokens, removed on close */
    __strong id album;      /* I1390a: album title and cover of the song at `art_path`, looked up when the track changes, not per tick */
    __strong id artwork;
    char art_path[1024];
    int art_tries;           /* cover retries for this track, see retry_artwork */
    CFAbsoluteTime art_next; /* earliest time of the next retry */
} np_state;

/* I1390a: the cover as artwork, or nil. The bounds are the bitmap's pixel size (NSImage.size is in points and shrinks
 * with the file's DPI), and the handler hands back an image drawn at the size the receiver asks for. */
static id load_artwork(np_state* s, const char* path) {
    uint8_t* data = NULL;
    uint32_t len = 0;
    if (s->ih.cover == NULL || !s->ih.cover(s->ih.ctx, path, &data, &len)) {
        return nil;
    }
    NSImage* img = [[NSImage alloc] initWithData:[NSData dataWithBytesNoCopy:data length:len freeWhenDone:YES]];
    NSImageRep* rep = img.representations.firstObject;
    if (img == nil || rep == nil || rep.pixelsWide <= 0 || rep.pixelsHigh <= 0) {
        return nil;
    }
    CGSize px = CGSizeMake((CGFloat)rep.pixelsWide, (CGFloat)rep.pixelsHigh);
    img.size = px;
    return [[MPMediaItemArtwork alloc] initWithBoundsSize:px
                                           requestHandler:^NSImage*(CGSize size) {
                                             if (size.width <= 0 || size.height <= 0 || CGSizeEqualToSize(size, px)) {
                                               return img;
                                             }
                                             return [NSImage imageWithSize:size
                                                                   flipped:NO
                                                            drawingHandler:^BOOL(NSRect r) {
                                                              [img drawInRect:r];
                                                              return YES;
                                                            }];
                                           }];
}

/* I1390a: the album and cover are fetched once per track; an elapsed-time tick reuses them. A song whose cover is not in
 * the library yet (the desktop fetches covers after the song starts) is retried from np_poll, see retry_artwork. */
static id load_album(np_state* s, const char* path) {
    char album[256];
    if (s->ih.album != NULL && s->ih.album(s->ih.ctx, path, album, sizeof album) && album[0] != '\0') {
        return [NSString stringWithUTF8String:album];
    }
    return nil;
}

static void refresh_art(np_state* s, const sel_state* snap) {
    if (strcmp(s->art_path, snap->song.path) == 0) {
        return;
    }
    snprintf(s->art_path, sizeof s->art_path, "%s", snap->song.path);
    s->album = nil;
    s->artwork = nil;
    s->art_tries = 0;
    s->art_next = CFAbsoluteTimeGetCurrent() + 1.0;
    s->album = load_album(s, snap->song.path);
    s->artwork = load_artwork(s, snap->song.path);
}

/* I1390a: a cover that lands in the library after the track started reaches the Now Playing info (and so the AirPlay
 * receiver) without waiting for the next state event. Once a second for the first 30 seconds of the track.
 * I1531-DLNACOVER: the album name too. Both lookups never wait for a busy library (integration_host.c), so a miss at
 * song start may only mean the library was busy. */
static void retry_artwork(np_state* s) {
    MPNowPlayingInfoCenter* center;
    NSMutableDictionary* info;
    id album = nil, artwork = nil;
    CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
    if (s->art_path[0] == '\0' || (s->artwork != nil && s->album != nil) || s->art_tries >= 30 || now < s->art_next) {
        return;
    }
    s->art_tries++;
    s->art_next = now + 1.0;
    if (s->album == nil) {
        album = s->album = load_album(s, s->art_path);
    }
    if (s->artwork == nil) {
        artwork = s->artwork = load_artwork(s, s->art_path);
    }
    center = [MPNowPlayingInfoCenter defaultCenter];
    if ((album == nil && artwork == nil) || center.nowPlayingInfo == nil) {
        return;
    }
    info = [center.nowPlayingInfo mutableCopy];
    if (album != nil) {
        info[MPMediaItemPropertyAlbumTitle] = album;
    }
    if (artwork != nil) {
        info[MPMediaItemPropertyArtwork] = artwork;
    }
    center.nowPlayingInfo = info;
}

static void publish(np_state* s, const sel_state* snap) {
    MPNowPlayingInfoCenter* center = [MPNowPlayingInfoCenter defaultCenter];
    NSMutableDictionary* info = [NSMutableDictionary dictionary];
    const char* title = snap->song.meta != NULL ? (const char*)sel_tag_find(snap->song.meta, SEL_META_TITLE, 0) : NULL;
    const char* author =
        snap->song.meta != NULL ? (const char*)sel_tag_find(snap->song.meta, SEL_META_AUTHOR, 0) : NULL;
    if (snap->song.path == NULL) {
        s->art_path[0] = '\0';
        s->album = nil;
        s->artwork = nil;
        center.nowPlayingInfo = nil;
        center.playbackState = MPNowPlayingPlaybackStateStopped;
        return;
    }
    if (title != NULL && title[0] != '\0') {
        info[MPMediaItemPropertyTitle] = [NSString stringWithUTF8String:title];
    } else {
        info[MPMediaItemPropertyTitle] = [[NSString stringWithUTF8String:snap->song.path] lastPathComponent];
    }
    refresh_art(s, snap);
    if (s->album != nil) {
        info[MPMediaItemPropertyAlbumTitle] = s->album;
    }
    if (s->artwork != nil) {
        info[MPMediaItemPropertyArtwork] = s->artwork;
    }
    if (author != NULL && author[0] != '\0') {
        info[MPMediaItemPropertyArtist] = [NSString stringWithUTF8String:author];
    }
    if (snap->song.duration_ms > 0) {
        info[MPMediaItemPropertyPlaybackDuration] = @(snap->song.duration_ms / 1000.0);
    }
    info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(snap->song.position_ms / 1000.0);
    info[MPNowPlayingInfoPropertyPlaybackRate] = @(snap->play == SEL_PLAYING ? 1.0 : 0.0);
    info[MPNowPlayingInfoPropertyDefaultPlaybackRate] = @1.0;
    // Without an explicit audio media type, AirPlay receivers (Apple TV) may not
    // treat the entry as a music session and show no title, artist or cover.
    info[MPNowPlayingInfoPropertyMediaType] = @(MPNowPlayingInfoMediaTypeAudio);
    // State first: macOS only routes the info to remote displays for an app it
    // already considers the active playing Now Playing app.
    center.playbackState = snap->play == SEL_PLAYING   ? MPNowPlayingPlaybackStatePlaying
                           : snap->play == SEL_PAUSED ? MPNowPlayingPlaybackStatePaused
                                                      : MPNowPlayingPlaybackStateStopped;
    center.nowPlayingInfo = info;
}

static void* np_open(const sel_host* host, const sel_int_host* ih) {
    np_state* s = calloc(1, sizeof *s);
    MPRemoteCommandCenter* rc;
    sel_int_host hostcopy;
    (void)host;
    if (s == NULL) {
        return NULL;
    }
    s->ih = *ih;
    hostcopy = *ih;
    rc = [MPRemoteCommandCenter sharedCommandCenter];
    typedef struct {
        MPRemoteCommand* cmd;
        const char* line;
    } binding;
    binding b[5] = {{rc.playCommand, "PLAY"},
                    {rc.pauseCommand, "PAUSE_PLAYBACK on"},
                    {rc.togglePlayPauseCommand, "PAUSE"},
                    {rc.nextTrackCommand, "NEXT"},
                    {rc.previousTrackCommand, "PREV"}};
    for (int i = 0; i < 5; i++) {
        const char* line = b[i].line;
        b[i].cmd.enabled = YES;
        s->targets[i] = [b[i].cmd addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* ev) {
          (void)ev;
          return hostcopy.send_command(hostcopy.ctx, line) == 0 ? MPRemoteCommandHandlerStatusSuccess
                                                                 : MPRemoteCommandHandlerStatusCommandFailed;
        }];
    }
    rc.changePlaybackPositionCommand.enabled = YES;
    s->targets[5] = [rc.changePlaybackPositionCommand
        addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* ev) {
          char line[48];
          MPChangePlaybackPositionCommandEvent* pe = (MPChangePlaybackPositionCommandEvent*)ev;
          snprintf(line, sizeof line, "SEEK %u", (unsigned)(pe.positionTime * 1000.0));
          return hostcopy.send_command(hostcopy.ctx, line) == 0 ? MPRemoteCommandHandlerStatusSuccess
                                                                 : MPRemoteCommandHandlerStatusCommandFailed;
        }];
    return s;
}

static void np_on_event(void* state, const sel_message* evt, const sel_state* snap) {
    if (evt->id == SEL_EVT_STATE || evt->id == SEL_EVT_SONG_OPENED || evt->id == SEL_EVT_SEEKED ||
        evt->id == SEL_EVT_SONG_ENDED) {
        publish(state, snap);
    }
}

static void np_poll(void* state) {
    retry_artwork(state);
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
}

static void np_close(void* state) {
    np_state* s = state;
    MPRemoteCommandCenter* rc = [MPRemoteCommandCenter sharedCommandCenter];
    MPRemoteCommand* cmds[6] = {rc.playCommand,          rc.pauseCommand,         rc.togglePlayPauseCommand,
                                rc.nextTrackCommand,     rc.previousTrackCommand, rc.changePlaybackPositionCommand};
    for (int i = 0; i < 6; i++) {
        if (s->targets[i] != nil) {
            [cmds[i] removeTarget:s->targets[i]];
            s->targets[i] = nil;
        }
    }
    [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = nil;
    free(s);
}

static sel_tag g_hooks[7];
static sel_tag g_desc[5];

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[0], SEL_INT_NAME, (uintptr_t) "macOS Now Playing");
    set(&g_hooks[1], SEL_INT_OPEN, SEL_TAG_FN(np_open));
    set(&g_hooks[2], SEL_INT_ON_EVENT, SEL_TAG_FN(np_on_event));
    set(&g_hooks[3], SEL_INT_POLL, SEL_TAG_FN(np_poll));
    set(&g_hooks[4], SEL_INT_CLOSE, SEL_TAG_FN(np_close));
    set(&g_hooks[5], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_INTEGRATION);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "nowplaying");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
