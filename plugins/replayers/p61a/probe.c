/* p61a: probe and static hook facts, also the Amiga manifest unit the registry links (kplayer pattern, I427e4).
 * Probe basis: P6112-Play.i P61_Init: it skips an optional "P61A" tag at 0, then reads word sample offset, byte song length
 * (bit 7 is cleared by init), byte 3 = flags (bit 6 packed samples, low 5 bits sample count). The tag is optional in the
 * init, so the magic is a YES and the .p61 name only UNSURE; UNVERIFIED against a real file. Packed-sample modules need a sample
 * buffer in a2, which the shim passes as 0, so they are refused. Priority 10 outranks nuade. */
#include "probe.h"
#include "../hippo_native/hn_probe.h"
#include <selecta/replayer.h>

int hn_p61a_probe(const uint8_t* data, size_t size, const char* name) {
    if (hn_magic_at(data, size, 0, "P61A")) {
        return size >= 8u && (data[7] & 0x40u) == 0 ? SEL_PROBE_YES : SEL_PROBE_NO;
    }
    return hn_name_is(name, "p61") ? SEL_PROBE_UNSURE : SEL_PROBE_NO; /* tagless modules are accepted by P61_Init */
}

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t hn_p61a_static_hooks(sel_tag* t) {
    set(&t[0], SEL_RP_NAME, (uintptr_t) "p61a");
    set(&t[1], SEL_RP_VERSION, 0x00010000);
    set(&t[2], SEL_RP_KIND, SEL_RP_KIND_HW);
    set(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "p61");
    set(&t[4], SEL_RP_PROBE, SEL_TAG_FN(hn_p61a_probe));
    set(&t[5], SEL_RP_MIN_CPU, 68000);
    set(&t[6], SEL_RP_PRIORITY, 10);
    set(&t[7], SEL_RP_MEMORY, 65536); /* UNMEASURED guess: no build or rig run yet (I1503H) */
    return 8u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[hn_p61a_static_hooks(g_hooks)], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "p61a");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_p61a");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
