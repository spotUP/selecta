/* Pro Tracker 3: the probe and the static hook facts, shared by the full plugin (adapter.c) and, on the Amiga, by the
 * manifest unit the registry links (the arkos pattern). The player is the LoadSeg module Players/sel_pt3. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

int pt3_probe(const uint8_t* data, size_t size, const char* name) {
    size_t n = name ? strlen(name) : 0u;
    int ext = n > 4u && name[n - 4u] == '.' && (name[n - 3u] | 32) == 'p' && (name[n - 2u] | 32) == 't' &&
              name[n - 1u] == '3';
    if (size >= 17u && (memcmp(data, "ProTracker 3.", 13) == 0 || memcmp(data, "Vortex Tracker II", 17) == 0)) {
        return ext ? SEL_PROBE_YES : SEL_PROBE_UNSURE;
    }
    return SEL_PROBE_NO;
}

void pt3_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t pt3_static_hooks(sel_tag* t) {
    pt3_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "pt3");
    pt3_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    pt3_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    pt3_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "pt3");
    pt3_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(pt3_probe));
    /* shortcut: not measured yet (state ~2 KB plus a copy of the module); measure with tools/player_ram.py on Amiga. */
    pt3_set_tag(&t[5], SEL_RP_MEMORY, 131072);
    pt3_set_tag(&t[6], SEL_RP_NEEDS_FLOAT, 1); /* Ayumi runs in double */
    return 7u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[8];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    pt3_set_tag(&g_hooks[pt3_static_hooks(g_hooks)], SEL_TAG_END, 0);
    pt3_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    pt3_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "pt3");
    pt3_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    pt3_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    pt3_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_pt3");
    pt3_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
