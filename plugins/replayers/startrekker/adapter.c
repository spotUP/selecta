/* startrekker adapter (I1503H): third_party/startrekker/startrekkerproreplay.asm through the shared hippo_native adapter.
 * Init roles "L---MQVSXC" from the source header (a0 module, a1 .nt companion, a2 volume word, a3 song end, a4 dmawait, a5 scope, d0 length);
 * entries init 0, play 4, end 8. The .nt is loaded by hn_common (HN_F_COMPANION). UNVERIFIED: no build or rig run (I1503H-C9). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_startrekker_code[];
extern const uint32_t sel_hn_startrekker_size;

static const hn_desc g_hn = {"startrekker", "flt4", sel_hn_startrekker_code, &sel_hn_startrekker_size,
                             0, 4, 8, HN_NONE, "L---MQVSXC", 4, 68000,
                             131072, hn_startrekker_probe, 0,
                             0, 0, 0, NULL, HN_F_COMPANION, NULL, NULL, ".nt", 4096};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
