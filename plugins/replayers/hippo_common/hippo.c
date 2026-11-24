/* Generic adapter for HippoPlayer vblank replayers (hippo.h). The 68k side is called with the register contract in the
 * player's hp_player; an INTB_VERTB server calls its play entry once per frame, as HippoPlayer does. One replayer
 * plays at a time (g_owner), like kplayer. Host builds link the stubs only; the plugins are added under SEL_AMIGA. */
#include "hippo.h"

#include <selecta/host.h>

#include <string.h>

#ifdef __m68k__
#include <exec/interrupts.h>
#include <exec/nodes.h>
#include <hardware/intbits.h>
#include <proto/exec.h>
#endif

enum { HP_WORK = 128 }; /* work bytes: [0] volume word, [2] songend word, [4] position, [6] max position, [8..] scope */

typedef struct hp_state {
    const sel_host* host;
    uint8_t* module; /* SEL_MEM_SAMPLE copy */
    uint8_t* work;   /* SEL_MEM_SAMPLE */
    size_t size;
    uint32_t playing;
    uint32_t paused;
#ifdef __m68k__
    struct Interrupt irq;
#endif
    sel_tag meta[1];
} hp_state;

static hp_state* g_owner;
static const hp_player* g_player;
static uint8_t* g_code;

#ifdef __m68k__
/* Calls one jump table entry; *ne = 1 when the Z flag was clear on return (`bne error` in the sources). */
static int32_t hp_call(int32_t entry, uint32_t d0, void* const a[6], int* ne) {
    register uint32_t r_d0 __asm__("d0") = d0;
    register uint32_t r_d1 __asm__("d1") = 0;
    register void* r_a0 __asm__("a0") = a[0];
    register void* r_a1 __asm__("a1") = a[1];
    register void* r_a2 __asm__("a2") = a[2];
    register void* r_a3 __asm__("a3") = a[3];
    register void* r_a4 __asm__("a4") = a[4];
    register void* r_a5 __asm__("a5") = a[5];
    register uint8_t* r_a6 __asm__("a6") = g_code + entry;
    __asm__ volatile("movem.l %%d2-%%d7/%%a2-%%a5,-(%%sp)\n\t"
                     "jsr (%%a6)\n\t"
                     "sne %%d1\n\t"
                     "movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a5"
                     : "+d"(r_d0), "+d"(r_d1), "+a"(r_a0), "+a"(r_a1), "+a"(r_a2), "+a"(r_a3), "+a"(r_a4),
                       "+a"(r_a5), "+a"(r_a6)
                     :
                     : "memory", "cc");
    *ne = (r_d1 & 0xffu) != 0u;
    return (int32_t)r_d0;
}

/* The 68k DMA wait some players call (Delta, SoundFX, SidMon): 12 raster line changes, preserves d0/d1. */
__asm__(".text\n\t.even\n_hp_dmawait:\n\t"
        "movem.l %d0-%d1,-(%sp)\n\t"
        "moveq #11,%d1\n"
        "1:\tmove.b 0xdff006,%d0\n"
        "2:\tcmp.b 0xdff006,%d0\n\t"
        "beq.b 2b\n\t"
        "dbf %d1,1b\n\t"
        "movem.l (%sp)+,%d0-%d1\n\t"
        "rts\n");
extern void hp_dmawait(void) __asm__("_hp_dmawait");

static int32_t hp_irq(register void* data __asm__("a1")) {
    hp_state* s = (hp_state*)data;
    if (s->playing && !s->paused && g_owner == s) {
        void* a[6] = {s->work, 0, 0, 0, 0, 0}; /* UNVERIFIED: play entries of some players expect no register */
        int ne;
        hp_call(g_player->play_entry, 0, a, &ne);
    }
    return 0; /* Z set: continue down the server chain */
}

static void hp_silence(void) {
    *(volatile uint16_t*)0xdff096 = 0x000f; /* DMACON: audio channels off */
}

static void hp_irq_add(hp_state* s) {
    memset(&s->irq, 0, sizeof s->irq);
    s->irq.is_Node.ln_Type = NT_INTERRUPT;
    s->irq.is_Node.ln_Name = (char*)"selecta hippo";
    s->irq.is_Data = s;
    s->irq.is_Code = (void (*)())hp_irq;
    AddIntServer(INTB_VERTB, &s->irq);
}
#else
static int32_t hp_call(int32_t entry, uint32_t d0, void* const a[6], int* ne) {
    (void)entry;
    (void)d0;
    (void)a;
    *ne = 0;
    return 0;
}
static void hp_silence(void) {}
static void hp_irq_add(hp_state* s) {
    (void)s;
}
#endif

static void hp_stop(hp_state* s) {
    if (s->playing && g_owner == s) {
#ifdef __m68k__
        RemIntServer(INTB_VERTB, &s->irq);
#endif
        if (g_player->end_entry != HP_NO_ENTRY) {
            int ne;
            void* a[6] = {0, 0, 0, 0, 0, 0};
            hp_call(g_player->end_entry, 0, a, &ne);
        }
        hp_silence();
        g_owner = NULL;
    }
    s->playing = 0;
}

static void* hp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    hp_state* s;
    if (src == NULL || g_player->probe(src->data, src->size, NULL) != SEL_PROBE_YES) {
        return NULL;
    }
    s = (hp_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
    s->size = src->size;
    s->module = (uint8_t*)host->mem_alloc(host, src->size, SEL_MEM_SAMPLE);
    s->work = (uint8_t*)host->mem_alloc(host, HP_WORK, SEL_MEM_SAMPLE);
    if (s->module == NULL || s->work == NULL) {
        if (s->module != NULL) {
            host->mem_free(host, s->module);
        }
        if (s->work != NULL) {
            host->mem_free(host, s->work);
        }
        host->mem_free(host, s);
        return NULL;
    }
    memcpy(s->module, src->data, src->size);
    s->meta[0].tag = SEL_TAG_END;
    info->voice_count = 4;
    info->subsong_count = 1;
    info->default_subsong = 0;
    return s;
}

static const sel_tag* hp_metadata(void* state) {
    return ((hp_state*)state)->meta;
}

static void hp_close(void* state) {
    hp_state* s = (hp_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        hp_stop(s);
        host->mem_free(host, s->module);
        host->mem_free(host, s->work);
        host->mem_free(host, s);
    }
}

static void* hp_arg(hp_state* s, uint8_t kind) {
    switch (kind) {
    case HP_ARG_MODULE: return s->module;
    case HP_ARG_VOLUME: return s->work + 0;
    case HP_ARG_SONGEND: return s->work + 2;
    case HP_ARG_POSITION: return s->work + 4;
    case HP_ARG_MAXPOS: return s->work + 6;
    case HP_ARG_SCOPE: return s->work + 8;
#ifdef __m68k__
    case HP_ARG_DMAWAIT: return (void*)hp_dmawait;
#endif
    default: return NULL;
    }
}

static int hp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    hp_state* s = (hp_state*)state;
    void* a[6];
    uint32_t d0 = 0;
    int ne = 0;
    int32_t rc;
    unsigned i;
    (void)subsong;
    (void)rate;
    (void)voices;
    hp_stop(s);
    if (g_owner != NULL) {
        hp_stop(g_owner);
    }
    memset(s->work, 0, HP_WORK);
    s->work[1] = 0x40; /* volume word 0x0040, big-endian */
    if (g_player->d0 == HP_ARG_SIZE) {
        d0 = (uint32_t)s->size;
    }
    for (i = 0; i < 6; i++) {
        a[i] = hp_arg(s, g_player->a[i]);
    }
    rc = hp_call(g_player->init_entry, d0, a, &ne);
    if (g_player->error_is_z ? ne != 0 : rc != 0) {
        return 0;
    }
    s->playing = 1;
    s->paused = 0;
    g_owner = s;
    hp_irq_add(s);
    return 1;
}

static void hp_hw_pause(void* state, uint32_t paused) {
    hp_state* s = (hp_state*)state;
    if (s->playing && g_owner == s) {
        s->paused = paused ? 1u : 0u;
        if (paused) {
            hp_silence();
        }
    }
}

static void hp_hw_release(void* state) {
    hp_stop((hp_state*)state);
}

/* The replayers set a "song end" word on wrap; clear it so each wrap reports once. Polarity UNVERIFIED per player. */
static uint32_t hp_hw_poll(void* state) {
    hp_state* s = (hp_state*)state;
    if (!s->playing || (s->work[2] == 0 && s->work[3] == 0)) {
        return 0;
    }
    s->work[2] = 0;
    s->work[3] = 0;
    return SEL_TICK_LOOPED;
}

static void hp_set(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

size_t hp_static_hooks(const hp_player* p, sel_tag* t) {
    hp_set(&t[0], SEL_RP_NAME, (uintptr_t)p->id);
    hp_set(&t[1], SEL_RP_VERSION, 0x00010000);
    hp_set(&t[2], SEL_RP_KIND, SEL_RP_KIND_HW);
    hp_set(&t[3], SEL_RP_EXTENSIONS, (uintptr_t)p->extensions);
    hp_set(&t[4], SEL_RP_PROBE, SEL_TAG_FN(p->probe));
    hp_set(&t[5], SEL_RP_MIN_CPU, 68000);
    hp_set(&t[6], SEL_RP_PRIORITY, 10); /* the native player outranks nuade on Amiga (design section 3) */
    hp_set(&t[7], SEL_RP_MEMORY, p->memory);
    return 8u;
}

static sel_tag g_hooks[20];
static sel_tag g_desc[5];

const sel_tag* hp_entry(const hp_player* p, uint8_t* code, uint32_t code_size) {
    size_t n;
    if (code_size < 12u) {
        return NULL;
    }
    g_player = p;
    g_code = code;
    n = hp_static_hooks(p, g_hooks);
    hp_set(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(hp_open));
    hp_set(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(hp_close));
    hp_set(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(hp_start));
    hp_set(&g_hooks[n++], SEL_RP_HW_PAUSE, SEL_TAG_FN(hp_hw_pause));
    hp_set(&g_hooks[n++], SEL_RP_HW_RELEASE, SEL_TAG_FN(hp_hw_release));
    hp_set(&g_hooks[n++], SEL_RP_HW_POLL, SEL_TAG_FN(hp_hw_poll));
    hp_set(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(hp_metadata));
    hp_set(&g_hooks[n], SEL_TAG_END, 0);
    hp_set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    hp_set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t)p->id);
    hp_set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    hp_set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    hp_set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
