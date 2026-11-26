/* bpsm adapter (I1503H): third_party/bpsm/bpsm.S through the shared hippo_native adapter.
 * Init register roles "WC--MSPNV-" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_bpsm_code[];
extern const uint32_t sel_hn_bpsm_size;

static const hn_desc g_hn = {"bpsm", "bp", sel_hn_bpsm_code, &sel_hn_bpsm_size,
                             0, 4, HN_NONE, HN_NONE, "WC--MSPNV-", 4, 68000,
                             131072, hn_bpsm_probe, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
