/* bbmp_skale: the probe and the static hook facts, shared by the full plugin (adapter.c) and, on the Amiga, by the manifest
 * unit the registry links (I1503A-C17, the bbmp_ptk pattern). Built with SEL_PLUGIN_MANIFEST this file is the whole registry
 * side; the replayer (adapter.c, engine, libopenmpt) is the LoadSeg module Players/sel_bbmp_skale. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static int ext_is_skm(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 5u && name[nl - 4u] == '.' && (name[nl - 3u] | 0x20) == 's' && (name[nl - 2u] | 0x20) == 'k' &&
           (name[nl - 1u] | 0x20) == 'm';
}

/* The file is a row of chunks (id, tag, length); the first has tag 0xFFFE and holds "ALIM3". */
static int bbskale_probe(const uint8_t* data, size_t size, const char* name) {
    if (!ext_is_skm(name) || size < 17u || data[2] != 0xFEu || data[3] != 0xFFu || data[4] != 9u || data[5] != 0u ||
        data[6] != 0u || data[7] != 0u || memcmp(data + 8, "ALIM3", 5) != 0) {
        return SEL_PROBE_NO;
    }
    return SEL_PROBE_YES;
}

void bbskale_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbskale_static_hooks(sel_tag* t) {
    bbskale_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "bbmp_skale");
    bbskale_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    bbskale_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbskale_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "skm");
    bbskale_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(bbskale_probe));
    bbskale_set_tag(&t[5], SEL_RP_PRIORITY, 20);
    return 6u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[7];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbskale_set_tag(&g_hooks[bbskale_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbskale_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbskale_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_skale");
    bbskale_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbskale_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbskale_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_skale");
    bbskale_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
