/* I1039: the system AirPlay picker inside the SDL window. Selecta's UI is custom-drawn, and macOS has no public call that
 * opens the AirPlay route menu programmatically, so a real AVRoutePickerView (button colours clear, no border) sits over
 * the "AirPlay Speakers" row while the device menu is open; the click lands on it and macOS shows its own route menu.
 * The audio picker has no player, so the route it picks is the app's own route, which reaches the AVSampleBufferAudioRenderer
 * of the CoreAudio output (proven on a HomePod, 2026-11-03) and never the HAL unit. The delegate counts presentations;
 * the UI turns a new one into the route pick (PREF_SET output.device selecta:airplay-route). Compiled with ARC. */
#include "route_picker.h"

#import <AVKit/AVKit.h>
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

@interface SelRoutePicker : NSObject <AVRoutePickerViewDelegate>
@property(nonatomic, strong) AVRoutePickerView* view;
@property(nonatomic) unsigned presents; /* routePickerViewWillBeginPresentingRoutes calls */
@property(nonatomic) BOOL presenting;  /* the route menu is open: the anchor view must stay */
@property(nonatomic) BOOL hide_after;  /* the UI asked to hide while the menu was open */
@property(nonatomic, strong) AVPlayer* player; /* I1390d: the video picker's player; nil on the audio route picker */
@property(nonatomic, copy) NSString* url;      /* the stream the player has, nil for none */
@end

@implementation SelRoutePicker
- (void)routePickerViewWillBeginPresentingRoutes:(AVRoutePickerView*)v {
    (void)v;
    self.presents++;
    self.presenting = YES;
}
- (void)routePickerViewDidEndPresentingRoutes:(AVRoutePickerView*)v {
    self.presenting = NO;
    if (self.hide_after) {
        v.hidden = YES;
        self.hide_after = NO;
    }
}
@end

static SelRoutePicker* route_picker_make(void) {
    {
        SelRoutePicker* p = [[SelRoutePicker alloc] init];
        AVRoutePickerView* v = [[AVRoutePickerView alloc] initWithFrame:NSMakeRect(0, 0, 16, 16)];
        NSInteger st;
        v.routePickerButtonBordered = NO;
        for (st = AVRoutePickerViewButtonStateNormal; st <= AVRoutePickerViewButtonStateActiveHighlighted; st++) {
            [v setRoutePickerButtonColor:[NSColor clearColor] forState:(AVRoutePickerViewButtonState)st];
        }
        v.delegate = p;
        v.hidden = YES;
        p.view = v;
        return p;
    }
}

void* sel_route_picker_new(void) {
    @autoreleasepool {
        return (__bridge_retained void*)route_picker_make();
    }
}

/* I1390d: try B of the delay probe (agent-reports/I1390d-delay.md): 1 s forward buffer and no stall wait keep the TV
 * near the live edge. */
void* sel_route_picker_new_video(void) {
    @autoreleasepool {
        SelRoutePicker* p = route_picker_make();
        __weak SelRoutePicker* wp = p;
        /* AIRPLAY-MENU-D4F7: the first AVPlayer in a process loads the media stack (60-95 ms idle, 421-945 ms under load,
         * abe55686), and this ran on the UI thread the first time the device menu opened: the beach ball on the AirPlay
         * button. The player is built on a global queue and installed on the main queue; until then p.player is nil, which
         * every video call already treats as "no stream yet". */
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            AVPlayer* pl = [[AVPlayer alloc] init];
            pl.allowsExternalPlayback = YES;
            pl.automaticallyWaitsToMinimizeStalling = NO;
            pl.muted = YES;
            dispatch_async(dispatch_get_main_queue(), ^{
                SelRoutePicker* sp = wp;
                if (sp != nil) {
                    sp.player = pl;
                    sp.view.player = pl;
                }
            });
        });
        return (__bridge_retained void*)p;
    }
}

void sel_route_picker_video_url(void* picker, const char* url) {
    @autoreleasepool {
        SelRoutePicker* p = (__bridge SelRoutePicker*)picker;
        NSString* u = url != NULL ? [NSString stringWithUTF8String:url] : nil;
        AVPlayerItem* it;
        if (p.player == nil || (u == nil && p.url == nil) || (u != nil && [u isEqualToString:p.url])) {
            return;
        }
        p.url = u;
        if (u == nil) {
            [p.player pause];
            [p.player replaceCurrentItemWithPlayerItem:nil];
            return;
        }
        it = [AVPlayerItem playerItemWithURL:[NSURL URLWithString:u]];
        it.preferredForwardBufferDuration = 1.0;
        [p.player replaceCurrentItemWithPlayerItem:it];
        [p.player play];
    }
}

int sel_route_picker_video_state(void* picker) {
    SelRoutePicker* p = (__bridge SelRoutePicker*)picker;
    AVPlayerItem* it = p.player.currentItem;
    BOOL ext = p.player.externalPlaybackActive;
    if (p.player.muted == ext) {
        p.player.muted = !ext;
    }
    if (it == nil) {
        return 0;
    }
    if (it.status == AVPlayerItemStatusFailed || p.player.status == AVPlayerStatusFailed) {
        return -1;
    }
    return ext ? 2 : 1;
}

void sel_route_picker_free(void* picker) {
    @autoreleasepool {
        SelRoutePicker* p = (__bridge_transfer SelRoutePicker*)picker;
        [p.player pause];
        p.view.player = nil;
        p.view.delegate = nil;
        [p.view removeFromSuperview];
        p = nil;
    }
}

/* x, y, w, h in window points from the top left. show = 0 hides the view, or defers the hide until the route menu closes
 * (removing the anchor would close the menu under the user's pointer). */
void sel_route_picker_place(void* picker, void* nswindow, double x, double y, double w, double h, int show) {
    @autoreleasepool {
        SelRoutePicker* p = (__bridge SelRoutePicker*)picker;
        NSWindow* win = (__bridge NSWindow*)nswindow;
        NSView* host = win.contentView;
        if (!show) {
            if (p.presenting) {
                p.hide_after = YES;
            } else {
                p.view.hidden = YES;
            }
            return;
        }
        p.hide_after = NO;
        if (host == nil) {
            return;
        }
        if (p.view.superview != host) {
            [host addSubview:p.view positioned:NSWindowAbove relativeTo:nil];
        }
        p.view.frame = NSMakeRect(x, host.isFlipped ? y : host.bounds.size.height - y - h, w, h);
        p.view.hidden = NO;
    }
}

unsigned sel_route_picker_presents(void* picker) {
    SelRoutePicker* p = (__bridge SelRoutePicker*)picker;
    return p.presents;
}

int sel_route_picker_visible(void* picker) {
    SelRoutePicker* p = (__bridge SelRoutePicker*)picker;
    return p.view.superview != nil && !p.view.hidden;
}

int sel_metal_layer_pin(void* layer) { /* RESIZE-STRETCH-8C4F, see route_picker.h; here because this is the backend's AppKit glue */
    CALayer* l = (__bridge CALayer*)layer;
    if (l == nil) {
        return 0;
    }
    l.contentsGravity = [l contentsAreFlipped] ? kCAGravityBottomLeft : kCAGravityTopLeft; /* the names follow the layer's y axis */
    l.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
    return 1;
}
