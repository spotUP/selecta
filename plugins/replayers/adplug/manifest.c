/* adplug Amiga manifest (I1503A): the static hook facts the registry links on the Amiga. No PROBE tag on purpose: the engine
 * lives in the LoadSeg module Players/sel_adplug (adapter.c), loaded on the first probe of a song whose name the EXTENSIONS
 * claim (src/core/plugin_resolve.c sel_plugin_probe), which then runs the real probe. Built only via AMIGA_MANIFEST. */
#include <selecta/plugin.h>
#include <selecta/replayer.h>
#include <string.h>

static sel_tag g_hooks[8];
static sel_tag g_desc[6];

/* Same answer as adapter.c rp_content_companions (I1223h2): Ken's AdLib Music (.ksm) reads "insts.dat" beside the song. The
 * manifest carries a copy because the engine module is not loaded until a song is claimed. */
static unsigned rp_content_companions(const char* name, const uint8_t* data, size_t size, char out[][SEL_RP_COMPANION_NAME_MAX],
                                      unsigned max, const sel_host* host) {
    size_t nl = strlen(name);
    (void)size;
    (void)host;
    if (nl < 5u || name[nl - 4u] != '.' || (name[nl - 3u] | 0x20) != 'k' || (name[nl - 2u] | 0x20) != 's' || (name[nl - 1u] | 0x20) != 'm') {
        return 0;
    }
    if (data == NULL) {
        return 1;
    }
    if (max < 1u) {
        return 0;
    }
    memcpy(out[0], "insts.dat", 10u);
    return 1;
}

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    uint32_t k = 0;
    if (host_api < 1u) {
        return NULL;
    }
    set(&g_hooks[k++], SEL_RP_NAME, (uintptr_t) "adplug");
    set(&g_hooks[k++], SEL_RP_VERSION, 0x00010000);
    set(&g_hooks[k++], SEL_RP_KIND, SEL_RP_KIND_RENDER);
    set(&g_hooks[k++], SEL_RP_EXTENSIONS, (uintptr_t) "hsc,sng,imf,wlf,adlib,a2m,a2t,amd,xms,bam,cmf,adl,d00,d01,dfm,hsp,ksm,mad,mus,mdy,ims,mdi,sci,laa,mkj,cff,dmo,dtm,mtk,mtr,rad,rac,raw,sat,sa2,xad,bmf,lds,plx,rol,xsm,pis,msc,rix,mkf,jbm,got,sop,hsq,sqx,sdb,agd,ha2");
    set(&g_hooks[k++], SEL_RP_PRIORITY, 0);
    set(&g_hooks[k++], SEL_RP_FORMATS, (uintptr_t) "hsc,sng,imf,wlf,adlib,a2m,a2t,amd,xms,bam,cmf,adl,d00,d01,dfm,hsp,ksm,mad,mus,mdy,ims,mdi,sci,laa,mkj,cff,dmo,dtm,mtk,mtr,rad,rac,raw,sat,sa2,xad,bmf,lds,plx,rol,xsm,pis,msc,rix,mkf,jbm,got,sop,hsq,sqx,sdb,agd,ha2");
    set(&g_hooks[k++], SEL_RP_CONTENT_COMPANIONS, SEL_TAG_FN(rp_content_companions));
    set(&g_hooks[k], SEL_TAG_END, 0);

    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "adplug");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_adplug");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}
