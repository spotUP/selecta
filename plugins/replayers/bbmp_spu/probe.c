/* bbmp_spu probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

struct spu;

static uint32_t spu_le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* 1 when the head of the file looks like an SPU log (the engine's open() checks the rest). Here, not in shim.cpp, so the
 * Amiga manifest stays self-contained. */
int spu_probe(const uint8_t* d, uint32_t n) {
    const uint32_t log = 0x80000u + 0x200u;
    uint32_t a, b;
    if (n < log + 8u + 12u) {
        return 0;
    }
    a = spu_le32(d + log);
    b = spu_le32(d + log + 4u);
    if (a == 44100u) {
        return b > 0u && (uint64_t)log + 8u + (uint64_t)b * 12u <= n;
    }
    return b <= a && a <= 4u * 3600u * 44100u;
}

int bbmp_spu_probe(const uint8_t* data, size_t size, const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    if (nl < 5u || name[nl - 4u] != '.' || (name[nl - 3u] | 0x20) != 's' || (name[nl - 2u] | 0x20) != 'p' ||
        (name[nl - 1u] | 0x20) != 'u') {
        return SEL_PROBE_NO;
    }
    return spu_probe(data, (uint32_t)size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void bbmp_spu_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_spu_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_spu_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_spu");
    bbmp_spu_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_spu_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_spu_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "spu");
    bbmp_spu_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_spu_probe));
    bbmp_spu_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_spu_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_spu_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_spu_set_tag(&g_hooks[bbmp_spu_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_spu_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_spu_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_spu");
    bbmp_spu_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_spu_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_spu_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_spu");
    bbmp_spu_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
