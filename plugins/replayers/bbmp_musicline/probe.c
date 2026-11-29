/* bbmp_musicline probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef SEL_PLUGIN_MANIFEST
/* The Amiga manifest has no engine to trial-load with: it decides on the magic, the module's open() loads the rest. */
static int mlr_probe(const uint8_t* data, uint32_t size) { return size >= 8u && memcmp(data, "MLEDMODL", 8) == 0; }
#else
int mlr_probe(const uint8_t* data, uint32_t size);
#endif

int bbmp_musicline_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (size < 64u || size > 0x10000000u) {
        return SEL_PROBE_NO;
    }
    return mlr_probe(data, (uint32_t)size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void bbmp_musicline_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_musicline_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_musicline_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_musicline");
    bbmp_musicline_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_musicline_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_musicline_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "ml");
    bbmp_musicline_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_musicline_probe));
    bbmp_musicline_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_musicline_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_musicline_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_musicline_set_tag(&g_hooks[bbmp_musicline_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_musicline_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_musicline_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_musicline");
    bbmp_musicline_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_musicline_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_musicline_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_musicline");
    bbmp_musicline_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
