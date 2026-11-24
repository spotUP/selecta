/* futureplayer adapter (I1503H-C10): third_party/futureplayer/future_player.s via future_shim.s. Shim entries 0 init, 4 play, 8 end.
 * Init roles: a0 module, a1 empty chip sample, a2 volume word, a3 song count/position pair. The shim builds the one-hunk seglist in the
 * module copy and applies the file's RELOC32; absolute addresses of the player itself are fixed at load from sel_hn_futureplayer_relocs.
 * Voices 4, tempo (setTempo is an rts stub), RAM and CPU: UNVERIFIED, no build or rig run. */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_futureplayer_code[];
extern const uint32_t sel_hn_futureplayer_size;
extern const uint32_t sel_hn_futureplayer_relocs[];
extern const uint32_t sel_hn_futureplayer_nrelocs;

static const hn_desc g_hn = {"futureplayer", "fp", sel_hn_futureplayer_code, &sel_hn_futureplayer_size,
                             0, 4, 8, HN_NONE, "----MNVP--", 4, 68000,
                             131072, hn_futureplayer_probe, 0, 0, 0, 0, NULL, 0, sel_hn_futureplayer_relocs, &sel_hn_futureplayer_nrelocs};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
