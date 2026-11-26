/* I1390d: the AirPlay video path of the CoreAudio output (design 2026-11-25-i1390d-airplay-video.md section 4). The
 * engine's PCM plus the TV screen picture are encoded by one AVAssetWriter into live fMP4 HLS (1 s segments) and
 * served on the LAN; an Apple TV plays that stream, so picture and sound share the TV's clock. coreaudio.c drives it
 * through the same ca_av_backend table as the AirPlay route renderer; the host test swaps in a fake.
 *
 * Mac only: AVFoundation and AirPlay video have no AmigaOS path (RULES 4a exemption; the shared HLS ring and HTTP
 * server it uses build on the Amiga for the Amiga TV measure). */
#ifndef SEL_COREAUDIO_TV_STREAM_H
#define SEL_COREAUDIO_TV_STREAM_H

#include <stddef.h>
#include <stdint.h>

#include "coreaudio_av.h"

/* Queue ahead of the stream's wall clock: the writer encodes in real time, so a short lead keeps the stream live. */
#define CA_TV_AHEAD_MS 250u
/* Measured glass-to-glass on Johan's Apple TV with these settings (agent-reports/I1390d-delay.md, try B). */
#define CA_TV_STREAM_MS 4740u

extern const ca_av_backend ca_tv_stream;

/* SEL_OUT_VIDEO_FRAME / SEL_OUT_STREAM_URL (include/selecta/output.h): plugin-global, any thread. */
int ca_tv_video_frame(const void* bgra, uint32_t w, uint32_t h, uint32_t stride);
int ca_tv_stream_url(char* out, size_t cap);

#endif
