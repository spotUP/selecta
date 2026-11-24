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
    HP_ARG_DMAWAIT   /* address of a 68k routine that waits ~ 12 raster lines for the DMA, preserves d0/d1 */
};
enum { HP_NO_ENTRY = -1 };

typedef struct hp_player {
    const char* id;        /* plugin id and extension-free name, e.g. "fc14" */
    const char* module;    /* LoadSeg module name, e.g. "sel_fc14" */
    const char* extensions;
    uint32_t memory;       /* SEL_RP_MEMORY declared peak (UNMEASURED until a rig run, see the report) */
    int (*probe)(const uint8_t* data, size_t size, const char* name);
    uint8_t d0;            /* HP_ARG_* for d0, a0..a5 */
    uint8_t a[6];
    int8_t init_entry;     /* byte offsets into the jump table (4 per jmp), HP_NO_ENTRY when absent */
    int8_t play_entry;
    int8_t end_entry;
    uint8_t error_is_z;    /* init reports failure with the Z flag clear (bne error) instead of d0 */
} hp_player;

/* Static manifest tags (NAME..MEMORY); returns how many were written. Shared by the manifest unit and the adapter. */
size_t hp_static_hooks(const hp_player* p, sel_tag* t);
/* The module-side plugin entry: `code` is the assembled replayer blob. */
const sel_tag* hp_entry(const hp_player* p, uint8_t* code, uint32_t code_size);

#ifdef __cplusplus
}
#endif

#endif
