/* bbmp_buzzic probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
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

static uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Buzzic 1: exactly 44712 (1.0) or 45224 (1.1) bytes, the song length (1..128) at 128*148 / 128*152. Buzzic 2: "buz2", version 2. */
int bbmp_buzzic_probe(const uint8_t* data, size_t size, const char* name) {
    if (ext_ci(name, "buz") && (size == 44712u || size == 45224u)) {
        uint32_t n = le32(data + 128u * (size == 44712u ? 148u : 152u));
        return n >= 1u && n <= 128u ? SEL_PROBE_YES : SEL_PROBE_NO;
    }
    if (ext_ci(name, "buz2") && size >= 156u && memcmp(data, "buz2", 4) == 0 && data[4] == 2 && data[5] == 0) {
        return SEL_PROBE_YES;
    }
    return SEL_PROBE_NO;
}

void bbmp_buzzic_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_buzzic_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_buzzic");
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "buz,buz2");
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_buzzic_probe));
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_buzzic_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_buzzic_set_tag(&g_hooks[bbmp_buzzic_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_buzzic_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_buzzic_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_buzzic");
    bbmp_buzzic_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_buzzic_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_buzzic_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_buzzic");
    bbmp_buzzic_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
