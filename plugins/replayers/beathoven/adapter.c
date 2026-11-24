/* beathoven adapter (I1503H-C11): third_party/beathoven/beathoven_shim.s through the shared hippo_native adapter.
 * The song is a self-playing hunk executable; the shim relocates it in place (init, a0 module, role M) and calls its
 * table: init 0, play 4 (every frame), end 8. UNVERIFIED: no build or rig run. */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_beathoven_code[];
extern const uint32_t sel_hn_beathoven_size;

static const hn_desc g_hn = {"beathoven", "bss", sel_hn_beathoven_code, &sel_hn_beathoven_size,
                             0, 4, 8, HN_NONE, "----M-----", 4, 68000,
                             65536, hn_beathoven_probe, 0, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
