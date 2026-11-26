/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ZXTune: the static hook facts shared by the full plugin (adapter.c) and, on the Amiga, by the manifest unit the
 * registry links (I1503, the bbmp_ptk pattern). Built with SEL_PLUGIN_MANIFEST this file is the whole registry side:
 * the replayer itself (adapter.c, shim.cpp, ZXTune) is the LoadSeg module Players/sel_zxtune, loaded on the first open.
 * ZXTune is not linked into the registry, so the manifest probe can only judge by extension. */
#include "probe.h"

#include <string.h>

#define ZX_EXTENSIONS                                                                                           \
    "pt1,pt2,pt3,stc,st1,st3,stp,asc,as0,sqt,psc,psm,pse,ts,ftc,gtr,fxm,psg,vtx,pdt,chi,str,dst,dmm,ptd,sqd,cop," \
    "tfc,tfd,tfe,tf0,mtc,hob"

void zx_set_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t zx_static_hooks(sel_tag* t, sel_rp_probe_fn probe) {
    zx_set_tag(&t[0], SEL_RP_NAME, (uintptr_t) "zxtune");
    zx_set_tag(&t[1], SEL_RP_VERSION, 0x00010000);
    zx_set_tag(&t[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    zx_set_tag(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) ZX_EXTENSIONS);
    zx_set_tag(&t[4], SEL_RP_PROBE, SEL_TAG_FN(probe));
    zx_set_tag(&t[5], SEL_RP_NEEDS_FLOAT, 1); /* ZXTune's AY and beeper emulation use floating point */
    return 6u;
}

#ifdef SEL_PLUGIN_MANIFEST
/* True when the file name's extension is one of ZX_EXTENSIONS. */
static int zx_ext_listed(const char* name) {
    const char* dot = name != NULL ? strrchr(name, '.') : NULL;
    const char* p = ZX_EXTENSIONS;
    size_t n;
    if (dot == NULL) {
        return 0;
    }
    n = strlen(++dot);
    while (*p != '\0') {
        size_t len = strcspn(p, ",");
        if (len == n) {
            size_t i = 0;
            while (i < n && (dot[i] | 0x20) == p[i]) {
                i++;
            }
            if (i == n) {
                return 1;
            }
        }
        p += len + (p[len] == ',' ? 1u : 0u);
    }
    return 0;
}

static int zx_manifest_probe(const uint8_t* data, size_t size, const char* name) {
    (void)data;
    return size >= 16u && zx_ext_listed(name) ? SEL_PROBE_UNSURE : SEL_PROBE_NO;
}

static sel_tag g_hooks[7];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    zx_set_tag(&g_hooks[zx_static_hooks(g_hooks, zx_manifest_probe)], SEL_TAG_END, 0);
    zx_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    zx_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "zxtune");
    zx_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    zx_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    zx_set_tag(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_zxtune");
    zx_set_tag(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#endif
