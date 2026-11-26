/* Optional Raspberry Pi helper client (I1530c, plan thoughts/shared/plans/2026-11-25-pi-offload.md section 1, B2 + B3).
 * The daemon is tools/pi/selecta_pi.py. Selecta works fully with no Pi: every caller falls back to its own path when
 * these calls say no.
 *
 * Find (B2): one UDP broadcast "SELECTA-PI?" to port SEL_PI_DISCOVERY_PORT, one receive window, the first valid reply
 * "SELECTA-PI <name> <version> <http port> <features>" (features a comma list) wins.
 * Health (B3): GET /health on the helper's HTTP port the first time a feature needs it, cached for the session per
 * address and port, so a down Pi costs one probe and the caller shows one status line, never a dialog. */
#ifndef SELECTA_LIBRARY_NET_PI_HELPER_H
#define SELECTA_LIBRARY_NET_PI_HELPER_H

#include <stddef.h>

#define SEL_PI_HTTP_PORT 8731u
#define SEL_PI_DISCOVERY_PORT 8732u
#define SEL_PI_FIND_WAIT_MS 1000u

typedef struct sel_pi_info {
    char addr[16];      /* dotted quad the reply came from (Find only; the parser leaves it as it was) */
    char name[64];      /* the daemon's name, spaces sent as '_' */
    char version[32];
    unsigned port;      /* HTTP port */
    char features[128]; /* comma list: decode, catalogue, covers, sources, record, scrobble */
} sel_pi_info;

/* Find results; also the value of sel_state.pi_find_result (0 before the first Find). */
enum { SEL_PI_FIND_FOUND = 1, SEL_PI_FIND_NONE = 2, SEL_PI_FIND_NET = 3 };

/* 1 when data[0..len) is a valid reply; out is filled then (addr untouched). Pure, no socket. */
int sel_pi_parse_reply(const char* data, size_t len, sel_pi_info* out);
/* Broadcasts and waits up to wait_ms. Returns SEL_PI_FIND_FOUND (out filled), SEL_PI_FIND_NONE or SEL_PI_FIND_NET. */
int sel_pi_find(sel_pi_info* out, unsigned wait_ms);
/* 1 when the feature name is in a comma list. */
int sel_pi_has_feature(const char* features, const char* feature);

/* Probe: 1 when addr:port answers GET /health with 200. */
typedef int (*sel_pi_probe_fn)(const char* addr, unsigned port);
/* The session health cache: probes addr:port once (probe NULL means the real HTTP probe; port 0 means 8731) and
 * answers from the cache afterwards. 0 for an empty address. Engine thread only. First caller: I1530d. */
int sel_pi_available(const char* addr, unsigned port, sel_pi_probe_fn probe);
/* Forgets every cached answer (a Find, the test). */
void sel_pi_health_reset(void);
/* The one status line a caller shows when the helper is set but down. */
const char* sel_pi_down_line(void);

/* "http://addr:port<route>?key=<key>&<arg>=<value>" with value percent-encoded (arg NULL: no second parameter), for
 * the daemon routes in tools/pi/pi_routes.py (/pcm?name=, /fetch?url=, /cover?url=). Port 0 means 8731. 1 when it fits. */
int sel_pi_url(char* out, size_t n, const char* addr, unsigned port, const char* route, const char* key, const char* arg,
               const char* value);
/* Plan A5 route rule: 1 when a song goes to the Pi decode stream, that is Pi decode is on in Settings, no native player
 * can take the song on this CPU tier (native_ok 0), and the helper at addr:port is healthy. A native player always
 * wins (Johan: only formats the Amiga struggles with). The engine calls it in prepare_slot when no player took the song (I1530d). */
int sel_pi_route_decode(int pi_decode_on, int native_ok, const char* addr, unsigned port, sel_pi_probe_fn probe);

/* I1530d (plan A4): POSTs the song to http://addr:port/pcm?key=&name=&rate=&ch=2 and writes the reply to `out_path`
 * behind the 16-byte pipcm header ("SELPCM16", rate and channels as big-endian u32; plugins/replayers/pipcm/probe.h),
 * the file the pipcm player opens. The Pi renders the whole song before the first byte, so the first-byte limit is
 * long (two minutes). 1 on a 200 audio/L16 reply with samples; on any failure the file is removed and 0 returned. */
#define SEL_PI_PCM_HEADER 16u
void sel_pi_pcm_header(unsigned char out[SEL_PI_PCM_HEADER], unsigned long rate, unsigned long channels);
int sel_pi_decode_file(const char* addr, unsigned port, const char* key, const char* name, unsigned rate,
                       const void* song, size_t size, const char* out_path);

#endif
