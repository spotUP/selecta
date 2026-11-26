/* bbmp_onyx: the probe and the static hook facts, shared by the full plugin (adapter.c) and, on the Amiga, by the manifest
 * unit the registry links (I1503A-C17, the bbmp_ptk pattern). Built with SEL_PLUGIN_MANIFEST this file is the whole registry
 * side; the replayer (adapter.c, engine, libopenmpt) is the LoadSeg module Players/sel_bbmp_onyx. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static const uint8_t kMagic[16] = {'O', 'n', 'y', 'x', ' ', 'M', 'u', 's', 'i', 'c', ' ', 'F', 'i', 'l', 'e', 0x1A};

static int bbonyx_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (size < 1309u || memcmp(data, kMagic, 16) != 0) {
        return SEL_PROBE_NO;
    }
    return SEL_PROBE_YES;
}

void bbonyx_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbonyx_static_hooks(sel_tag* t) {
    bbonyx_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "bbmp_onyx");
    bbonyx_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    bbonyx_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbonyx_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "omf");
    bbonyx_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(bbonyx_probe));
    bbonyx_set_tag(&t[5], SEL_RP_PRIORITY, 10);
    return 6u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[7];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbonyx_set_tag(&g_hooks[bbonyx_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbonyx_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbonyx_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_onyx");
    bbonyx_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbonyx_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbonyx_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_onyx");
    bbonyx_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
