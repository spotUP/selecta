/* digibooster16 adapter (I1503H): third_party/digibooster16/DigiBooster16.s through the shared hippo_native adapter.
 * Init register roles "----MSU---" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_digibooster16_code[];
extern const uint32_t sel_hn_digibooster16_size;
extern const uint32_t sel_hn_digibooster16_relocs[];
extern const uint32_t sel_hn_digibooster16_nrelocs;

static const hn_desc g_hn = {"digibooster16", "digi", sel_hn_digibooster16_code, &sel_hn_digibooster16_size,
                             0, HN_NONE, 4, HN_NONE, "----MSU---", 4, 68000,
                             131072, hn_digibooster16_probe, 0, 0, 0, 0, NULL, 0,
                             sel_hn_digibooster16_relocs, &sel_hn_digibooster16_nrelocs};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
