/* p61a adapter (I1503H-C8): third_party/p61a/p61a_shim.s (Photon P6112 playroutine, generic all-effects build) through the shared
 * hippo_native adapter. Shim entries 0 init, 4 play (once per frame, called by the adapter's vblank server), 8 end. Init reads
 * only a0 = module (the shim sets a1/a2/a4/d0 itself). The adapter's work words are unused by P61A: it has no song-end flag, so
 * looping is never reported. UNVERIFIED: no build or rig run was allowed; p61system=1 makes P61_Init allocate audio.device and a
 * CIA resource (lev6 server), which may collide with Selecta's own audio ownership. */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_p61a_code[];
extern const uint32_t sel_hn_p61a_size;

static const hn_desc g_hn = {"p61a", "p61", sel_hn_p61a_code, &sel_hn_p61a_size,
                             0, 4, 8, HN_NONE, "----M-----", 4, 68000,
                             65536, hn_p61a_probe, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
