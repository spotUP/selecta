/* pipcm: the probe and the static hook facts, shared by the full plugin (adapter.c) and, on the Amiga, by the
 * manifest unit the registry links (the minimp3 pattern, I427e4). The player itself is the LoadSeg module
 * Players/sel_pipcm, loaded on the first open. It plays the PCM a Raspberry Pi helper rendered for a song this
 * machine has no player for (I1530d, thoughts/shared/plans/2026-11-25-pi-offload.md section 2 A4). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static uint32_t get_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

int pipcm_parse(const uint8_t* d, size_t n, uint32_t* rate, uint32_t* channels) {
    uint32_t r, c;
    if (n < PIPCM_HEADER || memcmp(d, PIPCM_MAGIC, 8u) != 0) {
        return 0;
    }
    r = get_be32(d + 8);
    c = get_be32(d + 12);
    if (r == 0u || r > 192000u || (c != 1u && c != 2u)) {
        return 0;
    }
    *rate = r;
    *channels = c;
    return 1;
}

int pipcm_probe(const uint8_t* data, size_t size, const char* name) {
    uint32_t r, c;
    (void)name;
    return pipcm_parse(data, size, &r, &c) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void pipcm_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t pipcm_static_hooks(sel_tag* t) {
    pipcm_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "pipcm");
    pipcm_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    pipcm_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    pipcm_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "spcm");
    pipcm_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(pipcm_probe));
    pipcm_set_tag(&t[5], SEL_RP_MIN_CPU, 68020);
    pipcm_set_tag(&t[6], SEL_RP_STREAMING, 1);
    /* State struct plus a 4 KB read buffer; integer code only. Estimate, not measured on the rig. */
    pipcm_set_tag(&t[7], SEL_RP_MEMORY, 16384);
    return 8u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    pipcm_set_tag(&g_hooks[pipcm_static_hooks(g_hooks)], SEL_TAG_END, 0);
    pipcm_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    pipcm_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "pipcm");
    pipcm_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    pipcm_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    pipcm_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_pipcm");
    pipcm_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
