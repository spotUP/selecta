/* aon8 adapter (I1503H): third_party/aon8/aon8_player8ch_18feb19953.s through the shared hippo_native adapter.
 * Init register roles "----MVS-C-" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_aon8_code[];
extern const uint32_t sel_hn_aon8_size;

static const hn_desc g_hn = {"aon8", "aon8", sel_hn_aon8_code, &sel_hn_aon8_size,
                             0, 4, 8, HN_NONE, "----MVS-C-", 4, 68020,
                             131072, hn_aon8_probe, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
