/* bbmp_tss probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static int ext_is(const char* name, const char* a, const char* b) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    size_t i;
    if (nl < 5u || name[nl - 4u] != '.') {
        return 0;
    }
    for (i = 0; i < 3u; i++) {
        char c = (char)(name[nl - 3u + i] | 0x20);
        if (c != a[i]) {
            break;
        }
    }
    if (i == 3u) {
        return 1;
    }
    for (i = 0; i < 3u; i++) {
        if ((char)(name[nl - 3u + i] | 0x20) != b[i]) {
            return 0;
        }
    }
    return 1;
}

static int is_tsd_data(const uint8_t* d, size_t n) {
    return n > 14u && memcmp(d, "T'SoundSystem", 14) == 0;
}

/* MML text: a #TITLE directive in the first 4 KB. */
static int is_mml(const uint8_t* d, size_t n) {
    size_t i;
    size_t lim = n < 4096u ? n : 4096u;
    for (i = 0; i + 6u < lim; i++) {
        if (d[i] == '#' && (d[i + 1] | 0x20) == 't' && (d[i + 2] | 0x20) == 'i' && (d[i + 3] | 0x20) == 't' && (d[i + 4] | 0x20) == 'l' &&
            (d[i + 5] | 0x20) == 'e') {
            return 1;
        }
    }
    return 0;
}

int bbmp_tss_probe(const uint8_t* data, size_t size, const char* name) {
    if (!ext_is(name, "tss", "tsd")) {
        return SEL_PROBE_NO;
    }
    return is_tsd_data(data, size) || is_mml(data, size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void bbmp_tss_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_tss_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_tss_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_tss");
    bbmp_tss_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_tss_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_tss_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "tss,tsd");
    bbmp_tss_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_tss_probe));
    bbmp_tss_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_tss_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_tss_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_tss_set_tag(&g_hooks[bbmp_tss_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_tss_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_tss_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_tss");
    bbmp_tss_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_tss_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_tss_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_tss");
    bbmp_tss_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
