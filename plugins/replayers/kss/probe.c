/* libkss probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern).
 * Engine-free: the manifest unit lives in the core, which does not link libkss, so KSS_check_type is not callable. The header
 * tests of the driver formats are repeated here from third_party/libkss/src/kss/{mgs2kss,mpk2kss,opx2kss}.c; the BGM
 * heuristic (bgm2kss.c) is long, so a .bgm with the MSX BSAVE marker is UNSURE and rp_open (KSS_bin2kss) decides. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

int kss_ext_is(const char* name, const char* ext) {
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

static int has_driver_ext(const char* name) {
    return kss_ext_is(name, "mgs") || kss_ext_is(name, "mbm") || kss_ext_is(name, "bgm") || kss_ext_is(name, "opx") ||
           kss_ext_is(name, "mpk");
}

/* KSS_isOPXdata */
static int is_opx(const uint8_t* d, size_t n) {
    uint32_t i;
    if (n < 128u + 32u) {
        return 0;
    }
    if (memcmp(d + 0x7A, " \x0D\x0A\x1A", 4) == 0) {
        if (memcmp(d + 0x35, "\x0D\x0A", 2) != 0 || memcmp(d + 0x6C, "\x0D\x0A", 2) != 0) {
            return 0;
        }
    } else if (memcmp(d + 0x7A, "    ", 4) != 0) {
        return 0;
    }
    if (d[0] != 4u) {
        for (i = 0u; i < 0x35u; i++) {
            if (d[i] < 0x20u) {
                return 0;
            }
        }
    }
    if (d[0x86] > 1u) {
        return 0;
    }
    for (i = 0u; i < 12u; i++) {
        if ((uint32_t)(d[0x87 + i * 2u] | (d[0x88 + i * 2u] << 8)) >= 0x4000u) {
            return 0;
        }
    }
    return 1;
}

int kss_probe(const uint8_t* data, size_t size, const char* name) {
    if (size < 4u) {
        return SEL_PROBE_NO;
    }
    /* KSS magic is certain. The driver formats are recognised by heuristics (and .mbm by name only), so those also
     * need their extension: a stray file must not become a "song". */
    if (memcmp(data, "KSCC", 4) == 0 || memcmp(data, "KSSX", 4) == 0) {
        return SEL_PROBE_YES;
    }
    if (!has_driver_ext(name)) {
        return SEL_PROBE_NO;
    }
    if ((size > 32u && memcmp(data, "MGS", 3) == 0) || (size >= 6u && memcmp(data, "MPK", 3) == 0) || is_opx(data, size)) {
        return SEL_PROBE_YES;
    }
    if (kss_ext_is(name, "mbm")) { /* MoonBlaster: recognised by name only */
        return SEL_PROBE_YES;
    }
    /* MuSICA BGM: MSX BSAVE header byte 0xFE, 7 byte header + loop byte + 17 channel pointers, at most 64 KiB of data. */
    if (data[0] == 0xFEu && size >= 7u + 1u + 17u * 2u && size <= 7u + 65535u) {
        return SEL_PROBE_UNSURE;
    }
    return SEL_PROBE_NO;
}

void kss_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t kss_static_hooks(sel_tag* t) {
    size_t k = 0u;
    kss_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "libkss");
    kss_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    kss_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    kss_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "kss,mgs,mbm,bgm,opx,mpk");
    kss_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(kss_probe));
    kss_set_tag(&t[k++], SEL_RP_PRIORITY, 10); /* above gme (0), which also claims .kss */
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    kss_set_tag(&t[k++], SEL_RP_MEMORY, 2097152);
    kss_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    kss_set_tag(&g_hooks[kss_static_hooks(g_hooks)], SEL_TAG_END, 0);
    kss_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    kss_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "libkss");
    kss_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    kss_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    kss_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_kss");
    kss_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
