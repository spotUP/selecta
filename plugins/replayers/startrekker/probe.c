/* startrekker: probe and static hook facts, also the Amiga manifest unit the registry links (kplayer pattern, I427e4).
 * Probe basis: FLT4 at 1080 (Startrekker 4-channel header; the .nt companion is read at open, not here). Priority 9 stays below kplayer (10), which also answers YES for FLT4: both YES, the higher priority wins (sel_replayer_outranks), so FLT4 goes to kplayer first (Johan 2026-11-24, I1503H-C9-PRIO). shortcut: the probe cannot see the .nt companion, so FLT4 songs with AM instruments also go to kplayer; upgrade by probing for the .nt file if AM songs need this player. */
#include "probe.h"
#include "../hippo_native/hn_probe.h"
#include <selecta/replayer.h>

int hn_startrekker_probe(const uint8_t* data, size_t size, const char* name) {
    const uint8_t* d = data;
    size_t n = size;
    (void)d; (void)n; (void)name;
    return hn_magic_at(d, n, 1080, "FLT4") ? SEL_PROBE_YES : SEL_PROBE_NO;
}

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t hn_startrekker_static_hooks(sel_tag* t) {
    set(&t[0], SEL_RP_NAME, (uintptr_t) "startrekker");
    set(&t[1], SEL_RP_VERSION, 0x00010000);
    set(&t[2], SEL_RP_KIND, SEL_RP_KIND_HW);
    set(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "flt4");
    set(&t[4], SEL_RP_PROBE, SEL_TAG_FN(hn_startrekker_probe));
    set(&t[5], SEL_RP_MIN_CPU, 68000);
    set(&t[6], SEL_RP_PRIORITY, 9);
    set(&t[7], SEL_RP_MEMORY, 131072); /* UNMEASURED guess: no build or rig run yet (I1503H) */
    set(&t[8], SEL_RP_COMPANIONS, (uintptr_t) "*.mod>*.nt;*.flt4>*.nt;mod.*>nt.*"); /* name.mod + name.nt (also name.mod.nt via the extension-kept form is tried at open, not fetched) */
    return 9u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[hn_startrekker_static_hooks(g_hooks)], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "startrekker");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_startrekker");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
