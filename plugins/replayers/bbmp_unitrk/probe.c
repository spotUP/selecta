/* bbmp_unitrk probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <mikmod.h>
#include <stdlib.h>
#include <string.h>

static int is_unitrk(const uint8_t* d, size_t n) {
    if (n >= 4u && memcmp(d, "UN0", 3) == 0 && d[3] >= '4' && d[3] <= '6') {
        return 1;
    }
    /* APUN is the later UNI of libmikmod 3.0's converter */
    return n >= 6u && memcmp(d, "APUN\01", 5) == 0;
}

static int ext_is_uni(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 4u && name[nl - 4u] == '.' && (name[nl - 3u] | 0x20) == 'u' && (name[nl - 2u] | 0x20) == 'n' &&
           (name[nl - 1u] | 0x20) == 'i';
}

int bbmp_unitrk_probe(const uint8_t* data, size_t size, const char* name) {
    if (!is_unitrk(data, size)) {
        return SEL_PROBE_NO;
    }
    return ext_is_uni(name) ? SEL_PROBE_YES : SEL_PROBE_UNSURE;
}

void bbmp_unitrk_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_unitrk_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_unitrk");
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "uni");
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_unitrk_probe));
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_unitrk_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_unitrk_set_tag(&g_hooks[bbmp_unitrk_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_unitrk_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_unitrk_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_unitrk");
    bbmp_unitrk_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_unitrk_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_unitrk_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_unitrk");
    bbmp_unitrk_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
