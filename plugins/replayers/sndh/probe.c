/* sndh probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

int sndh_has_ext(const char* name, const char* ext) {
    size_t n, e = strlen(ext);
    if (name == NULL) {
        return 0;
    }
    n = strlen(name);
    if (n < e + 1u || name[n - e - 1u] != '.') {
        return 0;
    }
    for (n -= e; *ext != '\0'; ext++, n++) {
        char c = name[n];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != *ext) {
            return 0;
        }
    }
    return 1;
}

int sndh_probe(const uint8_t* data, size_t size, const char* name) {
    size_t i;
    if (size < 16u) {
        return SEL_PROBE_NO;
    }
    if (memcmp(data, "SC68 Music-file", 15) == 0) {
        return SEL_PROBE_YES;
    }
    if (memcmp(data, "ICE!", 4) == 0) {
        return sndh_has_ext(name, "sndh") || sndh_has_ext(name, "sc68") ? SEL_PROBE_YES : SEL_PROBE_NO;
    }
    for (i = 0; i + 4u <= size && i < 64u; i++) {
        if (memcmp(data + i, "SNDH", 4) == 0) {
            return SEL_PROBE_YES;
        }
    }
    return SEL_PROBE_NO;
}

void sndh_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t sndh_static_hooks(sel_tag* t) {
    size_t k = 0u;
    sndh_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "sc68");
    sndh_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    sndh_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    sndh_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "sndh,sc68");
    sndh_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(sndh_probe));
    sndh_set_tag(&t[k++], SEL_RP_PRIORITY, 0);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    sndh_set_tag(&t[k++], SEL_RP_MEMORY, 6291456);
    sndh_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    sndh_set_tag(&g_hooks[sndh_static_hooks(g_hooks)], SEL_TAG_END, 0);
    sndh_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    sndh_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "sc68");
    sndh_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    sndh_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    sndh_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_sndh");
    sndh_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
