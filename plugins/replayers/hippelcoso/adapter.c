/* hippelcoso adapter (I1503H): third_party/hippelcoso/Hippelcoso_ahi5.s through the shared hippo_native adapter.
 * Init register roles "0L--MSXC--R" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_hippelcoso_code[];
extern const uint32_t sel_hn_hippelcoso_size;

static const hn_desc g_hn = {"hippelcoso", "hip,hipc,soc,coso", sel_hn_hippelcoso_code, &sel_hn_hippelcoso_size,
                             0, 4, 8, HN_NONE, "0L--MSXC--R", 4, 68000,
                             131072, hn_hippelcoso_probe, 0, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
