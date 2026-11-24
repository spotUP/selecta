/* sonicarranger signature probe (self-contained, runs in the core). Magic from Check2 in the Hippo source (the raw $4EFA
 * player-prefixed form is not probed; no build or run in I1503H). Built with SEL_PLUGIN_MANIFEST this file is the registry side. */
#include "probe.h"

#include <string.h>

int hp_sonicarranger_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return (data != NULL && (size > 12 && memcmp(data, "SOARV1.0STBL", 12) == 0)) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* UNMEASURED memory: 65536 placeholder, to be replaced by the I1313 allocation-site measurement. */
const hp_player hp_sonicarranger_player = {"sonicarranger", "sel_sonicarranger", "sa,sa-p,sonic", 65536u, hp_sonicarranger_probe, HP_ARG_SIZE, {HP_ARG_MODULE, HP_ARG_VOLUME, HP_ARG_SONGEND, HP_ARG_POSITION, 0, 0}, 0, 4, 8, 0, HP_F_CIA, {0, 0, 0, 0}}; /* a0..a3,d0 as init in "Sonic Arranger_v1.asm"; init returns d0=0 ok, d2=CIA timer value, d1=length; it AllocMems its own 826 bytes chip RAM */

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];
const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = hp_static_hooks(&hp_sonicarranger_player, g_hooks);
    g_hooks[n].tag = SEL_TAG_END;
    g_hooks[n].value = 0;
    g_desc[0].tag = SEL_PLUGIN_KIND; g_desc[0].value = SEL_PLUGIN_KIND_REPLAYER;
    g_desc[1].tag = SEL_PLUGIN_ID; g_desc[1].value = (uintptr_t)"sonicarranger";
    g_desc[2].tag = SEL_PLUGIN_VERSION; g_desc[2].value = 1;
    g_desc[3].tag = SEL_PLUGIN_TAGS; g_desc[3].value = (uintptr_t)g_hooks;
    g_desc[4].tag = SEL_PLUGIN_MODULE; g_desc[4].value = (uintptr_t)"sel_sonicarranger";
    g_desc[5].tag = SEL_TAG_END; g_desc[5].value = 0;
    return g_desc;
}
#endif
