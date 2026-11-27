/* openmpt: the registry-side manifest unit on the Amiga (I1503A-C17, the organya / bbmp_ptk pattern). Built with
 * SEL_PLUGIN_MANIFEST this file is the whole registry side: the extension list and an extension-only probe. The replayer
 * (adapter.c plus libopenmpt) is the LoadSeg module Players/sel_openmpt, loaded on the first open and doing the real
 * header probe. shortcut: the extension list is static (libopenmpt builds it at run time on the module side); keep it in
 * step with openmpt_get_supported_extensions() when libopenmpt is bumped. */
#ifdef SEL_PLUGIN_MANIFEST
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

static const char k_exts[] = "mod,xm,s3m,it,mptm,669,amf,ams,dbm,digi,dmf,dsm,far,gdm,imf,j2b,mdl,med,mt2,mtm,okt,psm,ptm,sfx,stm,ult,umx,wow,mo3";

static int manifest_probe(const uint8_t* data, size_t size, const char* name) {
    const char* dot;
    const char* p;
    size_t n;
    (void)data;
    (void)size;
    if (name == NULL || (dot = strrchr(name, '.')) == NULL) {
        return SEL_PROBE_NO;
    }
    dot++;
    n = strlen(dot);
    for (p = k_exts; *p != '\0';) {
        size_t len = strcspn(p, ",");
        size_t i;
        if (len == n) {
            for (i = 0; i < n && ((dot[i] | 0x20) == p[i]); i++) {
            }
            if (i == n) {
                return SEL_PROBE_UNSURE;
            }
        }
        p += len + (p[len] == ',' ? 1u : 0u);
    }
    return SEL_PROBE_NO;
}

static sel_tag g_hooks[8];
static sel_tag g_desc[6];

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[0], SEL_RP_NAME, (uintptr_t) "openmpt");
    set(&g_hooks[1], SEL_RP_VERSION, 0x00010000);
    set(&g_hooks[2], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    set(&g_hooks[3], SEL_RP_EXTENSIONS, (uintptr_t)k_exts);
    set(&g_hooks[4], SEL_RP_PROBE, SEL_TAG_FN(manifest_probe));
    set(&g_hooks[5], SEL_RP_MIN_CPU, 68020);
    set(&g_hooks[6], SEL_RP_NEEDS_FLOAT, 1);
    set(&g_hooks[7], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "openmpt");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_openmpt");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
#else
typedef int sel_openmpt_probe_unit; /* ISO C forbids an empty translation unit */
#endif
