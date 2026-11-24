/* bbmp_psycle probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry
 * links (I427e, I1503A): probing runs from here, the replayer (adapter.c and the Psycle engine) is the LoadSeg module
 * Players/sel_bbmp_psycle, loaded on the first open. The probe is the PSY2SONG / PSY3SONG magic. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

int bbpsy_is_psy(const uint8_t* d, size_t n) {
    return n >= 12u && (memcmp(d, "PSY3SONG", 8) == 0 || memcmp(d, "PSY2SONG", 8) == 0);
}

static int bbpsy_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return bbpsy_is_psy(data, size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void bbpsy_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbpsy_static_hooks(sel_tag* t) {
    bbpsy_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "bbmp_psycle");
    bbpsy_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    bbpsy_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbpsy_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "psy");
    bbpsy_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(bbpsy_probe));
    bbpsy_set_tag(&t[5], SEL_RP_PRIORITY, 10);
    /* UNVERIFIED guess, 16 MB: the whole song is rendered to PCM at start (stereo 16-bit) beside the engine; measure with tools/player_ram.py on a rig. */
    bbpsy_set_tag(&t[6], SEL_RP_MEMORY, 16u * 1024u * 1024u);
    return 7u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[8];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbpsy_set_tag(&g_hooks[bbpsy_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbpsy_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbpsy_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_psycle");
    bbpsy_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbpsy_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbpsy_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_psycle");
    bbpsy_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
