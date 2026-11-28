/* Shared adapter for HippoPlayer-68k native players wrapped as Amiga LoadSeg plugins (I1503H).
 * Each player is a flat 68000 binary (vasm of third_party/<name>/<source>) with a jump table at its start. The adapter
 * mirrors plugins/replayers/kplayer: HW kind, SEL_ROUTE_HANDOVER, module and work memory in SEL_MEM_SAMPLE, one owner at
 * a time. kplayer's replayer drives itself from a CIA timer; the Hippo players are `play`-per-frame, so this adapter adds
 * a vertical blank interrupt server (exec AddIntServer) that calls the player's play entry at 50/60 Hz. */
#ifndef SEL_HN_COMMON_H
#define SEL_HN_COMMON_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

/* The static player tables positionally set only their leading fields; trailing ones are 0 by design (0 = none), which
 * -Wextra flags as missing-field-initializers under the m68k GCC 6 build. */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#ifdef __cplusplus
extern "C" {
#endif

#define HN_NONE 0xffffu /* no such jump table entry */

/* Register roles for the init call, one character per register slot d0 d1 d2 d3 a0 a1 a2 a3 a4 a5 d4 d5 d6 a6 (14 characters; a shorter string leaves the rest at 0):
 * M module address, L module length, V address of the main volume word (set to 64), S address of the song end word,
 * P address of a position/length word pair, N address of a zeroed chip "null sample", C address of a zeroed scope
 * buffer, X dmawait routine address (Hippo's, on the Amiga; W stays 0), U address of a run byte (1 playing, 0 paused),
 * A AHI flag 1, R mix rate 44100, D AHI mode id 0, 0-9 that number, - unused (0).
 * I1503H-C6 (sampleplayer6): B dos.library base, E graphics.library base (both opened by the adapter, flag HN_F_FILE),
 * F path of the song file (src->path, else a T: spool file written from the buffer and deleted at stop), T a name string,
 * K sample format code from the buffer magic (1 IFF 8SVX, 2 AIFF, 3 WAV, 4 mp3), Y allocate-channels stub (moveq #0,d0; rts),
 * Z free-channels stub (rts), Q (I1503H-C9 startrekker) address of the companion file loaded beside the song (flag HN_F_COMPANION),
 * or of a zero buffer of comp_min bytes when none exists. Stack string: items pushed so the first lands at the lowest address; a role character is
 * a long, 'w' followed by a role character is a word (value low 16 bits); at most 24 bytes. */
typedef struct hn_desc {
    const char* id;          /* plugin id and Players/sel_<id> module name */
    const char* exts;        /* comma separated extensions, no dots */
    uint8_t* code;           /* assembled player binary */
    const uint32_t* code_size;
    uint16_t init_off, play_off, end_off, stop_off; /* jump table offsets, HN_NONE when absent */
    const char* init_regs;   /* 10 or 11 role characters, see above */
    uint32_t voices;
    uint32_t min_cpu;
    uint32_t memory;         /* declared RAM peak: UNMEASURED, see report */
    int (*probe)(const uint8_t* data, size_t size, const char* name);
    uint32_t manifest_flags; /* extra SEL_RP_ flags value, 0 when none */
    uint16_t cont_off;       /* continue entry; 0 = none (offset 0 is always init). With stop_off set, pause calls stop/cont */
    uint16_t pre_off;        /* entry called once with all registers 0 before init (sampleplayer6 ahinfo); 0 = none */
    uint16_t vol_off;        /* entry called with d0 = 64 right after init (sampleplayer6 vol); 0 = none */
    const char* stack;       /* stack item roles for the init call, see above; NULL = none */
    uint32_t flags;          /* HN_F_ */
    const uint32_t* relocs;  /* offsets of absolute longs in the blob (assembled at base 0), from relocs.py; NULL = position independent */
    const uint32_t* nrelocs; /* entry count of relocs */
    const char* comp_ext;    /* HN_F_COMPANION: suffix of the companion file beside the song, e.g. ".nt" (I1503H-C9) */
    uint32_t comp_min;       /* HN_F_COMPANION: smallest companion buffer, zero filled when no file is found */
} hn_desc;
enum { HN_F_FILE = 1, HN_F_COMPANION = 2 }; /* init reads the song itself through a DOS path: open dos/graphics, keep the path (spool T: when absent) */

/* The plugin entry the module exports (SEL_PLUGIN_ENTRY) for descriptor d. */
const sel_tag* hn_entry(const hn_desc* d, uint32_t host_api);

#ifdef __cplusplus
}
#endif
#endif
