/* mdxmini probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

int mdxmini_probe(const uint8_t* data, size_t size, const char* name) {
    size_t i, lim = size < 1024u ? size : 1024u;
    (void)name;
    /* No magic: the file starts with the title, which ends in CR LF EOF (0x0D 0x0A 0x1A). */
    for (i = 0; i + 2u < lim; i++) {
        if (data[i] == 0x0Du && data[i + 1u] == 0x0Au && data[i + 2u] == 0x1Au) {
            return SEL_PROBE_UNSURE;
        }
    }
    return SEL_PROBE_NO;
}


void mdxmini_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t mdxmini_static_hooks(sel_tag* t) {
    size_t k = 0u;
    mdxmini_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "mdxmini");
    mdxmini_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    mdxmini_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    mdxmini_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "mdx");
    mdxmini_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(mdxmini_probe));
    mdxmini_set_tag(&t[k++], SEL_RP_PRIORITY, 0);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    mdxmini_set_tag(&t[k++], SEL_RP_MEMORY, 4194304);
    mdxmini_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[12];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    mdxmini_set_tag(&g_hooks[mdxmini_static_hooks(g_hooks)], SEL_TAG_END, 0);
    mdxmini_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    mdxmini_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "mdxmini");
    mdxmini_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    mdxmini_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    mdxmini_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_mdxmini");
    mdxmini_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
