/* eupmini probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EUP_HEADER 2048u

static int ext_is_eup(const char* name) {
    const char* dot;
    if (name == NULL || (dot = strrchr(name, '.')) == NULL || strlen(dot) != 4u) {
        return 0;
    }
    return (dot[1] | 0x20) == 'e' && (dot[2] | 0x20) == 'u' && (dot[3] | 0x20) == 'p';
}

/* .eup has no magic: the extension and a header-sized file are the test. */
int eupmini_probe(const uint8_t* data, size_t size, const char* name) {
    (void)data;
    return (ext_is_eup(name) && size >= EUP_HEADER + 6u) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void eupmini_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t eupmini_static_hooks(sel_tag* t) {
    size_t k = 0u;
    eupmini_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "eupmini");
    eupmini_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    eupmini_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    eupmini_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "eup");
    eupmini_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(eupmini_probe));
    eupmini_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    eupmini_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    eupmini_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    eupmini_set_tag(&g_hooks[eupmini_static_hooks(g_hooks)], SEL_TAG_END, 0);
    eupmini_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    eupmini_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "eupmini");
    eupmini_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    eupmini_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    eupmini_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_eupmini");
    eupmini_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
