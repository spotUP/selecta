/* bbmp_kdm probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static int ext_is_kdm(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 5u && name[nl - 4u] == '.' && (name[nl - 3u] | 0x20) == 'k' && (name[nl - 2u] | 0x20) == 'd' &&
           (name[nl - 1u] | 0x20) == 'm';
}

static uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Header: 0, note count m (1..8192), track count t (1..256); the size is exactly 12 + 4t + 11m (or 10m for the older form). */
int bbmp_kdm_probe(const uint8_t* data, size_t size, const char* name) {
    uint32_t m, t;
    if (!ext_is_kdm(name) || size < 12u || le32(data) != 0u) {
        return SEL_PROBE_NO;
    }
    m = le32(data + 4);
    t = le32(data + 8);
    if (m < 1u || m > 8192u || t < 1u || t > 256u) {
        return SEL_PROBE_NO;
    }
    return size == 12u + 4u * t + 11u * m || size == 12u + 4u * t + 10u * m ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void bbmp_kdm_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_kdm_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_kdm_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_kdm");
    bbmp_kdm_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_kdm_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_kdm_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "kdm");
    bbmp_kdm_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_kdm_probe));
    bbmp_kdm_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_kdm_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_kdm_set_tag(&t[k++], SEL_RP_COMPANIONS, (uintptr_t) "*.kdm>waves.kwv");
    bbmp_kdm_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_kdm_set_tag(&g_hooks[bbmp_kdm_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_kdm_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_kdm_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_kdm");
    bbmp_kdm_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_kdm_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_kdm_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_kdm");
    bbmp_kdm_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
