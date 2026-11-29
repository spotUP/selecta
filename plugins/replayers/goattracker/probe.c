/* goattracker probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef SEL_PLUGIN_MANIFEST
/* The Amiga manifest has no engine to walk the song tables with: it decides on the magic and gt_engine.cpp's size
 * bounds (4 + 3 * MAX_STR(32) + 8 .. 1 MiB); the module's open() validates the rest. */
static int gtsong_probe(const uint8_t* d, size_t n) {
    if (n < 4u + 3u * 32u + 8u || n > (size_t)1u << 20) {
        return 0;
    }
    return memcmp(d, "GTS!", 4) == 0 || memcmp(d, "GTS2", 4) == 0 || memcmp(d, "GTS3", 4) == 0 ||
           memcmp(d, "GTS4", 4) == 0 || memcmp(d, "GTS5", 4) == 0;
}
#else
int gtsong_probe(const uint8_t* data, size_t size);
#endif

int goattracker_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return gtsong_probe(data, size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void goattracker_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t goattracker_static_hooks(sel_tag* t) {
    size_t k = 0u;
    goattracker_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "goattracker");
    goattracker_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    goattracker_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    goattracker_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "sng");
    goattracker_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(goattracker_probe));
    goattracker_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    goattracker_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    goattracker_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    goattracker_set_tag(&g_hooks[goattracker_static_hooks(g_hooks)], SEL_TAG_END, 0);
    goattracker_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    goattracker_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "goattracker");
    goattracker_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    goattracker_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    goattracker_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_goattracker");
    goattracker_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
