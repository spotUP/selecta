/* gmc adapter (I1503H): third_party/gmc/GameMusicCreator_v1.0.s through the shared hippo_native adapter.
 * Init register roles "N---MVSPPC" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_gmc_code[];
extern const uint32_t sel_hn_gmc_size;

static const hn_desc g_hn = {"gmc", "gmc", sel_hn_gmc_code, &sel_hn_gmc_size,
                             0, 4, HN_NONE, 8, "N---MVSPPC", 4, 68000,
                             131072, hn_gmc_probe, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
