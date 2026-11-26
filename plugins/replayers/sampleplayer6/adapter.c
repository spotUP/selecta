/* sampleplayer6 adapter (I1503H-C6): third_party/sampleplayer6/sampleplayer6.s through the shared hippo_native adapter.
 * The player reads the file itself in its own DOS process: HN_F_FILE (DosBase, GfxBase, path or T: spool).
 * Entry table (6-byte jmp entries): init 0, end 6, stop 12, cont 18, vol 24, ahi_update 30, ahinfo 36.
 * Init roles "3KYZ-BETF--P00": d0 buffer code 3 (32 kB), d1 format from magic, d2/d3 channel stubs, a1 DosBase, a2 GfxBase,
 * a3 name, a4 path, d5 total-time pointer, d6 calibration 0, a6 force rate 0. Stack "0w0L00Sw0" (24 bytes):
 * mhiLibName 0, mhiEnable 0, streamLength = size, XPKBase 0, colordiv 0, songover pointer, kutistus 0.
 * mp3/mp2 are left out: they need mhi.library (init takes its name on the stack, not wired). End is polled from the songover byte (role S). UNVERIFIED: no build or rig run. */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_sampleplayer6_code[];
extern const uint32_t sel_hn_sampleplayer6_size;

static const hn_desc g_hn = {"sampleplayer6", "wav,aif,aiff,aifc,iff,8svx", sel_hn_sampleplayer6_code,
                             &sel_hn_sampleplayer6_size, 0, HN_NONE, 6, 12, "3KYZ-BETF--P00", 4, 68000, 131072,
                             hn_sampleplayer6_probe, 0, 18, 36, 24, "0w0L00Sw0", HN_F_FILE};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
