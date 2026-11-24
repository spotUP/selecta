/* sidmon signature probe (self-contained, runs in the core). Magic UNVERIFIED against the Hippo source (written from
 * format knowledge, no build or run in I1503H). Built with SEL_PLUGIN_MANIFEST this file is the registry side. */
#include "probe.h"

#include <string.h>

/* puu016.s:47822-47829 id_sidmon2 searches the whole module for the string */
static int has_sig(const uint8_t* d, size_t n) {
    size_t i;
    for (i = 0; i + 28 <= n; i++)
        if (d[i] == 'S' && memcmp(d + i, "SIDMON II - THE MIDI VERSION", 28) == 0) return 1;
    return 0;
}

int hp_sidmon_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return (data != NULL && (size > 90 && has_sig(data, size))) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* UNMEASURED memory: 65536 placeholder, to be replaced by the I1313 allocation-site measurement. */
const hp_player hp_sidmon_player = {"sidmon", "sel_sidmon", "sd2,sid2", 65536u, hp_sidmon_probe, HP_ARG_NONE, {HP_ARG_MODULE,HP_ARG_VOLUME,HP_ARG_DMAWAIT,HP_ARG_SCOPE,HP_ARG_SONGEND,HP_ARG_NONE}, 0, 4, HP_NO_ENTRY, 1};

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];
const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = hp_static_hooks(&hp_sidmon_player, g_hooks);
    g_hooks[n].tag = SEL_TAG_END;
    g_hooks[n].value = 0;
    g_desc[0].tag = SEL_PLUGIN_KIND; g_desc[0].value = SEL_PLUGIN_KIND_REPLAYER;
    g_desc[1].tag = SEL_PLUGIN_ID; g_desc[1].value = (uintptr_t)"sidmon";
    g_desc[2].tag = SEL_PLUGIN_VERSION; g_desc[2].value = 1;
    g_desc[3].tag = SEL_PLUGIN_TAGS; g_desc[3].value = (uintptr_t)g_hooks;
    g_desc[4].tag = SEL_PLUGIN_MODULE; g_desc[4].value = (uintptr_t)"sel_sidmon";
    g_desc[5].tag = SEL_TAG_END; g_desc[5].value = 0;
    return g_desc;
}
#endif
