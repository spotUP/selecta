/* Generic adapter for HippoPlayer vblank replayers (hippo.h). The 68k side is called with the register contract in the
 * player's hp_player; an INTB_VERTB server calls its play entry once per frame, as HippoPlayer does. One replayer
 * plays at a time (g_owner), like kplayer. Host builds link the stubs only; the plugins are added under SEL_AMIGA. */
#include "hippo.h"

#include <selecta/host.h>

#include <stdio.h>
#include <string.h>

#ifdef __m68k__
#include <exec/interrupts.h>
#include <exec/nodes.h>
#include <hardware/intbits.h>
#include <hardware/cia.h>
#include <proto/exec.h>
#define CIA_BASE_NAME g_cia /* the inline cia.h stubs take the resource base from this name */
#include <proto/cia.h>
#include <resources/cia.h>
#endif

enum { HP_WORK = 128 }; /* work bytes: [0] volume word, [2] songend word, [4] position, [6] max position, [8..] scope */

typedef struct hp_state {
    const sel_host* host;
    uint8_t* module; /* SEL_MEM_SAMPLE copy */
    uint8_t* work;   /* SEL_MEM_SAMPLE */
    uint8_t* image;  /* SEL_MEM_SAMPLE copy of the replayer (HP_F_CHIP) */
    uint8_t* smpl;   /* SEL_MEM_SAMPLE companion sample file (HP_F_COMPANION) */
    uint8_t* buf;    /* SEL_MEM_SAMPLE zeroed mixing buffer (HP_ARG_BUFFER) */
    size_t smpl_size;
    uint32_t song;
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
static uint32_t g_code_size;
static uint8_t* g_run; /* the image the 68k side runs: g_code, or its chip RAM copy (HP_F_CHIP) */
static const uint32_t g_nod[5];
static uint32_t g_d2; /* d2 on return from the last hp_call (SonicArranger: the CIA timer value) */

#ifdef __m68k__
/* Calls one jump table entry; *ne = 1 when the Z flag was clear on return (`bne error` in the sources). */
static int32_t hp_call(int32_t entry, const uint32_t d[5], void* const a[6], int* ne) {
    register uint32_t r_d0 __asm__("d0") = d[0];
    register uint32_t r_d1 __asm__("d1") = d[1];
    register uint32_t r_d2 __asm__("d2") = d[2];
    register uint32_t r_d3 __asm__("d3") = d[3];
    register uint32_t r_d4 __asm__("d4") = d[4];
    register void* r_a0 __asm__("a0") = a[0];
    register void* r_a1 __asm__("a1") = a[1];
    register void* r_a2 __asm__("a2") = a[2];
    register void* r_a3 __asm__("a3") = a[3];
    register void* r_a4 __asm__("a4") = a[4];
    register void* r_a5 __asm__("a5") = a[5];
    register uint8_t* r_a6 __asm__("a6") = g_run; /* the glue's a6 = image base (no replayer reads it) */
    __asm__ volatile("movem.l %%d2-%%d7/%%a2-%%a5,-(%%sp)\n\t"
                     "jsr (%%a6,%[e].l)\n\t"
                     "sne %%d1\n\t"
                     "movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a5"
                     : "+d"(r_d0), "+d"(r_d1), "+a"(r_a0), "+a"(r_a1), "+a"(r_a2), "+a"(r_a3), "+a"(r_a4),
                       "+a"(r_a5), "+a"(r_a6), "+d"(r_d2), "+d"(r_d3), "+d"(r_d4)
                     : [e] "r"(entry)
                     : "memory", "cc");
    *ne = (r_d1 & 0xffu) != 0u;
    g_d2 = r_d2;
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

/* AHX tempo callback (a2 of InitPlayer, called as `jsr (a2)` with the CIA-B timer A value in d0: the contract of Hippo's
 * ciaint_setTempoFromD0 in puu016.s): remember the value and poke the timer latch. */
__asm__(".text\n\t.even\n_hp_ahx_cb:\n\t"
        "move.w %d0,_hp_ahx_timer\n\t"
        "move.b %d0,0xbfd400\n\t"
        "lsr.w #8,%d0\n\t"
        "move.b %d0,0xbfd500\n\t"
        "rts\n");
extern void hp_ahx_cb(void) __asm__("_hp_ahx_cb");
uint16_t hp_ahx_timer __asm__("_hp_ahx_timer");

static int32_t hp_irq(register void* data __asm__("a1")) {
    hp_state* s = (hp_state*)data;
    if (s->playing && !s->paused && g_owner == s) {
        void* a[6] = {g_run, 0, 0, 0, 0, 0}; /* the glue calls play with a0 = image base */
        int ne;
        hp_call(g_player->play_entry, g_nod, a, &ne);
    }
    return 0; /* Z set: continue down the server chain */
}

static void hp_silence(void) {
    *(volatile uint16_t*)0xdff096 = 0x000f; /* DMACON: audio channels off */
}

static void hp_irq_prepare(hp_state* s) {
    memset(&s->irq, 0, sizeof s->irq);
    s->irq.is_Node.ln_Type = NT_INTERRUPT;
    s->irq.is_Node.ln_Name = (char*)"selecta hippo";
    s->irq.is_Data = s;
    s->irq.is_Code = (void (*)(void))hp_irq;
}

static void hp_irq_add(hp_state* s) {
    hp_irq_prepare(s);
    AddIntServer(INTB_VERTB, &s->irq);
}

/* HP_F_CIA: the replayer returns its tempo as a CIA-B timer A value (E clock ticks per play call), as the Hippo glue
 * does for SonicArranger. UNVERIFIED: written from the cia.resource docs, not compiled for m68k or run in I1503H. */
static struct Library* g_cia;
static int hp_cia_add(hp_state* s, uint32_t ticks) {
    volatile uint8_t* const ciab = (volatile uint8_t*)0xbfd000;
    if (ticks == 0u || ticks > 0xffffu) {
        ticks = 14187u; /* 709379 Hz E clock / 50 Hz, PAL */
    }
    g_cia = OpenResource((CONST_STRPTR)CIABNAME);
    if (g_cia == NULL) {
        return 0;
    }
    hp_irq_prepare(s);
    if (AddICRVector(g_cia, CIAICRB_TA, &s->irq) != NULL) {
        g_cia = NULL;
        return 0;
    }
    ciab[0xe00] &= 0xc0; /* CRA: stop timer A, continuous mode */
    ciab[0x400] = (uint8_t)ticks;
    ciab[0x500] = (uint8_t)(ticks >> 8);
    AbleICR(g_cia, CIAICRF_SETCLR | CIAICRF_TA);
    ciab[0xe00] = (uint8_t)((ciab[0xe00] & 0xc0) | 0x11); /* force load, start */
    return 1;
}

static void hp_irq_remove(hp_state* s) {
    if (g_cia != NULL) {
        volatile uint8_t* const ciab = (volatile uint8_t*)0xbfd000;
        ciab[0xe00] &= 0xc0;
        AbleICR(g_cia, CIAICRF_TA);
        RemICRVector(g_cia, CIAICRB_TA, &s->irq);
        g_cia = NULL;
    } else if (g_player->play_entry != HP_NO_ENTRY) {
        RemIntServer(INTB_VERTB, &s->irq);
    }
}
#else
static int32_t hp_call(int32_t entry, const uint32_t d[5], void* const a[6], int* ne) {
    (void)entry;
    (void)d;
    (void)a;
    *ne = 0;
    g_d2 = 0;
    return 0;
}
static void hp_silence(void) {}
static void hp_irq_add(hp_state* s) {
    (void)s;
}
static void hp_irq_remove(hp_state* s) {
    (void)s;
}
static int hp_cia_add(hp_state* s, uint32_t ticks) {
    (void)s;
    (void)ticks;
    return 1;
}
static void hp_ahx_cb(void) {}
static uint16_t hp_ahx_timer;
#endif

/* End calls: the player's end entry, then for AHX the KillPlayer entry after StopSong (frees its AllocMem blocks). */
static void hp_end_calls(void) {
    int ne;
    void* a[6] = {0, 0, 0, 0, 0, 0};
    if (g_player->end_entry == HP_NO_ENTRY) {
        return;
    }
    hp_call(g_player->end_entry, g_nod, a, &ne);
    if ((g_player->flags & HP_F_AHX) != 0u) {
        hp_call(g_player->end_entry + 4, g_nod, a, &ne);
    }
}

/* AHX init: the four-call sequence of Hippo's thx .init (puu016.s p_thx). a0 = a1 = 0 lets InitPlayer AllocMem its
 * own public and chip blocks; d0 = 0 / d1 = 0 let it load S:ahxWaves.Location if present, else compute the waves;
 * d1 = 1 for a v0 module (byte 3 == 0, no filters). The a2 callback sets the CIA timer; the table base is the image
 * (the player finds itself by pc, a2 is not returned by InitPlayer: Hippo's own test harness passes it in a2/a3). */
static int hp_ahx_init(hp_state* s) {
    uint32_t d[5] = {0, s->module[3] == 0 ? 1u : 0u, 0, 0, 0};
    void* a[6] = {0, 0, (void*)(uintptr_t)hp_ahx_cb /* via an integer: ISO C has no function-to-object pointer cast */, 0, 0, 0};
    int ne;
    hp_ahx_timer = 0;
    if (hp_call(g_player->init_entry, d, a, &ne) != 0) {
        return 0; /* d0 != 0: AllocMem failed, nothing to free */
    }
    d[1] = 0;
    a[0] = s->module;
    a[2] = 0;
    if (hp_call(g_player->init_entry + 4, d, a, &ne) != 0) { /* InitModule: d0 != 0 = bad module */
        hp_end_calls();
        return 0;
    }
    d[0] = s->song;
    hp_call(g_player->init_entry + 8, d, a, &ne); /* InitSubSong, calls the tempo callback */
    g_d2 = hp_ahx_timer;
    return 1;
}

static void hp_stop(hp_state* s) {
    if (s->playing && g_owner == s) {
        hp_irq_remove(s);
        hp_end_calls();
        hp_silence();
        g_owner = NULL;
    }
    s->playing = 0;
}

static void hp_close(void* state);

/* TFMX: the song `mdat.<name>` has its samples in `smpl.<name>` beside it (the pattern of eupmini read_bank; three
 * spellings: as is, lower, upper prefix). A fully-loaded library copy (CONTENT_COMPANIONS) is not wired, see the report. */
static int hp_load_smpl(hp_state* s, const sel_host* host, const char* path) {
    const char* slash = path != NULL ? strrchr(path, '/') : NULL;
    const char* base = slash != NULL ? slash + 1 : path;
    char full[1100];
    unsigned pass;
    if (base == NULL || strlen(path) >= sizeof full || strlen(base) < 5u || strchr(base, '.') == NULL) {
        return 0;
    }
    for (pass = 0; pass < 3u; pass++) {
        static const char* const pre[3] = {"smpl", "smpl", "SMPL"};
        FILE* f;
        long len;
        strcpy(full, path);
        memcpy(full + (base - path), pre[pass], 4);
        f = fopen(full, "rb");
        if (f == NULL) {
            continue;
        }
        if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
            s->smpl = (uint8_t*)host->mem_alloc(host, (size_t)len, SEL_MEM_SAMPLE);
            if (s->smpl != NULL && fread(s->smpl, 1, (size_t)len, f) == (size_t)len) {
                s->smpl_size = (size_t)len;
                fclose(f);
                return 1;
            }
        }
        fclose(f);
        return 0;
    }
    return 0;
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
        hp_close(s);
        return NULL;
    }
    memcpy(s->module, src->data, src->size);
    if ((g_player->flags & HP_F_CHIP) != 0u) {
        s->image = (uint8_t*)host->mem_alloc(host, g_code_size, SEL_MEM_SAMPLE);
        if (s->image == NULL) {
            hp_close(s);
            return NULL;
        }
        memcpy(s->image, g_code, g_code_size);
    }
    if ((g_player->flags & HP_F_COMPANION) != 0u && !hp_load_smpl(s, host, src->path)) {
        hp_close(s);
        return NULL;
    }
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
        if (s->module != NULL) {
            host->mem_free(host, s->module);
        }
        if (s->work != NULL) {
            host->mem_free(host, s->work);
        }
        if (s->image != NULL) {
            host->mem_free(host, s->image);
        }
        if (s->smpl != NULL) {
            host->mem_free(host, s->smpl);
        }
        if (s->buf != NULL) {
            host->mem_free(host, s->buf);
        }
        host->mem_free(host, s);
    }
}

static uintptr_t hp_arg(hp_state* s, uint8_t kind) {
    switch (kind) {
    case HP_ARG_MODULE: return (uintptr_t)s->module;
    case HP_ARG_SIZE: return s->size;
    case HP_ARG_BASE: return (uintptr_t)g_run;
    case HP_ARG_SAMPLES: return (uintptr_t)s->smpl;
    case HP_ARG_SONG: return s->song;
    case HP_ARG_RATE: return 20u;
    case HP_ARG_BUFFER: return (uintptr_t)s->buf;
    case HP_ARG_VOLUME: return (uintptr_t)(s->work + 0);
    case HP_ARG_SONGEND: return (uintptr_t)(s->work + 2);
    case HP_ARG_POSITION: return (uintptr_t)(s->work + 4);
    case HP_ARG_MAXPOS: return (uintptr_t)(s->work + 6);
    case HP_ARG_SCOPE: return (uintptr_t)(s->work + 8);
#ifdef __m68k__
    case HP_ARG_DMAWAIT: return (uintptr_t)hp_dmawait;
#endif
    default: return 0;
    }
}

static int hp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    hp_state* s = (hp_state*)state;
    void* a[6];
    uint32_t d[5] = {0, 0, 0, 0, 0};
    int ne = 0, bad;
    int32_t rc;
    unsigned i;
    (void)rate;
    (void)voices;
    hp_stop(s);
    if (g_owner != NULL) {
        hp_stop(g_owner);
    }
    memset(s->work, 0, HP_WORK);
    s->work[1] = 0x40; /* volume word 0x0040, big-endian */
    s->song = subsong;
    g_run = s->image != NULL ? s->image : g_code;
    if (s->buf == NULL && (g_player->flags & HP_F_SELF) != 0u) {
        s->buf = (uint8_t*)s->host->mem_alloc(s->host, HP_BUFFER, SEL_MEM_SAMPLE);
        if (s->buf == NULL) {
            return 0;
        }
        memset(s->buf, 0, HP_BUFFER);
    }
    d[0] = (uint32_t)hp_arg(s, g_player->d0);
    for (i = 0; i < 4; i++) {
        d[i + 1] = (uint32_t)hp_arg(s, g_player->d[i]);
    }
    for (i = 0; i < 6; i++) {
        a[i] = (void*)hp_arg(s, g_player->a[i]);
    }
    if ((g_player->flags & HP_F_AHX) != 0u) {
        if (!hp_ahx_init(s)) {
            return 0;
        }
        goto started;
    }
    rc = hp_call(g_player->init_entry, d, a, &ne);
    bad = g_player->error_is_z ? ne != 0 : (g_player->flags & HP_F_OKNZ) != 0u ? rc == 0 : rc != 0;
    if ((g_player->flags & HP_F_NOERR) == 0u && bad) {
        return 0;
    }
started:
    s->playing = 1;
    s->paused = 0;
    g_owner = s;
    if ((g_player->flags & HP_F_CIA) != 0u) {
        if (!hp_cia_add(s, g_d2)) {
            g_owner = NULL;
            s->playing = 0;
            if ((g_player->flags & HP_F_AHX) != 0u) {
                hp_end_calls();
            }
            return 0;
        }
    } else if (g_player->play_entry != HP_NO_ENTRY) {
        hp_irq_add(s);
    }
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
    g_code_size = code_size;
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
