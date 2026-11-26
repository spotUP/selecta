/* bbmp_ntgs Amiga manifest (I1503A): the static hook facts the registry links on the Amiga. The engine lives in the LoadSeg module
 * Players/sel_bbmp_ntgs (adapter.c). This format has no extension, so the manifest carries a head-only probe; the module's own
 * probe and loader still run when the song opens. Built only via AMIGA_MANIFEST. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>
#include <string.h>

static int rp_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    /* Magic only; the module's ntgs_probe also runs the loader's header checks (shim.cpp:26). */
    return size >= 606u && memcmp(data + 2, "FTA MODULEFILE", 14) == 0 ? SEL_PROBE_YES : SEL_PROBE_NO;
}

static sel_tag g_hooks[8];
static sel_tag g_desc[6];

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    uint32_t k = 0;
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[k++], SEL_RP_NAME, (uintptr_t) "bbmp_ntgs");
    set(&g_hooks[k++], SEL_RP_VERSION, 0x00010000);
    set(&g_hooks[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    set(&g_hooks[k++], SEL_RP_EXTENSIONS, (uintptr_t) "");
    set(&g_hooks[k++], SEL_RP_PROBE, SEL_TAG_FN(rp_probe));
    set(&g_hooks[k++], SEL_RP_PRIORITY, 10);
    set(&g_hooks[k], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_ntgs");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_ntgs");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
