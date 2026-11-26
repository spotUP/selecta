/* I1521a-VGMCHIP: the chips a VGM header names, from synthetic headers (raw, gzip stored block, old version, truncated). */
#include "vgm_chips.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static int idx(const char* name) {
    uint32_t i;

    for (i = 0; i < SEL_VGM_CHIP_N; i++) {
        if (strcmp(sel_vgm_chip_name(i), name) == 0) return (int)i;
    }
    return -1;
}

int main(void) {
    uint8_t h[0x100];
    uint8_t gz[10 + 5 + sizeof h + 8];
    uint8_t junk[70];
    uint32_t c[SEL_VGM_CHIP_N];

    memset(h, 0, sizeof h);
    memcpy(h, "Vgm ", 4);
    put32(h + 0x08, 0x171);
    put32(h + 0x34, 0x100 - 0x34);
    put32(h + 0x0C, 3579545);
    put32(h + 0x2C, 7670454 | 0x40000000u); /* dual flag is masked */
    put32(h + 0x74, 1789773);
    check(sel_vgm_chips(h, sizeof h, c) == 3, "three chips");
    check(c[idx("SN76489")] == 3579545 && c[idx("YM2612")] == 7670454 && c[idx("AY8910")] == 1789773, "clocks");
    check(c[idx("YM2151")] == 0, "unused chip is 0");

    check(sel_vgm_chips(h, 0x70, c) == 2, "truncated header drops the field past the end");

    put32(h + 0x08, 0x110); /* 1.10: header is 0x40 bytes, the AY field is not part of it */
    check(sel_vgm_chips(h, sizeof h, c) == 2 && c[idx("AY8910")] == 0, "old version ignores later fields");

    put32(h + 0x08, 0x171);
    memset(gz, 0, sizeof gz);
    gz[0] = 0x1F;
    gz[1] = 0x8B;
    gz[2] = 8;
    gz[10] = 1; /* final stored block */
    gz[11] = (uint8_t)sizeof h;
    gz[12] = (uint8_t)(sizeof h >> 8);
    gz[13] = (uint8_t)~(uint8_t)sizeof h;
    gz[14] = (uint8_t)~(uint8_t)(sizeof h >> 8);
    memcpy(gz + 15, h, sizeof h);
    put32(gz + 15 + sizeof h + 4, sizeof h);
    check(sel_vgm_chips(gz, sizeof gz, c) == 3 && c[idx("YM2612")] == 7670454, "vgz");

    memset(junk, 'x', sizeof junk);
    memcpy(junk, "RIFF", 4);
    check(sel_vgm_chips(junk, sizeof junk, c) == 0, "not a vgm");
    check(sel_vgm_chips(NULL, 0, c) == 0, "null");
    check(idx("GA20") == 40, "chip count matches the table");
    if (fails == 0) printf("library_vgm_chips_ok\n");
    return fails != 0;
}
