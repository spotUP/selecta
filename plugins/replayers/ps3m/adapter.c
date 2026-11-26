/* ps3m adapter (I1503H-C7): third_party/ps3m/Hippo_PS3M3.s via ps3m_shim.s. Shim entries (offsets 0 init, 4 end, 8 stop, 12 continue).
 * Init roles: d0 rate, d1 module length, a0 module, a1 volume word, a2 song end word, a3 position/length pair. Self-driven through
 * PS3M's own task: no play entry. Absolute addresses fixed at load from sel_hn_ps3m_relocs. Voices 32, min CPU, memory: UNVERIFIED. */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_ps3m_code[];
extern const uint32_t sel_hn_ps3m_size;
extern const uint32_t sel_hn_ps3m_relocs[];
extern const uint32_t sel_hn_ps3m_nrelocs;

static const hn_desc g_hn = {"ps3m", "s3m,mod,xm,it,mtm", sel_hn_ps3m_code, &sel_hn_ps3m_size,
                             0, HN_NONE, 4, 8, "RL--MVSP--", 32, 68020,
                             524288, hn_ps3m_probe, 0, 12, 0, 0, NULL, 0, sel_hn_ps3m_relocs, &sel_hn_ps3m_nrelocs};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
