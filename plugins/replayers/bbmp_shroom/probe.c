/* bbmp_shroom probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static int ext_is_sho(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 5u && name[nl - 4u] == '.' && (name[nl - 3u] | 0x20) == 's' && (name[nl - 2u] | 0x20) == 'h' && (name[nl - 1u] | 0x20) == 'o';
}

static int has_magic(const uint8_t* data, size_t size) {
    return size >= 7u && memcmp(data, "shro", 4) == 0;
}

int bbmp_shroom_probe(const uint8_t* data, size_t size, const char* name) {
    return ext_is_sho(name) && has_magic(data, size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* User-supplied: Nintendo's sounds, so no URLS (the host never fetches). SHA256 = Mariopants 1.1 data/notes.wav (26936466 bytes), see
 * third_party/bbmp_shroom/VERSION.txt. */
static const sel_tag g_sysfile[] = {
    {SEL_RP_SYSFILE_NAME, (uintptr_t) "mariopants-notes.wav"},
    {SEL_RP_SYSFILE_LABEL, (uintptr_t) "Mario Paint instrument recordings"},
    {SEL_RP_SYSFILE_HINT, (uintptr_t) "Pick data/notes.wav of Mariopants 1.1 by Brad Smith (rainwarrior.ca): the Mario Paint instruments, 32000 Hz mono."},
    {SEL_RP_SYSFILE_SHA256, (uintptr_t) "039f642ea239970f41ed6fe3431f27c156346312ee72184723611951b855b129"},
    {SEL_TAG_END, 0}};

void bbmp_shroom_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_shroom_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_shroom_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_shroom");
    bbmp_shroom_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_shroom_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_shroom_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "sho");
    bbmp_shroom_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_shroom_probe));
    bbmp_shroom_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    bbmp_shroom_set_tag(&t[k++], SEL_RP_SYSFILE, (uintptr_t)g_sysfile);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_shroom_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_shroom_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[11];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_shroom_set_tag(&g_hooks[bbmp_shroom_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_shroom_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_shroom_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_shroom");
    bbmp_shroom_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_shroom_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_shroom_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_shroom");
    bbmp_shroom_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
