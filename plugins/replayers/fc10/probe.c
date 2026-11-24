/* fc10 signature probe (self-contained, runs in the core). Magic UNVERIFIED against the Hippo source (written from
 * format knowledge, no build or run in I1503H). Built with SEL_PLUGIN_MANIFEST this file is the registry side. */
#include "probe.h"

#include <string.h>

int hp_fc10_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return (data != NULL && (size > 4 && (memcmp(data, "SMOD", 4) == 0 || memcmp(data, "FC13", 4) == 0))) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* UNMEASURED memory: 65536 placeholder, to be replaced by the I1313 allocation-site measurement. */
const hp_player hp_fc10_player = {"fc10", "sel_fc10", "fc10,fc13,fc3,smod", 65536u, hp_fc10_probe, HP_ARG_NONE, {HP_ARG_MODULE, HP_ARG_VOLUME, HP_ARG_SONGEND, HP_ARG_SCOPE, 0, 0}, 0, 4, 8, 0, HP_F_CHIP | HP_F_NOERR, {0, 0, 0, 0}}; /* UNVERIFIED: a0..a3 and chip flag copied from FC14; fc10.s has no code_c section */

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];
const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = hp_static_hooks(&hp_fc10_player, g_hooks);
    g_hooks[n].tag = SEL_TAG_END;
    g_hooks[n].value = 0;
    g_desc[0].tag = SEL_PLUGIN_KIND; g_desc[0].value = SEL_PLUGIN_KIND_REPLAYER;
    g_desc[1].tag = SEL_PLUGIN_ID; g_desc[1].value = (uintptr_t)"fc10";
    g_desc[2].tag = SEL_PLUGIN_VERSION; g_desc[2].value = 1;
    g_desc[3].tag = SEL_PLUGIN_TAGS; g_desc[3].value = (uintptr_t)g_hooks;
    g_desc[4].tag = SEL_PLUGIN_MODULE; g_desc[4].value = (uintptr_t)"sel_fc10";
    g_desc[5].tag = SEL_TAG_END; g_desc[5].value = 0;
    return g_desc;
}
#endif
