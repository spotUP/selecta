/* bbmp_iigs Amiga manifest (I1503A): the static hook facts the registry links on the Amiga. The engine lives in the LoadSeg module
 * Players/sel_bbmp_iigs (adapter.c). This format has no extension, so the manifest carries a head-only probe; the module's own
 * probe and loader still run when the song opens. Built only via AMIGA_MANIFEST. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>
#include <string.h>

static int rp_probe(const uint8_t* data, size_t size, const char* name) {
    unsigned blocks, positions;
    int ok, ian;
    (void)name;
    /* Same head checks as iigs_probe (shim.cpp:26). */
    if (size < 603u) {
        return SEL_PROBE_NO;
    }
    ok = data[4] == 'O' && data[5] == 'K';
    ian = data[0] == 'I' && data[1] == 'A' && data[2] == 'N';
    if (!ok && !ian) {
        return SEL_PROBE_NO;
    }
    blocks = data[6] | (data[7] << 8);
    positions = data[0x1d6];
    return blocks && positions && positions <= 128 && size >= 600u + 2u * blocks ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* Same answer as adapter.c rp_content_companions (I1127b): a SoundSmith song keeps its waves in "<song>.W". */
static unsigned rp_content_companions(const char* name, const uint8_t* data, size_t size, char out[][SEL_RP_COMPANION_NAME_MAX],
                                      unsigned max, const sel_host* host) {
    size_t nl = strlen(name);
    (void)host;
    if (nl < 1u || nl + 3u > SEL_RP_COMPANION_NAME_MAX || (nl >= 2u && name[nl - 2u] == '.' && (name[nl - 1u] | 0x20) == 'w')) {
        return 0;
    }
    if (data == NULL) {
        return 1;
    }
    if (max == 0u || rp_probe(data, size, name) != SEL_PROBE_YES) {
        return 0;
    }
    memcpy(out[0], name, nl);
    memcpy(out[0] + nl, ".W", 3u);
    return 1;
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
    set(&g_hooks[k++], SEL_RP_NAME, (uintptr_t) "bbmp_iigs");
    set(&g_hooks[k++], SEL_RP_VERSION, 0x00010000);
    set(&g_hooks[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    set(&g_hooks[k++], SEL_RP_EXTENSIONS, (uintptr_t) "");
    set(&g_hooks[k++], SEL_RP_PROBE, SEL_TAG_FN(rp_probe));
    set(&g_hooks[k++], SEL_RP_PRIORITY, 10);
    set(&g_hooks[k++], SEL_RP_CONTENT_COMPANIONS, SEL_TAG_FN(rp_content_companions));
    set(&g_hooks[k], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_iigs");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_bbmp_iigs");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
