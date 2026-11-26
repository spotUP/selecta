/* bbmp_cybertracker probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static int ext_is_ct(const char* name) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    return nl >= 4u && name[nl - 3u] == '.' && (name[nl - 2u] | 0x20) == 'c' && (name[nl - 1u] | 0x20) == 't';
}

static int has_magic(const uint8_t* data, size_t size) {
    return size >= 13u && data[0] == 0x00u && data[1] == 0x04u && memcmp(data + 2, "NNTRKMZX", 8) == 0;
}

int bbmp_cybertracker_probe(const uint8_t* data, size_t size, const char* name) {
    return ext_is_ct(name) && has_magic(data, size) ? SEL_PROBE_YES : SEL_PROBE_NO;
}

static const sel_tag g_sysfile[] = {
    {SEL_RP_SYSFILE_NAME, (uintptr_t) "cybertracker101.d64"},
    {SEL_RP_SYSFILE_LABEL, (uintptr_t) "CyberTracker disk image"},
    {SEL_RP_SYSFILE_HINT, (uintptr_t) "CyberTracker 1.01 by Cyberbrain is on CSDb as cybertracker1_01-d64.zip. Pick the .d64 or the zip."},
    {SEL_RP_SYSFILE_SHA256, (uintptr_t) "000ccb714183281bcdf7ac59fef062e46b02e475511990f4c3e8067ea8f8c148"},
    {SEL_RP_SYSFILE_SIZE, 174848},
    {SEL_RP_SYSFILE_URLS, (uintptr_t) "https://csdb.dk/getinternalfile.php/63969/cybertracker1_01-d64.zip;"
                                      "https://hippoplayer.se/sysfiles/cybertracker101.d64"},
    {SEL_TAG_END, 0}};

void bbmp_cybertracker_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t bbmp_cybertracker_static_hooks(sel_tag* t) {
    size_t k = 0u;
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "bbmp_cybertracker");
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "ct");
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(bbmp_cybertracker_probe));
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_SYSFILE, (uintptr_t)g_sysfile);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    bbmp_cybertracker_set_tag(&t[k++], SEL_RP_NEEDS_FLOAT, 1);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[11];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    bbmp_cybertracker_set_tag(&g_hooks[bbmp_cybertracker_static_hooks(g_hooks)], SEL_TAG_END, 0);
    bbmp_cybertracker_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbmp_cybertracker_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_cybertracker");
    bbmp_cybertracker_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbmp_cybertracker_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbmp_cybertracker_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_cybertracker");
    bbmp_cybertracker_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
