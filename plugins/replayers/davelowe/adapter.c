/* davelowe adapter (I1503H): third_party/davelowe/Dave_Lowe_v3.asm through the shared hippo_native adapter.
 * Init register roles "----MVS---" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_davelowe_code[];
extern const uint32_t sel_hn_davelowe_size;

static const hn_desc g_hn = {"davelowe", "dl", sel_hn_davelowe_code, &sel_hn_davelowe_size,
                             0, 4, 8, HN_NONE, "----MVS---", 4, 68000,
                             131072, hn_davelowe_probe, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
