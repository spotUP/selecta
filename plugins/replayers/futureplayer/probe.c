/* futureplayer: probe and static hook facts, also the Amiga manifest unit the registry links (kplayer pattern, I427e4).
 * Probe basis: nuade signatures.c row: HUNK_HEADER $3F3 at 0, HUNK_CODE $3E9 at 24, code "moveq #-1,d0; rts" at 32, "F.PLAYER" at 36.
 * The Hippo native player outranks nuade (priority 10). */
#include "probe.h"
#include "../hippo_native/hn_probe.h"
#include <selecta/replayer.h>

int hn_futureplayer_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    return hn_magic_at(data, size, 2, "\x03\xF3") && hn_magic_at(data, size, 26, "\x03\xE9") &&
           hn_magic_at(data, size, 32, "\x70\xFF\x4E\x75" "F.PLAYER") ? SEL_PROBE_YES : SEL_PROBE_NO;
}

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t hn_futureplayer_static_hooks(sel_tag* t) {
    set(&t[0], SEL_RP_NAME, (uintptr_t) "futureplayer");
    set(&t[1], SEL_RP_VERSION, 0x00010000);
    set(&t[2], SEL_RP_KIND, SEL_RP_KIND_HW);
    set(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "fp");
    set(&t[4], SEL_RP_PROBE, SEL_TAG_FN(hn_futureplayer_probe));
    set(&t[5], SEL_RP_MIN_CPU, 68000);
    set(&t[6], SEL_RP_PRIORITY, 10);
    set(&t[7], SEL_RP_MEMORY, 131072); /* UNMEASURED guess: no build or rig run yet (I1503H) */
    return 8u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[hn_futureplayer_static_hooks(g_hooks)], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "futureplayer");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_futureplayer");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
