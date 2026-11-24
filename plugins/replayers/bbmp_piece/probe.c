/* bbmp_piece probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static unsigned rd16(const uint8_t* d, size_t o) {
    return (unsigned)d[o] | ((unsigned)d[o + 1] << 8);
}

static int ext_is_pmd(const char* name) {
    size_t n = name != NULL ? strlen(name) : 0u;
    return n >= 4u && name[n - 4] == '.' && (name[n - 3] | 0x20) == 'p' && (name[n - 2] | 0x20) == 'm' && (name[n - 1] | 0x20) == 'd';
}

int bbmp_piece_probe(const uint8_t* data, size_t size, const char* name) {
    unsigned np, i, hdr, tp, parts = 0;
    if (!ext_is_pmd(name) || size < 20u || size > 0xFFFFu || data[0] != 0u || data[1] < 1u || data[1] > 16u) {
        return SEL_PROBE_NO;
    }
    np = data[1];
    hdr = 2u + 2u * (np + 3u);
    if (hdr > size) {
        return SEL_PROBE_NO;
    }
    for (i = 0; i < np; i++) {
        unsigned o = rd16(data, 2u + 2u * i);
        if (o != 0u && (o < hdr || o >= size)) {
            return SEL_PROBE_NO;
        }
        parts += o != 0u;
    }
    tp = rd16(data, 2u + 2u * np + 2u);
    if (parts == 0u || tp < hdr || tp >= size || memchr(data + tp, 0, size - tp) == NULL) {
        return SEL_PROBE_NO;
    }
    return SEL_PROBE_YES;
}

void bbmp_piece_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_piece_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_piece_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_piece");
    bbmp_piece_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_piece_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_piece_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "pmd");
    bbmp_piece_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_piece_probe));
    bbmp_piece_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_piece_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_piece_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_piece_set_tag(&g_hooks[bbmp_piece_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_piece_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_piece_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_piece");
    bbmp_piece_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_piece_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_piece_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_piece");
    bbmp_piece_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
