/* sawteeth probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

int sawteeth_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (size < 6u) {
        return SEL_PROBE_NO;
    }
    if (memcmp(data, "SWTD", 4) == 0 || memcmp(data, "SWTT", 4) == 0) {
        return SEL_PROBE_YES;
    }
    return SEL_PROBE_NO;
}

void sawteeth_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t sawteeth_static_hooks(sel_tag* t) {
    size_t k = 0u;
    sawteeth_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "sawteeth");
    sawteeth_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    sawteeth_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    sawteeth_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "st");
    sawteeth_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(sawteeth_probe));
    sawteeth_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    sawteeth_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    sawteeth_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    sawteeth_set_tag(&g_hooks[sawteeth_static_hooks(g_hooks)], SEL_TAG_END, 0);
    sawteeth_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    sawteeth_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "sawteeth");
    sawteeth_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    sawteeth_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    sawteeth_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_sawteeth");
    sawteeth_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
