/* I1521a-VGMCHIP: see vgm_chips.h. Header layout: VGM file format spec 1.71, clock fields at fixed offsets. */
#include "vgm_chips.h"
#include <miniz.h>
#include <stdlib.h>
#include <string.h>

typedef struct vgm_chip_def {
    const char* name;
    uint16_t off;
} vgm_chip_def;

static const vgm_chip_def g_chips[SEL_VGM_CHIP_N] = {
    {"SN76489", 0x0C}, {"YM2413", 0x10}, {"YM2612", 0x2C}, {"YM2151", 0x30}, {"SegaPCM", 0x38}, {"RF5C68", 0x40},
    {"YM2203", 0x44}, {"YM2608", 0x48}, {"YM2610", 0x4C}, {"YM3812", 0x50}, {"YM3526", 0x54}, {"Y8950", 0x58},
    {"YMF262", 0x5C}, {"YMF278B", 0x60}, {"YMF271", 0x64}, {"YMZ280B", 0x68}, {"RF5C164", 0x6C}, {"PWM", 0x70},
    {"AY8910", 0x74}, {"GB DMG", 0x80}, {"NES APU", 0x84}, {"MultiPCM", 0x88}, {"uPD7759", 0x8C}, {"OKIM6258", 0x90},
    {"OKIM6295", 0x98}, {"K051649", 0x9C}, {"K054539", 0xA0}, {"HuC6280", 0xA4}, {"C140", 0xA8}, {"K053260", 0xAC},
    {"Pokey", 0xB0}, {"QSound", 0xB4}, {"SCSP", 0xB8}, {"WonderSwan", 0xC0}, {"VSU", 0xC4}, {"SAA1099", 0xC8},
    {"ES5503", 0xCC}, {"ES5506", 0xD0}, {"X1-010", 0xD8}, {"C352", 0xDC}, {"GA20", 0xE0},
};

#define VGM_UNPACK_MAX (16u * 1024u * 1024u)

static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

const char* sel_vgm_chip_name(uint32_t i) {
    return i < SEL_VGM_CHIP_N ? g_chips[i].name : "";
}

/* Gzip member header (RFC 1952) to the start of the deflate stream; 0 when it is not one. */
static size_t gzip_body(const uint8_t* d, size_t n) {
    size_t p = 10u;

    if (n < 18u || d[0] != 0x1F || d[1] != 0x8B || d[2] != 8u) {
        return 0;
    }
    if (d[3] & 4u) { /* FEXTRA */
        if (p + 2u > n) return 0;
        p += 2u + ((size_t)d[p] | (size_t)d[p + 1u] << 8);
    }
    if (d[3] & 8u) { /* FNAME */
        while (p < n && d[p++] != 0) {}
    }
    if (d[3] & 16u) { /* FCOMMENT */
        while (p < n && d[p++] != 0) {}
    }
    if (d[3] & 2u) p += 2u; /* FHCRC */
    return p < n - 8u ? p : 0;
}

uint32_t sel_vgm_chips(const uint8_t* data, size_t size, uint32_t clocks[SEL_VGM_CHIP_N]) {
    uint8_t* heap = NULL;
    uint32_t used = 0;
    uint32_t end, i;
    size_t body;

    memset(clocks, 0, SEL_VGM_CHIP_N * sizeof clocks[0]);
    if (data == NULL) {
        return 0;
    }
    body = gzip_body(data, size);
    if (body != 0) {
        size_t out = 0;

        if (rd32(data + size - 4u) > VGM_UNPACK_MAX) {
            return 0;
        }
        heap = tinfl_decompress_mem_to_heap(data + body, size - body - 8u, &out, 0);
        if (heap == NULL) {
            return 0;
        }
        data = heap;
        size = out;
    }
    if (size >= 0x40u && memcmp(data, "Vgm ", 4) == 0) {
        /* Before 1.50 there is no data offset field and the header is 0x40 bytes; an offset of 0 means the same. */
        end = rd32(data + 0x08) >= 0x150u && rd32(data + 0x34) != 0 ? 0x34u + rd32(data + 0x34) : 0x40u;
        for (i = 0; i < SEL_VGM_CHIP_N; i++) {
            uint32_t off = g_chips[i].off;
            uint32_t clk;

            if (off + 4u > end || off + 4u > size) {
                continue;
            }
            clk = rd32(data + off) & 0x3FFFFFFFu; /* bit 30 = second chip, bit 31 = chip variant flag */
            if (clk != 0) {
                clocks[i] = clk;
                used++;
            }
        }
    }
    free(heap);
    return used;
}
