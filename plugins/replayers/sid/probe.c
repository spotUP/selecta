/* SID probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry links
 * (I427e, I1503A): probing and the FPU filter run from here, the replayer (adapter.c, shim.cpp, libsidplayfp) is the LoadSeg
 * module Players/sel_sid, loaded on the first open. */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

int sid_polly_has_ext(const char* name) {
    size_t n = name != NULL ? strlen(name) : 0u;
    return n >= 4u && name[n - 4u] == '.' && (name[n - 3u] | 0x20) == 'm' && (name[n - 2u] | 0x20) == 'o' &&
           (name[n - 1u] | 0x20) == 'd';
}

static int polly_has_amiga_magic(const uint8_t* d, size_t size) {
    static const char* const magic[] = {"M.K.", "M!K!", "FLT4", "FLT8", "4CHN", "6CHN", "8CHN", "CD81", "OCTA", "OKTA"};
    size_t i;
    if (size < 1084u) {
        return 0;
    }
    for (i = 0; i < sizeof magic / sizeof magic[0]; i++) {
        if (memcmp(d + 1080u, magic[i], 4) == 0) {
            return 1;
        }
    }
    return (d[1082] == 'C' && d[1083] == 'H' && d[1080] >= '1' && d[1080] <= '3' && d[1081] >= '0' && d[1081] <= '9');
}

int sid_polly_shape(const uint8_t* d, size_t size) {
    return size >= POLLY_MIN_SIZE && size <= POLLY_MAX_SIZE && d[0] == 0xAEu && !polly_has_amiga_magic(d, size);
}

static int sid_probe(const uint8_t* data, size_t size, const char* name) {
    if (size >= 0x76u && (memcmp(data, "PSID", 4) == 0 || memcmp(data, "RSID", 4) == 0)) {
        return SEL_PROBE_YES;
    }
    if (size > 0u && sid_polly_has_ext(name) && sid_polly_shape(data, size)) {
        return SEL_PROBE_YES;
    }
    return SEL_PROBE_NO;
}


void sid_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t sid_static_hooks(sel_tag* t) {
    sid_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "sid");
    sid_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    sid_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    sid_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "sid,psid,mod");
    sid_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(sid_probe));
    /* Below playsid (priority 20): the native playsid.library path wins on a machine that has the library. */
    sid_set_tag(&t[5], SEL_RP_PRIORITY, 0);
    sid_set_tag(&t[6], SEL_RP_NEEDS_FLOAT, 1); /* reSIDfp is float: hidden on a machine without an FPU */
    /* UNVERIFIED guess, 4 MB: 64 KB C64 RAM, reSIDfp filter tables (6581: 6 tables, VCR 64K-entry) and resampler kernels; measure with
     * tools/player_ram.py on a rig and replace. */
    sid_set_tag(&t[7], SEL_RP_MEMORY, 4u * 1024u * 1024u);
    return 8u;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    sid_set_tag(&g_hooks[sid_static_hooks(g_hooks)], SEL_TAG_END, 0);
    sid_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    sid_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "sid");
    sid_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    sid_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    sid_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_sid");
    sid_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
