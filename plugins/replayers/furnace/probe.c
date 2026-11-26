/* Furnace probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry links
 * (I427e, I1503A): probing runs from here, the replayer (adapter.c, shim.cpp, the Furnace engine) is the LoadSeg module
 * Players/sel_furnace, loaded on the first open. Furnace/DefleMask files are zlib-compressed on disk, so the plugin claims by
 * extension (UNSURE), says YES only for an uncompressed image with a known magic, and the open decides. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static int has_magic(const uint8_t* data, size_t size) {
    static const char* const magics[] = {"-Furnace module-", ".DelekDefleMask.", "FamiTracker Module", "TFMfmtV2"};
    size_t i;
    for (i = 0; i < sizeof magics / sizeof magics[0]; i++) {
        size_t n = strlen(magics[i]);
        if (size >= n && memcmp(data, magics[i], n) == 0) {
            return 1;
        }
    }
    return 0;
}

static int furnace_probe(const uint8_t* data, size_t size, const char* name) {
    const char* dot = name != NULL ? strrchr(name, '.') : NULL;
    char ext[8];
    size_t n, i;
    const char* p;
    if (data != NULL && has_magic(data, size)) {
        return SEL_PROBE_YES;
    }
    if (dot == NULL || size < 21u || strlen(dot + 1) >= sizeof ext || dot[1] == '\0') {
        return SEL_PROBE_NO;
    }
    for (n = 0; dot[1 + n] != '\0'; n++) {
        ext[n] = (char)((dot[1 + n] >= 'A' && dot[1 + n] <= 'Z') ? dot[1 + n] + 32 : dot[1 + n]);
    }
    ext[n] = '\0';
    for (p = FU_EXTENSIONS; *p != '\0';) {
        for (i = 0; p[i] != ',' && p[i] != '\0'; i++) {
        }
        if (i == n && memcmp(p, ext, n) == 0) {
            return SEL_PROBE_UNSURE;
        }
        p += i + (p[i] == ',' ? 1u : 0u);
    }
    return SEL_PROBE_NO;
}

void furnace_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t furnace_static_hooks(sel_tag* t) {
    furnace_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "furnace");
    furnace_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    furnace_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    furnace_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) FU_EXTENSIONS);
    furnace_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(furnace_probe));
    furnace_set_tag(&t[5], SEL_RP_PRIORITY, 0);
    furnace_set_tag(&t[6], SEL_RP_FORMATS, (uintptr_t) FU_EXTENSIONS);
    furnace_set_tag(&t[7], SEL_RP_NEEDS_FLOAT, 1); /* the engine mixes in float: hidden on a machine without an FPU */
    /* UNVERIFIED guess, 8 MB: the engine's per-chip state, sample memory and a song image (a .fur is routinely 100 KB to 2 MB
     * unpacked); measure with tools/player_ram.py on a rig and replace. */
    furnace_set_tag(&t[8], SEL_RP_MEMORY, 8u * 1024u * 1024u);
    return 9u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    furnace_set_tag(&g_hooks[furnace_static_hooks(g_hooks)], SEL_TAG_END, 0);
    furnace_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    furnace_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "furnace");
    furnace_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    furnace_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    furnace_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_furnace");
    furnace_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
