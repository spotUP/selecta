/* xmp probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern).
 * The probe is engine-free: the manifest unit lives in the core, which does not link libxmp, so it cannot call
 * xmp_test_module_from_memory. It repeats the header tests of the libxmp loaders this plugin claims (med2/3/4, liq, mgt, arch,
 * coco; the *_test functions in third_party/libxmp/src/loaders) on the first bytes. rp_open still runs the real loader and rejects. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t le32(const uint8_t* p) { return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0]; }

/* coco_test: channel byte, CR inside the 20 byte title, instrument count, offset sanity, then each 20 byte instrument record. */
static int is_coconizer(const uint8_t* d, size_t n) {
    uint32_t i, ins;
    if (n < 31u || (d[0] != 0x84u && d[0] != 0x88u)) {
        return 0;
    }
    for (i = 1u; i <= 20u && d[i] != 0x0du; i++) {
    }
    if (i > 20u) {
        return 0;
    }
    ins = d[21];
    if (ins == 0u || ins > 100u || le32(d + 23) < 64u || le32(d + 23) > 0x100000u || le32(d + 27) < 64u || le32(d + 27) > 0x100000u ||
        n < 31u + ins * 20u) {
        return 0;
    }
    for (i = 0u; i < ins; i++) {
        const uint8_t* e = d + 31u + i * 20u;
        if (le32(e) < 64u || le32(e) > 0x100000u || le32(e + 8) > 0xffu || (le32(e + 4) | le32(e + 12) | le32(e + 16)) >= 0x80000000u) {
            return 0;
        }
    }
    return 1;
}

int xmp_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (size < 8u || size > 0x7fffffffu) {
        return SEL_PROBE_NO;
    }
    if (memcmp(data, "MED", 3) == 0 && data[3] >= 2u && data[3] <= 4u) { /* MED2, MED3, MED4 */
        return SEL_PROBE_YES;
    }
    if (size >= 14u && memcmp(data, "Liquid Module:", 14) == 0) {
        return SEL_PROBE_YES;
    }
    if (size >= 32u && data[0] == 0x00 && memcmp(data + 1, "MGT", 3) == 0 && be32(data + 5) == 0xbd4d4353u) { /* 00 MGT, flag, BD MCS */
        return SEL_PROBE_YES;
    }
    if (memcmp(data, "MUSX", 4) == 0) { /* Archimedes Tracker */
        return SEL_PROBE_YES;
    }
    if (is_coconizer(data, size)) {
        return SEL_PROBE_YES;
    }
    /* Fuchs Tracker is ProWizard packed: libxmp reports the generic type, the open decides. Signature "SONG" at 192 (test_fuchs). */
    if (size >= 196u && be32(data + 192) == 0x534f4e47u) {
        return SEL_PROBE_UNSURE;
    }
    return SEL_PROBE_NO;
}

void xmp_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t xmp_static_hooks(sel_tag* t) {
    size_t k = 0u;
    xmp_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "xmp");
    xmp_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    xmp_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    xmp_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) XMP_EXTENSIONS);
    xmp_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(xmp_probe));
    xmp_set_tag(&t[k++], SEL_RP_FORMATS, (uintptr_t) XMP_EXTENSIONS);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. libxmp mixer uses float/double. */
    xmp_set_tag(&t[k++], SEL_RP_MEMORY, 4194304);
    xmp_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    xmp_set_tag(&g_hooks[xmp_static_hooks(g_hooks)], SEL_TAG_END, 0);
    xmp_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    xmp_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "xmp");
    xmp_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    xmp_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    xmp_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_xmp");
    xmp_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
