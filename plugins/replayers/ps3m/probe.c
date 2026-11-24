/* ps3m: probe and static hook facts, also the Amiga manifest unit the registry links (kplayer pattern, I427e4).
 * Probe basis: standard container magics (SCRM at 44, "Extended Module:" at 0, IMPM at 0, MTM at 0, 4-char MOD tag at 1080, UNVERIFIED
 * against PS3M's own accepted set; MOD-family tags kept to the common ones). The Hippo native player outranks nuade (priority 10). */
#include "probe.h"
#include "../hippo_native/hn_probe.h"
#include <selecta/replayer.h>

int hn_ps3m_probe(const uint8_t* data, size_t size, const char* name) {
    static const char* const mod_tags[] = {"M.K.", "M!K!", "FLT4", "FLT8", "4CHN", "6CHN", "8CHN", "CD81", "OCTA"};
    unsigned i;
    (void)name;
    if (hn_magic_at(data, size, 44, "SCRM") || hn_magic_at(data, size, 0, "Extended Module:") ||
        hn_magic_at(data, size, 0, "IMPM") || hn_magic_at(data, size, 0, "MTM")) {
        return SEL_PROBE_YES;
    }
    for (i = 0; i < sizeof mod_tags / sizeof mod_tags[0]; i++) {
        if (hn_magic_at(data, size, 1080, mod_tags[i])) {
            return SEL_PROBE_YES;
        }
    }
    return SEL_PROBE_NO;
}

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t hn_ps3m_static_hooks(sel_tag* t) {
    set(&t[0], SEL_RP_NAME, (uintptr_t) "ps3m");
    set(&t[1], SEL_RP_VERSION, 0x00010000);
    set(&t[2], SEL_RP_KIND, SEL_RP_KIND_HW);
    set(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "s3m,mod,xm,it,mtm");
    set(&t[4], SEL_RP_PROBE, SEL_TAG_FN(hn_ps3m_probe));
    set(&t[5], SEL_RP_MIN_CPU, 68020);
    set(&t[6], SEL_RP_PRIORITY, 10);
    set(&t[7], SEL_RP_MEMORY, 524288); /* UNMEASURED guess: no build or rig run yet (I1503H) */
    set(&t[8], SEL_RP_NEEDS_AHI, 0);
    return 9u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[10];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[hn_ps3m_static_hooks(g_hooks)], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "ps3m");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_ps3m");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
