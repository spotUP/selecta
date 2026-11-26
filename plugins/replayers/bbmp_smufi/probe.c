/* bbmp_smufi probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

struct smufi;

struct smufi* smufi_open(const uint8_t* data, uint32_t size, uint32_t rate);

#define BBSMUFI_SMALLEST 64u

static int has(const uint8_t* data, size_t size, const char* needle) {
    size_t n = strlen(needle);
    size_t head = size < 4096u ? size : 4096u;
    size_t i;
    for (i = 0; i + n <= head; i++) {
        if (memcmp(data + i, needle, n) == 0) {
            return 1;
        }
    }
    return 0;
}

int bbmp_smufi_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (size < BBSMUFI_SMALLEST || !has(data, size, "<track") || !has(data, size, "rowhighliohtingminor=")) {
        return SEL_PROBE_NO;
    }
    return SEL_PROBE_YES;
}

void bbmp_smufi_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_smufi_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_smufi_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_smufi");
    bbmp_smufi_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_smufi_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_smufi_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "smufi");
    bbmp_smufi_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_smufi_probe));
    bbmp_smufi_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_smufi_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_smufi_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_smufi_set_tag(&g_hooks[bbmp_smufi_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_smufi_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_smufi_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_smufi");
    bbmp_smufi_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_smufi_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_smufi_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_smufi");
    bbmp_smufi_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
