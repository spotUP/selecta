/* bbmp_mxm: the probe and the static hook facts, shared by the full plugin (adapter.c) and, on the Amiga, by the manifest
 * unit the registry links (I1503A-C17, the bbmp_ptk pattern). Built with SEL_PLUGIN_MANIFEST this file is the whole registry
 * side; the replayer (adapter.c, engine, libopenmpt) is the LoadSeg module Players/sel_bbmp_mxm. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static int ext_ci(const char* name, const char* ext) {
    size_t nl = name != NULL ? strlen(name) : 0u, el = strlen(ext), i;
    if (nl <= el + 1u || name[nl - el - 1u] != '.') {
        return 0;
    }
    for (i = 0; i < el; i++) {
        if ((name[nl - el + i] | 0x20) != ext[i]) {
            return 0;
        }
    }
    return 1;
}

/* Cubic Tiny XM: "MXM\0" and the fixed 1872-byte part. */
static int bbmxm_probe(const uint8_t* data, size_t size, const char* name) {
    if (ext_ci(name, "mxm") && size >= 1872u && memcmp(data, "MXM\0", 4) == 0) {
        return SEL_PROBE_YES;
    }
    return SEL_PROBE_NO;
}

void bbmxm_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmxm_static_hooks(sel_tag* t) {
    bbmxm_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "bbmp_mxm");
    bbmxm_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    bbmxm_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmxm_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "mxm");
    bbmxm_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(bbmxm_probe));
    bbmxm_set_tag(&t[5], SEL_RP_PRIORITY, 10);
    return 6u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[7];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmxm_set_tag(&g_hooks[bbmxm_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmxm_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmxm_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_mxm");
    bbmxm_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmxm_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmxm_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_mxm");
    bbmxm_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
