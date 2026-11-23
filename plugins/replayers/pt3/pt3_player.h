/* Pro Tracker 3 / Vortex Tracker II player (I421a1): sequencer for .pt3 modules, chip sound by Ayumi. */
#ifndef SEL_PT3_PLAYER_H
#define SEL_PT3_PLAYER_H

#include "ayumi.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct pt3_chan {
    uint32_t stream; /* offset of the next cell in the module */
    int wait, skip;  /* rows until the next cell, rows after each cell */
    int on, note, smp, orn, sp, op, env_on, vol;
    int tacc, nacc, eacc, aslide;
    int slide, slide_step, slide_delay, slide_cnt, porta;
    int vib_on, vib_off, vib_cnt, vib_phase;
} pt3_chan;

typedef struct pt3_player {
    const uint8_t* d; /* the module, owned by the caller for the player's lifetime */
    size_t size;
    int ver, delay, dcnt, pos, loop_pos, ended, noise_base;
    int env_base, env_slide, env_step, env_delay, env_cnt, shape;
    uint32_t pat_tab;
    uint16_t tab[96];
    pt3_chan ch[3];
    struct ayumi ay;
    double per_tick, owed;
} pt3_player;

/* 1 when the data looks like a PT3 module whose header and position list lie inside it. */
int pt3_check(const uint8_t* data, size_t size);
int pt3_player_start(pt3_player* p, const uint8_t* data, size_t size, int rate);
/* Ticks (50 Hz) to the first end of the position list, capped at one hour. */
uint32_t pt3_player_count_ticks(pt3_player* p);
void pt3_player_skip(pt3_player* p, uint32_t ticks);
uint32_t pt3_player_render(pt3_player* p, int16_t* out, uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif
