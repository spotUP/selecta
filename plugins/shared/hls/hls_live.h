/* Live HLS playlist and segment ring (I1390d2, design 2026-11-25-i1390d-airplay-video.md section 3). Holds the fMP4
 * init segment and the newest `window` media segments, and writes the playlist an AirPlay receiver polls:
 * EXT-X-VERSION 7, TARGETDURATION, EXT-X-MAP init, MEDIA-SEQUENCE, EXT-X-START, no ENDLIST. Entry names are
 * "live.m3u8", "init.mp4" and "s<seq>.m4s". Pure C, no locking: the caller serialises (the Mac stream writer feeds it on
 * the encoder thread and serves it on the HTTP thread under one mutex). Shared on purpose: the Amiga TV measure (I1390b
 * design 2.2) needs the same live HLS from a LAN server.
 *
 * Defaults are the measured best on Johan's Apple TV (agent-reports/I1390d-delay.md try B): 1 s segments, a 3-segment
 * window, start 1.5 s from the live edge; about 4.7 s glass-to-glass. */
#ifndef SELECTA_SHARED_HLS_LIVE_H
#define SELECTA_SHARED_HLS_LIVE_H

#include <stddef.h>

#define SEL_HLS_WINDOW_MAX 8
#define SEL_HLS_WINDOW_DEFAULT 3
#define SEL_HLS_START_DEFAULT 1.5

typedef struct sel_hls_seg {
    unsigned char* data;
    size_t len;
    double dur; /* seconds */
    unsigned long seq;
} sel_hls_seg;

typedef struct sel_hls_live {
    unsigned char* init;
    size_t init_len;
    sel_hls_seg seg[SEL_HLS_WINDOW_MAX]; /* oldest first */
    unsigned count, window;
    unsigned long next_seq;
    double start; /* EXT-X-START offset from the live edge in seconds, 0 = none */
} sel_hls_live;

/* window 0 = SEL_HLS_WINDOW_DEFAULT, clamped to 1..SEL_HLS_WINDOW_MAX; start < 0 = SEL_HLS_START_DEFAULT. */
void sel_hls_live_init(sel_hls_live* h, unsigned window, double start);
/* Copies the bytes. 0 on success, -1 out of memory (state unchanged). */
int sel_hls_live_set_init(sel_hls_live* h, const void* data, size_t len);
/* Appends a media segment (copied), dropping the oldest past the window. 0 on success, -1 out of memory. */
int sel_hls_live_add(sel_hls_live* h, const void* data, size_t len, double dur);
/* Writes the playlist; returns its length, or -1 when it does not fit or no init/segment exists yet. */
int sel_hls_live_playlist(const sel_hls_live* h, char* out, size_t cap);
/* sel_cast_http_get_fn shape: a malloc'd copy of entry `name`. 0 found, -1 unknown or not there yet. */
int sel_hls_live_get(void* h, const char* name, unsigned char** data, size_t* len, const char** mime);
void sel_hls_live_free(sel_hls_live* h);

#endif
