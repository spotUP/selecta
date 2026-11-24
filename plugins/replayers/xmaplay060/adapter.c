/* xmaplay060 adapter (I1503H): third_party/xmaplay060/xmaplay060.s through the shared hippo_native adapter.
 * Init register roles "ARDLMS----" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_xmaplay060_code[];
extern const uint32_t sel_hn_xmaplay060_size;

static const hn_desc g_hn = {"xmaplay060", "xm", sel_hn_xmaplay060_code, &sel_hn_xmaplay060_size,
                             0, HN_NONE, 4, 8, "ARDLMS----", 4, 68020,
                             131072, hn_xmaplay060_probe, 0, 12};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
