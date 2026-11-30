/* Shared adapter for the Hippo native players, see hn_common.h. Compiled into each Players/sel_<name> module. */
#include "hn_common.h"

#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <string.h>

enum { HN_WORK_SIZE = 4096 }; /* scratch the player is pointed at: words, null sample, scope dummy; UNMEASURED */
enum { HN_NREG = 14 }; /* d0-d3, a0-a5, d4, d5, d6, a6 */
enum { HN_STACK_BYTES = 24 };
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
    void *dos, *gfx;
    const char* fname; /* DOS path handed to init (HN_F_FILE) */
    uint8_t* comp; /* companion file bytes (HN_F_COMPANION) */
    uint32_t spooled; /* fname is our T: spool file */
    sel_tag meta[1];
} hn_inst;

static hn_inst* g_owner;
static const uint16_t g_nostack[HN_STACK_BYTES / 2]; /* zero stack words for entries that take none */

#ifdef __m68k__
/* Calls code+entry with d0-d3, a0-a5, d4, d5, d6, a6 loaded from r[0..13] and 24 bytes of stack words copied from stk
 * (first word at the lowest address, caller pops), and stores d0 back into r[0]. The call is an rts to the target so
 * that a6/d5/d6 reach the callee untouched; blk is kept on the stack. */
static void hn_call(const hn_desc* d, uint32_t entry, uint32_t* r, const uint16_t* stk) {
    register uint32_t* blk __asm__("d6") = r;
    register uint32_t tgt __asm__("d7") = (uint32_t)(uintptr_t)(d->code + entry);
    register const uint16_t* sp3 __asm__("a3") = stk;
    __asm__ volatile("movem.l %%d2-%%d7/%%a2-%%a6,-(%%sp)\n\t"
                     "move.l %%d6,-(%%sp)\n\t"
                     "lea 24(%%a3),%%a6\n\t"
                     "moveq #11,%%d5\n"
                     "7:\n\t"
                     "move.w -(%%a6),-(%%sp)\n\t"
                     "dbf %%d5,7b\n\t"
                     "pea 8f(%%pc)\n\t"
                     "move.l %%d7,-(%%sp)\n\t"
                     "move.l %%d6,%%a6\n\t"
                     "movem.l (%%a6),%%d0-%%d3/%%a0-%%a5\n\t"
                     "move.l 40(%%a6),%%d4\n\t"
                     "move.l 44(%%a6),%%d5\n\t"
                     "move.l 48(%%a6),%%d6\n\t"
                     "move.l 52(%%a6),%%a6\n\t"
                     "rts\n"
                     "8:\n\t"
                     "lea 24(%%sp),%%sp\n\t"
                     "move.l (%%sp)+,%%a6\n\t"
                     "move.l %%d0,(%%a6)\n\t"
                     "movem.l (%%sp)+,%%d2-%%d7/%%a2-%%a6"
                     : "+d"(blk), "+d"(tgt), "+a"(sp3)
                     :
                     : "memory", "cc", "d0", "d1", "a0", "a1");
}

/* Calls LVO lvo of library base (negative offset from the base, the jump vector is jsr'd directly) with d0/d1/d2/d3/a1. */
static uint32_t hn_lvo(void* base, int lvo, uint32_t v0, uint32_t v1, uint32_t v2, uint32_t v3, const void* a1v) {
    register uint32_t d0 __asm__("d0") = v0;
    register uint32_t d1 __asm__("d1") = v1;
    register uint32_t d2 __asm__("d2") = v2;
    register uint32_t d3 __asm__("d3") = v3;
    register const void* a1 __asm__("a1") = a1v;
    register void* a6 __asm__("a6") = base;
    register char* a0 __asm__("a0") = (char*)base + lvo;
    __asm__ volatile("jsr (%%a0)" : "+d"(d0), "+d"(d1), "+d"(d2), "+d"(d3), "+a"(a1), "+a"(a6), "+a"(a0) : : "memory", "cc");
    return d0;
}
static void* hn_openlib(const char* name) { /* exec OpenLibrary -552, ExecBase at absolute 4 */
    return (void*)(uintptr_t)hn_lvo(*(void* volatile*)4, -552, 0, 0, 0, 0, name);
}
static void hn_closelib(void* b) { /* exec CloseLibrary -414 */
    if (b != NULL) hn_lvo(*(void* volatile*)4, -414, 0, 0, 0, 0, b);
}
/* Writes the song buffer to a T: file (dos Open -30 mode 1006, Write -48, Close -36); 0 on failure. */
static int hn_spool(void* dos, const char* name, const uint8_t* data, size_t size) {
    uint32_t fh = hn_lvo(dos, -30, 0, (uint32_t)(uintptr_t)name, 1006, 0, NULL);
    uint32_t n;
    if (fh == 0) return 0;
    n = hn_lvo(dos, -48, 0, fh, (uint32_t)(uintptr_t)data, (uint32_t)size, NULL);
    hn_lvo(dos, -36, 0, fh, 0, 0, NULL);
    return n == (uint32_t)size;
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
        hn_call(s->d, s->d->play_off, r, g_nostack);
    }
    return 0; /* Z set: let the server chain continue */
}
#else
static void hn_call(const hn_desc* d, uint32_t entry, uint32_t* r, const uint16_t* stk) {
    (void)d;
    (void)entry;
    (void)stk;
    r[0] = 0; /* host build: no 68k player to call */
}
static void hn_vb_add(hn_inst* s, int add) {
    (void)s;
    (void)add;
}
static uint32_t hn_lvo(void* base, int lvo, uint32_t v0, uint32_t v1, uint32_t v2, uint32_t v3, const void* a1v) {
    (void)base; (void)lvo; (void)v0; (void)v1; (void)v2; (void)v3; (void)a1v;
    return 0; /* host build: no AmigaOS libraries (the open fails, so HN_F_FILE modules do not load) */
}
static void* hn_openlib(const char* name) { (void)name; return NULL; }
static void hn_closelib(void* b) { (void)b; }
static int hn_spool(void* dos, const char* name, const uint8_t* data, size_t size) {
    (void)dos; (void)name; (void)data; (void)size;
    return 0;
}
#endif

/* Adds the load address to every absolute long the blob holds (assembled at base 0; table from relocs.py). Once per module
 * load: the blob is a static array, so it stays where it is. Byte-wise so odd offsets work on a 68000; CacheClearU (exec -636) after. */
static int g_relocated;
static void hn_reloc(const hn_desc* d) {
    uint32_t i, base = (uint32_t)(uintptr_t)d->code;
    if (d->relocs == NULL || g_relocated) return;
    for (i = 0; i < *d->nrelocs; i++) {
        uint8_t* p = d->code + d->relocs[i];
        uint32_t v = ((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]) + base;
        p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
    }
    g_relocated = 1;
    hn_lvo(*(void* volatile*)4, -636, 0, 0, 0, 0, NULL);
}

#ifdef __m68k__
/* Role 'X': Hippo's dmawait routine (puu016.s), registers preserved: waits about 12 raster lines for Paula DMA. */
extern void hn_dmawait(void) __asm__("hn_dmawait"); /* asm label: m68k-amigaos prefixes C symbols with _ */
__asm__(".text\n.even\n.globl hn_dmawait\nhn_dmawait:\n movem.l %d0-%d1,-(%sp)\n moveq #11,%d1\n"
        "1: move.b 0xdff006,%d0\n2: cmp.b 0xdff006,%d0\n beq.b 2b\n dbf %d1,1b\n movem.l (%sp)+,%d0-%d1\n rts\n");
#define HN_DMAWAIT ((uint32_t)(uintptr_t)hn_dmawait)
/* Roles 'Y' and 'Z': channel allocate (d0 = 0 = ok, Z set) and free stubs; Selecta already owns Paula. */
extern void hn_allocstub(void) __asm__("hn_allocstub"); /* asm label: m68k-amigaos prefixes C symbols with _ */
extern void hn_freestub(void) __asm__("hn_freestub"); /* asm label: m68k-amigaos prefixes C symbols with _ */
__asm__(".text\n.even\n.globl hn_allocstub\nhn_allocstub:\n moveq #0,%d0\n rts\n.globl hn_freestub\nhn_freestub:\n rts\n");
#define HN_ALLOCSTUB ((uint32_t)(uintptr_t)hn_allocstub)
#define HN_FREESTUB ((uint32_t)(uintptr_t)hn_freestub)
#else
#define HN_DMAWAIT 0u
#define HN_ALLOCSTUB 0u
#define HN_FREESTUB 0u
#endif

/* Sample format code of a buffer by magic: 1 IFF 8SVX, 2 AIFF, 3 WAV, 4 anything else (mp3). */
static uint32_t hn_format(const uint8_t* p, size_t n) {
    if (n >= 12 && memcmp(p, "FORM", 4) == 0) return memcmp(p + 8, "AIF", 3) == 0 ? 2u : 1u;
    if (n >= 12 && memcmp(p, "RIFF", 4) == 0) return 3u;
    return 4u;
}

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
    case 'B': return (uint32_t)(uintptr_t)s->dos;
    case 'E': return (uint32_t)(uintptr_t)s->gfx;
    case 'Q': return (uint32_t)(uintptr_t)s->comp;
    case 'F': return (uint32_t)(uintptr_t)s->fname;
    case 'T': return (uint32_t)(uintptr_t)s->d->id;
    case 'K': return hn_format(s->module, s->module_size);
    case 'Y': return HN_ALLOCSTUB;
    case 'Z': return HN_FREESTUB;
    default: return (c >= '0' && c <= '9') ? (uint32_t)(c - '0') : 0;
    }
}

/* Reads the companion beside src->path (path + ext, then path with its extension replaced by ext) into a host buffer of at
 * least `min` bytes, zero filled past the file; a zero buffer when none opens (remote song, no path). dos Open -30 mode 1005,
 * Seek -66 (returns the old position, so end then start gives the size), Read -42, Close -36. NULL only when allocation fails. */
static uint8_t* hn_load_companion(const hn_inst* s, const char* path) {
    char nm[256];
    uint8_t* buf;
    uint32_t fh = 0, size = 0, k;
    size_t pl = path != NULL ? strlen(path) : 0, el = strlen(s->d->comp_ext), dot;
    for (k = 0; k < 2 && s->dos != NULL && path != NULL && fh == 0; k++) {
        dot = pl;
        if (k == 1) {
            while (dot > 0 && path[dot - 1] != '.' && path[dot - 1] != '/' && path[dot - 1] != ':') dot--;
            if (dot == 0 || path[dot - 1] != '.') break;
            dot--;
        }
        if (dot + el + 1 > sizeof nm) continue;
        memcpy(nm, path, dot);
        memcpy(nm + dot, s->d->comp_ext, el + 1);
        fh = hn_lvo(s->dos, -30, 0, (uint32_t)(uintptr_t)nm, 1005, 0, NULL);
    }
    if (fh != 0) {
        hn_lvo(s->dos, -66, 0, fh, 0, 1, NULL);
        size = hn_lvo(s->dos, -66, 0, fh, 0, (uint32_t)-1, NULL);
        if (size > (1u << 20)) size = 0;
    }
    buf = (uint8_t*)s->host->mem_alloc(s->host, size > s->d->comp_min ? size : s->d->comp_min, SEL_MEM_SAMPLE);
    if (buf != NULL) {
        memset(buf, 0, size > s->d->comp_min ? size : s->d->comp_min);
        if (fh != 0 && hn_lvo(s->dos, -42, 0, fh, (uint32_t)(uintptr_t)buf, size, NULL) != size) {
            memset(buf, 0, size); /* short read: behave as no companion */
        }
    }
    if (fh != 0) hn_lvo(s->dos, -36, 0, fh, 0, 0, NULL);
    return buf;
}

static void stop(hn_inst* s) {
    if (s->vb_on) {
        hn_vb_add(s, 0);
        s->vb_on = 0;
    }
    if (s->playing && g_owner == s) {
        if (s->d->end_off != HN_NONE) {
            uint32_t r[HN_NREG] = {0};
            hn_call(s->d, s->d->end_off, r, g_nostack);
        }
        g_owner = NULL;
    }
    s->playing = 0;
}

static const char g_spool_name[] = "T:selecta_hn_spool.tmp";

/* Frees what HN_F_FILE took at open: libraries, and the spool file after the player process has exited (end entry). */
static void file_release(hn_inst* s) {
    if (s->spooled && s->dos != NULL) {
        hn_lvo(s->dos, -72, 0, (uint32_t)(uintptr_t)g_spool_name, 0, 0, NULL); /* dos DeleteFile */
        s->spooled = 0;
    }
    hn_closelib(s->gfx);
    hn_closelib(s->dos);
    s->gfx = s->dos = NULL;
}

/* Builds the init stack words from the descriptor's stack string (see hn_common.h). */
static void build_stack(const hn_inst* s, uint16_t* out) {
    const char* p = s->d->stack;
    size_t n = 0;
    memset(out, 0, HN_STACK_BYTES);
    while (p != NULL && *p != '\0' && n < HN_STACK_BYTES / 2) {
        if (*p == 'w' && p[1] != '\0') {
            out[n++] = (uint16_t)role_value(s, p[1]);
            p += 2;
        } else if (n + 2 <= HN_STACK_BYTES / 2) {
            uint32_t v = role_value(s, *p++);
            out[n++] = (uint16_t)(v >> 16);
            out[n++] = (uint16_t)v;
        } else {
            break;
        }
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info, const hn_desc* d) {
    hn_inst* s;
    if (src == NULL) { /* the engine ran d->probe (YES, or UNSURE by file name) before opening */
        return NULL;
    }
    hn_reloc(d);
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
    if (d->flags & HN_F_FILE) { /* the player reads the file itself through DOS: it needs a path, opened libraries */
        s->dos = hn_openlib("dos.library");
        s->gfx = hn_openlib("graphics.library");
        if (src->stream != NULL || s->dos == NULL || s->gfx == NULL) {
            goto fail;
        }
        if (src->path != NULL) {
            s->fname = src->path;
        } else if (hn_spool(s->dos, g_spool_name, src->data, src->size)) {
            s->fname = g_spool_name;
            s->spooled = 1;
        } else {
            goto fail;
        }
    }
    if (d->flags & HN_F_COMPANION) {
        s->dos = hn_openlib("dos.library"); /* NULL on the host: the zero buffer */
        s->comp = hn_load_companion(s, src->path);
        hn_closelib(s->dos);
        s->dos = NULL;
        if (s->comp == NULL) {
            goto fail;
        }
    }
    s->meta[0].tag = SEL_TAG_END;
    info->voice_count = d->voices;
    info->subsong_count = 1;
    info->default_subsong = 0;
    return s;
fail:
    file_release(s);
    if (s->comp != NULL) host->mem_free(host, s->comp);
    host->mem_free(host, s->module);
    host->mem_free(host, s->work);
    host->mem_free(host, s);
    return NULL;
}

static int rp_start_impl(hn_inst* s) {
    uint32_t r[HN_NREG];
    uint16_t stk[HN_STACK_BYTES / 2];
    int i;
    stop(s);
    if (g_owner != NULL) {
        stop(g_owner);
    }
    memset(s->work, 0, HN_WORK_SIZE);
    s->work[W_VOL + 1] = 64;
    s->work[W_RUN] = 1; /* role U: DigiBooster16 plays while this byte is non-zero */
    if (s->d->pre_off != 0) { /* sampleplayer6 ahinfo: all registers 0 = Paula */
        uint32_t z[HN_NREG] = {0};
        hn_call(s->d, s->d->pre_off, z, g_nostack);
    }
    for (i = 0; i < HN_NREG; i++) {
        r[i] = role_value(s, s->d->init_regs[i]);
    }
    build_stack(s, stk);
    hn_call(s->d, s->d->init_off, r, stk);
    if ((int32_t)r[0] < 0) { /* Hippo convention where documented: d0 = -1 is an error; others return 0 or a count */
        return 0;
    }
    if (s->d->vol_off != 0) {
        uint32_t v[HN_NREG] = {0};
        v[0] = 64;
        hn_call(s->d, s->d->vol_off, v, g_nostack);
    }
    s->node[0] = s->node[1] = 0;
    s->type = 2; /* NT_INTERRUPT */
    s->pri = 0;
    s->name = s->d->id;
    s->is_data = s;
#ifdef __m68k__
    s->is_code = (void*)(uintptr_t)hn_vb_code /* via an integer: ISO C has no function-to-object pointer cast */;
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
        file_release(s);
        if (s->comp != NULL) host->mem_free(host, s->comp);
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
        hn_call(s->d, paused ? s->d->stop_off : s->d->cont_off, r, g_nostack);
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
    set(&g_hooks[n++], SEL_RP_KIND, SEL_RP_KIND_HW);
    set(&g_hooks[n], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t)d->id);
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
