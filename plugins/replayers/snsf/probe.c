/* snsf probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

int snsf_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (size >= 4u && data[0] == 'P' && data[1] == 'S' && data[2] == 'F' && data[3] == SNSF_VERSION) {
        return SEL_PROBE_YES;
    }
    return SEL_PROBE_NO;
}

void snsf_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t snsf_static_hooks(sel_tag* t) {
    size_t k = 0u;
    snsf_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "snsf");
    snsf_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    snsf_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    snsf_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "snsf,minisnsf");
    snsf_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(snsf_probe));
    /* shortcut: SEL_RP_MEMORY is an estimate (up to 4 MB ROM, twice while psflib inflates, plus bsnes state and 3 libco stacks), not measured; measure with tools/player_ram.py on Amiga. */
    snsf_set_tag(&t[k++], SEL_RP_MEMORY, 16777216);
    snsf_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    snsf_set_tag(&g_hooks[snsf_static_hooks(g_hooks)], SEL_TAG_END, 0);
    snsf_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    snsf_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "snsf");
    snsf_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    snsf_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    snsf_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_snsf");
    snsf_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
