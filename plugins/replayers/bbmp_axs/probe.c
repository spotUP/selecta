/* bbmp_axs probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static int ext_is_axs(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 5u && name[nl - 4u] == '.' && (name[nl - 3u] | 0x20) == 'a' && (name[nl - 2u] | 0x20) == 'x' &&
           (name[nl - 1u] | 0x20) == 's';
}

int bbmp_axs_probe(const uint8_t* data, size_t size, const char* name) {
    if (!ext_is_axs(name) || size < 12u) {
        return SEL_PROBE_NO;
    }
    return memcmp(data, "FORM", 4) == 0 && memcmp(data + 8, "AXSF", 4) == 0 ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void bbmp_axs_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_axs_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_axs_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_axs");
    bbmp_axs_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_axs_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_axs_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "axs");
    bbmp_axs_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_axs_probe));
    bbmp_axs_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_axs_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_axs_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_axs_set_tag(&g_hooks[bbmp_axs_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_axs_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_axs_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_axs");
    bbmp_axs_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_axs_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_axs_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_axs");
    bbmp_axs_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
