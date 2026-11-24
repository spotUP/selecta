/* dbm0 adapter (I1503H-C5): third_party/dbm0/DBM0player_v2.16.s via dbm0_shim.s. Init roles from the source header (line 41-48) and ini
 * (line 69-90): d0 AHI rate, d1 module length (shim moves it to d4), d3 AHI mode id (0 = default; GUESS), a0 module, a2 volume word,
 * a3 song end word; a1 (Hippo's DigiBooster routines) and d2 (stereo level) are not read by ini. Entries 0 init, 4 end, 8 stop/continue
 * toggle (stop_off and cont_off both 8, source eor.b #1,setpause). Self-driven via AHI, no play entry. Voices 8 and tempo: UNVERIFIED. */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_dbm0_code[];
extern const uint32_t sel_hn_dbm0_size;

static const hn_desc g_hn = {"dbm0", "dbm,dbm0", sel_hn_dbm0_code, &sel_hn_dbm0_size,
                             0, HN_NONE, 4, 8, "RL-DM-VS--", 8, 68020,
                             131072, hn_dbm0_probe, 0, 8};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    return hn_entry(&g_hn, host_api);
}
