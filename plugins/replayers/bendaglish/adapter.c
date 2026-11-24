/* bendaglish adapter (I1503H): third_party/bendaglish/Benn_Daglishv3.s through the shared hippo_native adapter.
 * Init register roles "0---MVS---" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_bendaglish_code[];
extern const uint32_t sel_hn_bendaglish_size;

static const hn_desc g_hn = {"bendaglish", "bd", sel_hn_bendaglish_code, &sel_hn_bendaglish_size,
                             0, 4, 8, HN_NONE, "0---MVS---", 4, 68000,
                             131072, hn_bendaglish_probe, 0};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
