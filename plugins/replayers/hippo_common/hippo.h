/* HippoPlayer-68k vblank replayers as Amiga LoadSeg plugins (I1503H). One generic adapter (hippo.c) drives every
 * HippoPlayer `pl/` replayer that exposes the jump table `jmp init / jmp play / jmp end` and is called once per
 * vertical blank; the per-player facts (magic probe, init register contract, entry offsets) are one hp_player. HW
 * kind like kplayer: the replayer writes Paula itself, the engine hands the output over and only counts time. */
#ifndef SEL_HIPPO_H
#define SEL_HIPPO_H

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stddef.h>
#include <stdint.h>

/* The static player tables positionally set only their leading fields; trailing ones are 0 by design (0 = none), which
 * -Wextra flags as missing-field-initializers under the m68k GCC 6 build. */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#ifdef __cplusplus
extern "C" {
#endif

/* What an init register receives (the order each player's own test harness uses, `ifne test` block of its source). */
enum {
    HP_ARG_NONE = 0,
    HP_ARG_MODULE,   /* chip RAM copy of the song */
    HP_ARG_SIZE,     /* song length in bytes */
    HP_ARG_VOLUME,   /* address of a word, 0x40 = full */
    HP_ARG_SONGEND,  /* address of a word the replayer sets at song end */
    HP_ARG_SCOPE,    /* address of the 66-byte scope block (4 x 16 bytes of channel data + trigger byte) */
    HP_ARG_POSITION, /* address of a word, current position */
    HP_ARG_MAXPOS,   /* address of a word, song length in positions */
    HP_ARG_DMAWAIT,  /* address of a 68k routine that waits ~ 12 raster lines for the DMA, preserves d0/d1 */
    HP_ARG_BASE,     /* address of the replayer image (the glue's a3/a4/a6 base; the replayers read it only via pc) */
    HP_ARG_SAMPLES,  /* chip RAM copy of the companion sample file (TFMX smpl.*) */
    HP_ARG_SONG,     /* subsong number, 0 based */
    HP_ARG_RATE,     /* TFMX 7V mixing rate word (20 = the replayer's own test value, UNVERIFIED against Hippo's setting) */
    HP_ARG_BUFFER    /* zeroed chip RAM mixing buffer, HP_BUFFER bytes (TFMX 7V: 4096+1024) */
};
enum { HP_BUFFER = 4096 + 1024 };
/* hp_player.flags */
enum {
    HP_F_CHIP = 1,      /* the replayer is assembled for chip RAM (`code_c`, DMA data inside): run a chip RAM copy of the image */
    HP_F_NOERR = 2,     /* init reports nothing usable (d0 and flags undefined on return, the glue never checks) */
    HP_F_OKNZ = 4,      /* d0 != 0 is success (TFMX), else d0 == 0 is success */
    HP_F_SELF = 8,      /* the replayer drives itself from its own CIA/audio interrupt: no vblank server, no play entry */
    HP_F_AHX = 64,      /* AHX binary player: InitPlayer(+4), InitModule(+8), InitSubSong(+12), then Interrupt(+16) per CIA tick; end_entry = StopSong, KillPlayer is the entry after it; tempo arrives via the a2 callback */
    HP_F_CIA = 32,      /* play entry runs from CIA-B timer A at the tick count init returns in d2 (SonicArranger) */
    HP_F_COMPANION = 16 /* load the sibling `smpl.*` file of an `mdat.*` song into HP_ARG_SAMPLES */
};
enum { HP_NO_ENTRY = -1 };

typedef struct hp_player {
    const char* id;        /* plugin id and extension-free name, e.g. "fc14" */
    const char* module;    /* LoadSeg module name, e.g. "sel_fc14" */
    const char* extensions;
    uint32_t memory;       /* SEL_RP_MEMORY: assembled image size (vasm -Fbin, includes ds.b buffers) + AllocMem constants found in the source (I1503H-A5); excludes module data and stack, rig peak still UNMEASURED */
    int (*probe)(const uint8_t* data, size_t size, const char* name);
    uint8_t d0;            /* HP_ARG_* for d0, a0..a5 */
    uint8_t a[6];
    int8_t init_entry;     /* byte offsets into the jump table (4 per jmp), HP_NO_ENTRY when absent */
    int8_t play_entry;
    int8_t end_entry;
    uint8_t error_is_z;    /* init reports failure with the Z flag clear (bne error) instead of d0 */
    uint8_t flags;         /* HP_F_* (trailing fields: older tables leave them 0) */
    uint8_t d[4];          /* HP_ARG_* for d1..d4 */
} hp_player;

/* Static manifest tags (NAME..MEMORY); returns how many were written. Shared by the manifest unit and the adapter.
 * static inline (the hn_probe.h pattern): the Amiga manifest links only probe.c, hippo.c lives in the LoadSeg module. */
static inline size_t hp_static_hooks(const hp_player* p, sel_tag* t) {
    static const uint32_t tags[8] = {SEL_RP_NAME, SEL_RP_VERSION, SEL_RP_KIND, SEL_RP_EXTENSIONS,
                                     SEL_RP_PROBE, SEL_RP_MIN_CPU, SEL_RP_PRIORITY, SEL_RP_MEMORY};
    const uintptr_t values[8] = {(uintptr_t)p->id, 0x00010000, SEL_RP_KIND_HW, (uintptr_t)p->extensions,
                                 SEL_TAG_FN(p->probe), 68000,
                                 10, /* the native player outranks nuade on Amiga (design section 3) */
                                 p->memory};
    size_t i;
    for (i = 0; i < 8u; i++) {
        t[i].tag = tags[i];
        t[i].value = values[i];
    }
    return 8u;
}
/* The module-side plugin entry: `code` is the assembled replayer blob. */
const sel_tag* hp_entry(const hp_player* p, uint8_t* code, uint32_t code_size);

#ifdef __cplusplus
}
#endif

#endif
