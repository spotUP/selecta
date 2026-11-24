/* 98fmplayer probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern).
 * Engine-free: the manifest unit lives in the core, which does not link fmdriver, so fmp_load and pmd_load are not callable.
 * The header tests are repeated from third_party/98fmplayer/fmdriver: fmp_load (offset word plus the "FMC" marker; the rest of
 * its header checks stay in rp_open) and pmd_data_init (flag byte, tone pointer, the 11 part pointers). PMD has no magic, so
 * the extension is part of the test, as in the original probe. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

#define FMP98_PMD_PARTS 11u /* PMD_PART_FM_1 .. PMD_PART_RHYTHM */

int fmp98_ext_is(const char* name, const char* ext) {
    const char* dot;
    size_t i;
    if (name == NULL || (dot = strrchr(name, '.')) == NULL) {
        return 0;
    }
    for (i = 0; ext[i] != '\0'; i++) {
        char c = dot[1 + i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c + ('a' - 'A'));
        }
        if (c != ext[i]) {
            return 0;
        }
    }
    return dot[1 + i] == '\0';
}

int fmp98_name_is_fmp(const char* name) {
    return fmp98_ext_is(name, "ovi") || fmp98_ext_is(name, "opi") || fmp98_ext_is(name, "ozi");
}

int fmp98_name_is_pmd(const char* name) {
    return fmp98_ext_is(name, "m") || fmp98_ext_is(name, "m2") || fmp98_ext_is(name, "mz");
}

static uint32_t le16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }

static int looks_fmp(const uint8_t* d, size_t n) {
    uint32_t off = le16(d);
    return off + 4u <= n && d[off] == 'F' && d[off + 1u] == 'M' && d[off + 2u] == 'C';
}

/* pmd_load / pmd_data_init: data[0] is the OPM flag, the song starts at data + 1. */
static int looks_pmd(const uint8_t* d, size_t n) {
    const uint8_t* s = d + 1;
    size_t len = n - 1u;
    uint32_t i;
    if (d[0] > 1u || len < 0x18u) {
        return 0;
    }
    if (s[0] != 0x18u && len < 0x18u + 2u) {
        return 0;
    }
    for (i = 0u; i < FMP98_PMD_PARTS; i++) {
        if (len < le16(s + i * 2u) + 1u) {
            return 0;
        }
    }
    return 1;
}

int fmp98_probe(const uint8_t* data, size_t size, const char* name) {
    int fmp_name = fmp98_name_is_fmp(name);
    if (!fmp_name && !fmp98_name_is_pmd(name)) {
        return SEL_PROBE_NO; /* PMD has no magic: the extension is part of the test */
    }
    if (size < 16u || size > 0xFFFFu) { /* load_driver limits */
        return SEL_PROBE_NO;
    }
    return (looks_fmp(data, size) || looks_pmd(data, size)) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void fmp98_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t fmp98_static_hooks(sel_tag* t) {
    size_t k = 0u;
    fmp98_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "98fmplayer");
    fmp98_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    fmp98_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    fmp98_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "m,m2,mz,ovi,opi,ozi");
    fmp98_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(fmp98_probe));
    fmp98_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. adapter state holds a 64 KiB ADPCM RAM. */
    fmp98_set_tag(&t[k++], SEL_RP_MEMORY, 1048576);
    fmp98_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    fmp98_set_tag(&g_hooks[fmp98_static_hooks(g_hooks)], SEL_TAG_END, 0);
    fmp98_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    fmp98_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "98fmplayer");
    fmp98_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    fmp98_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    fmp98_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_fmp98");
    fmp98_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
