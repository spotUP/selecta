/* Shared adapter for the Hippo native players, see hn_common.h. Compiled into each Players/sel_<name> module. */
#include "hn_common.h"

#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

enum { HN_WORK_SIZE = 4096 }; /* scratch the player is pointed at: words, null sample, scope dummy; UNMEASURED */
enum { HN_NREG = 11 }; /* d0-d3, a0-a5, d4 */
enum { W_VOL = 0, W_SONGEND = 2, W_POS = 4, W_RUN = 8, W_NULL = 16, W_SCOPE = 32 };

typedef struct hn_inst {
    /* the exec Interrupt node must come first and stay 4-aligned: ln_Succ ln_Pred ln_Type ln_Pri ln_Name is_Data is_Code */
    uint32_t node[2];
    uint8_t type, pri;
    const char* name;
    void* is_data;
    void* is_code;
    const hn_desc* d;
    const sel_host* host;
    uint8_t* module;
    size_t module_size;
    uint8_t* work;
    uint32_t playing, paused, vb_on;
    sel_tag meta[1];
} hn_inst;

static hn_inst* g_owner;

#ifdef __m68k__
/* Calls code+entry with d0-d3, a0-a5 and d4 (r[10]) loaded from r[0..10] and stores d0 back into r[0]. */
static void hn_call(const hn_desc* d, uint32_t entry, uint32_t* r) {
    register uint32_t* blk __asm__("d6") = r;
    register uint32_t tgt __asm__("d7") = (uint32_t)(uintptr_t)(d->code + entry);
    __asm__ volatile("movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n\t"
                     "move.l %%d6,-(%%sp)\n\t"
                     "move.l %%d6,%%a6\n\t"
                     "move.l %%d7,-(%%sp)\n\t"
                     "movem.l (%%a6),%%d0-%%d3/%%a0-%%a5\n\t"
                     "move.l 40(%%a6),%%d4\n\t"
                     "move.l (%%sp)+,%%a6\n\t"
                     "jsr (%%a6)\n\t"
                     "move.l (%%sp)+,%%a6\n\t"
                     "move.l %%d0,(%%a6)\n\t"
                     "movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
                     : "+d"(blk), "+d"(tgt)
                     :
                     : "memory", "cc", "d0", "d1", "a0", "a1");
}

/* exec AddIntServer / RemIntServer on INTB_VERTB (5): LVO -168 and -174, ExecBase at absolute 4. */
static void hn_vb_add(hn_inst* s, int add) {
    register uint32_t n __asm__("d0") = 5;
    register void* node __asm__("a1") = s;
    register void* sb __asm__("a6") = *(void* volatile*)4;
    if (add) {
        __asm__ volatile("jsr -168(%%a6)" : "+d"(n), "+a"(node), "+a"(sb) : : "memory", "cc", "d1", "a0");
    } else {
        __asm__ volatile("jsr -174(%%a6)" : "+d"(n), "+a"(node), "+a"(sb) : : "memory", "cc", "d1", "a0");
    }
}

static int hn_vb_code(register hn_inst* s __asm__("a1")) {
    if (s->playing && !s->paused && s->d->play_off != HN_NONE) {
        uint32_t r[HN_NREG] = {0};
        hn_call(s->d, s->d->play_off, r);
    }
    return 0; /* Z set: let the server chain continue */
}
#else
static void hn_call(const hn_desc* d, uint32_t entry, uint32_t* r) {
    (void)d;
    (void)entry;
    r[0] = 0; /* host build: no 68k player to call */
}
static void hn_vb_add(hn_inst* s, int add) {
    (void)s;
    (void)add;
}
#endif

#ifdef __m68k__
/* Role 'X': Hippo's dmawait routine (puu016.s), registers preserved: waits about 12 raster lines for Paula DMA. */
extern void hn_dmawait(void);
__asm__(".text\n.even\n.globl hn_dmawait\nhn_dmawait:\n movem.l %d0-%d1,-(%sp)\n moveq #11,%d1\n"
        "1: move.b 0xdff006,%d0\n2: cmp.b 0xdff006,%d0\n beq.b 2b\n dbf %d1,1b\n movem.l (%sp)+,%d0-%d1\n rts\n");
#define HN_DMAWAIT ((uint32_t)(uintptr_t)hn_dmawait)
#else
#define HN_DMAWAIT 0u
#endif

static uint32_t role_value(const hn_inst* s, char c) {
    const uint8_t* w = s->work;
    switch (c) {
    case 'M': return (uint32_t)(uintptr_t)s->module;
    case 'L': return (uint32_t)s->module_size;
    case 'V': return (uint32_t)(uintptr_t)(w + W_VOL);
    case 'S': return (uint32_t)(uintptr_t)(w + W_SONGEND);
    case 'P': return (uint32_t)(uintptr_t)(w + W_POS);
    case 'N': return (uint32_t)(uintptr_t)(w + W_NULL);
    case 'C': return (uint32_t)(uintptr_t)(w + W_SCOPE);
    case 'X': return HN_DMAWAIT;
    case 'U': return (uint32_t)(uintptr_t)(w + W_RUN);
    case 'A': return 1;      /* AHI flag: use AHI (xmaplay060 d0; its other values 0 Paula, -1 AmiGUS, -2 are not used) */
    case 'R': return 44100;  /* mix rate Hz (UNVERIFIED: xmaplay060 d1 range not checked against the source) */
    case 'D': return 0;      /* AHI mode id 0 = AHI_DEFAULT_ID (UNVERIFIED: xmaplay060 d2 stores it as AHIA_AudioID) */
    case '1': return 1;
    default: return 0;
    }
}

static void stop(hn_inst* s) {
    if (s->vb_on) {
        hn_vb_add(s, 0);
        s->vb_on = 0;
    }
    if (s->playing && g_owner == s) {
        if (s->d->end_off != HN_NONE) {
            uint32_t r[HN_NREG] = {0};
            hn_call(s->d, s->d->end_off, r);
        }
        g_owner = NULL;
    }
    s->playing = 0;
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info, const hn_desc* d) {
    hn_inst* s;
    if (src == NULL) { /* the engine ran d->probe (YES, or UNSURE by file name) before opening */
        return NULL;
    }
    s = (hn_inst*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->d = d;
    s->host = host;
    s->module_size = src->size;
    s->module = (uint8_t*)host->mem_alloc(host, src->size, SEL_MEM_SAMPLE);
    s->work = (uint8_t*)host->mem_alloc(host, HN_WORK_SIZE, SEL_MEM_SAMPLE);
    if (s->module == NULL || s->work == NULL) {
        if (s->module != NULL) host->mem_free(host, s->module);
        if (s->work != NULL) host->mem_free(host, s->work);
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->module, src->data, src->size);
    s->meta[0].tag = SEL_TAG_END;
    info->voice_count = d->voices;
    info->subsong_count = 1;
    info->default_subsong = 0;
    return s;
}

static int rp_start_impl(hn_inst* s) {
    uint32_t r[HN_NREG];
    int i;
    stop(s);
    if (g_owner != NULL) {
        stop(g_owner);
    }
    memset(s->work, 0, HN_WORK_SIZE);
    s->work[W_VOL + 1] = 64;
    s->work[W_RUN] = 1; /* role U: DigiBooster16 plays while this byte is non-zero */
    for (i = 0; i < HN_NREG; i++) {
        r[i] = role_value(s, s->d->init_regs[i]);
    }
    hn_call(s->d, s->d->init_off, r);
    if ((int32_t)r[0] < 0) { /* Hippo convention where documented: d0 = -1 is an error; others return 0 or a count */
        return 0;
    }
    s->node[0] = s->node[1] = 0;
    s->type = 2; /* NT_INTERRUPT */
    s->pri = 0;
    s->name = s->d->id;
    s->is_data = s;
#ifdef __m68k__
    s->is_code = (void*)hn_vb_code;
#endif
    g_owner = s;
    s->playing = 1;
    s->paused = 0;
    if (s->d->play_off != HN_NONE) {
        hn_vb_add(s, 1);
        s->vb_on = 1;
    }
    return 1;
}

/* One static instance of the descriptor per module: the hook functions have no user pointer. */
static const hn_desc* g_d;

static void* h_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    return rp_open(src, host, info, g_d);
}
static void h_close(void* state) {
    hn_inst* s = (hn_inst*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        stop(s);
        host->mem_free(host, s->module);
        host->mem_free(host, s->work);
        host->mem_free(host, s);
    }
}
static int h_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    (void)subsong;
    (void)rate;
    (void)voices;
    return rp_start_impl((hn_inst*)state);
}
static void h_pause(void* state, uint32_t paused) {
    hn_inst* s = (hn_inst*)state;
    if (s->d->cont_off != 0) { /* self-driven player (no play entry): pause through its own stop and continue entries */
        uint32_t r[HN_NREG] = {0};
        hn_call(s->d, paused ? s->d->stop_off : s->d->cont_off, r);
    }
    s->work[W_RUN] = paused ? 0 : 1;
    s->paused = paused ? 1u : 0u; /* the interrupt stops calling play; Paula keeps its last note (unverified: no silence) */
}
static void h_release(void* state) {
    stop((hn_inst*)state);
}
/* HW_POLL: the player sets a non-zero word at the song end address when the song wraps; read and clear it. */
static uint32_t h_poll(void* state) {
    hn_inst* s = (hn_inst*)state;
    volatile uint8_t* w;
    if (!s->playing) {
        return 0;
    }
    w = s->work + W_SONGEND;
    if (w[0] == 0 && w[1] == 0) {
        return 0;
    }
    w[0] = w[1] = 0;
    return SEL_TICK_LOOPED;
}
static const sel_tag* h_metadata(void* state) {
    hn_inst* s = (hn_inst*)state;
    return s != NULL ? s->meta : NULL;
}

static sel_tag g_hooks[20];
static sel_tag g_desc[6];

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

const sel_tag* hn_entry(const hn_desc* d, uint32_t host_api) {
    size_t n = 0;
    if (host_api < 1u || *d->code_size < 8u) {
        return NULL;
    }
    g_d = d;
    set(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(h_open));
    set(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(h_close));
    set(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(h_start));
    set(&g_hooks[n++], SEL_RP_HW_PAUSE, SEL_TAG_FN(h_pause));
    set(&g_hooks[n++], SEL_RP_HW_RELEASE, SEL_TAG_FN(h_release));
    set(&g_hooks[n++], SEL_RP_HW_POLL, SEL_TAG_FN(h_poll));
    set(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(h_metadata));
    set(&g_hooks[n], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t)d->id);
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
