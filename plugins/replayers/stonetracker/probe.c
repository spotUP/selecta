/* stonetracker probe and static hook facts, shared by the full plugin (adapter.c) and the Amiga manifest unit (I1503A, the arkos pattern). */
#include "probe.h"

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stdint.h>
#include <string.h>

static const char g_companions[] = "*.spm>*.sps";
static const sel_tag g_sysfile[] = {
    {SEL_RP_SYSFILE_NAME, (uintptr_t) "StonePlayer_Hard.bin"},
    {SEL_RP_SYSFILE_LABEL, (uintptr_t) "StoneTracker player"},
    {SEL_RP_SYSFILE_HINT, (uintptr_t) "StonePlayer_Hard.bin is in stonefree2.lha on Aminet (mus/edit). Unpack Players.LHS with StoneEx, pick the .bin."},
    {SEL_RP_SYSFILE_SHA256, (uintptr_t) "16d70adb7f09fdf3fc7786f4b7cc7c988073c160ce9879e86c98b61e89f0c15c"},
    {SEL_RP_SYSFILE_SIZE, 83248},
    {SEL_RP_SYSFILE_URLS, (uintptr_t) "https://aminet.net/mus/edit/stonefree2.lha"},
    {SEL_TAG_END, 0}};
static int has_ext(const char* name, const char* ext) {
    size_t nl = name != NULL ? strlen(name) : 0u;
    size_t el = strlen(ext);
    size_t i;
    if (nl <= el || name[nl - el - 1u] != '.') {
        return 0;
    }
    for (i = 0; i < el; i++) {
        if ((name[nl - el + i] | 0x20) != ext[i]) {
            return 0;
        }
    }
    return 1;
}

int stonetracker_probe(const uint8_t* data, size_t size, const char* name) {
    (void)data;
    return has_ext(name, "spm") && size > 64u ? SEL_PROBE_YES : SEL_PROBE_NO;
}

void stonetracker_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t stonetracker_static_hooks(sel_tag* t) {
    size_t k = 0u;
    stonetracker_set_tag(&t[k++], SEL_RP_NAME, (uintptr_t) "stonetracker");
    stonetracker_set_tag(&t[k++], SEL_RP_VERSION, 0x00010000);
    stonetracker_set_tag(&t[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    stonetracker_set_tag(&t[k++], SEL_RP_EXTENSIONS, (uintptr_t) "spm");
    stonetracker_set_tag(&t[k++], SEL_RP_PROBE, SEL_TAG_FN(stonetracker_probe));
    stonetracker_set_tag(&t[k++], SEL_RP_PRIORITY, 10);
    /* shortcut: SEL_RP_MEMORY is an estimate, not measured; measure with tools/player_ram.py on Amiga. */
    stonetracker_set_tag(&t[k++], SEL_RP_MEMORY, 8388608);
    stonetracker_set_tag(&t[k++], SEL_RP_COMPANIONS, (uintptr_t)g_companions);
    stonetracker_set_tag(&t[k++], SEL_RP_SYSFILE, (uintptr_t)g_sysfile);
    return k;
}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[16];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    stonetracker_set_tag(&g_hooks[stonetracker_static_hooks(g_hooks)], SEL_TAG_END, 0);
    stonetracker_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    stonetracker_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "stonetracker");
    stonetracker_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    stonetracker_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    stonetracker_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_stonetracker");
    stonetracker_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
