/* tfmx7c signature probe (self-contained, runs in the core): the Hippo id_ routine ported in hippo_common/tfmx_id.h. Built
 * with SEL_PLUGIN_MANIFEST this file is the registry side. UNVERIFIED on real modules (no build or run in I1503H). */
#include "probe.h"
#include "tfmx_id.h"

int hp_tfmx7c_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return hp_tfmx_kind(data, size) == HP_TFMX_7V ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* UNMEASURED memory: 65536 placeholder, to be replaced by the I1313 allocation-site measurement. */
const hp_player hp_tfmx7c_player = {"tfmx7c", "sel_tfmx7c", "mdat,tfmx7,tfx", 65536u, hp_tfmx7c_probe, HP_ARG_MODULE, {HP_ARG_SONGEND, HP_ARG_SCOPE, 0, 0, 0, 0}, 0, HP_NO_ENTRY, 4, 0, HP_F_NOERR | HP_F_COMPANION | HP_F_SELF, {HP_ARG_SAMPLES, HP_ARG_RATE, HP_ARG_SONG, HP_ARG_BUFFER}}; /* d0..d4,a0,a1 from init in tfmx7c.s; no status return; self-driven through SetIntVector, mixes into the d4 buffer (HP_F_SELF allocates it); rate 20 = the replayer test value, UNVERIFIED against Hippo's setting */

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];
const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = hp_static_hooks(&hp_tfmx7c_player, g_hooks);
    g_hooks[n].tag = SEL_TAG_END;
    g_hooks[n].value = 0;
    g_desc[0].tag = SEL_PLUGIN_KIND; g_desc[0].value = SEL_PLUGIN_KIND_REPLAYER;
    g_desc[1].tag = SEL_PLUGIN_ID; g_desc[1].value = (uintptr_t)"tfmx7c";
    g_desc[2].tag = SEL_PLUGIN_VERSION; g_desc[2].value = 1;
    g_desc[3].tag = SEL_PLUGIN_TAGS; g_desc[3].value = (uintptr_t)g_hooks;
    g_desc[4].tag = SEL_PLUGIN_MODULE; g_desc[4].value = (uintptr_t)"sel_tfmx7c";
    g_desc[5].tag = SEL_TAG_END; g_desc[5].value = 0;
    return g_desc;
}
#endif
