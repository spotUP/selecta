/* TFMX song identification, ported from id_TFMX_PRO / id_TFMX7V in Hippo puu016.s (one channel-table walk; the
 * Pro test is "no type-3 channel seen", the 7V test the opposite). Checked line by line against id_TFMX7V (id_TFMX_PRO is the same walk, in a REM block) in I1503H-a5: bmi test fixed; no real module run: UNVERIFIED. */
#ifndef SEL_HP_TFMX_ID_H
#define SEL_HP_TFMX_ID_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { HP_TFMX_NONE = 0, HP_TFMX_PRO = 1, HP_TFMX_7V = 2 };

static inline uint32_t hp_tfmx_be16(const uint8_t* p) { return ((uint32_t)p[0] << 8) | p[1]; }

static inline int hp_tfmx_kind(const uint8_t* data, size_t size) {
    static const char* const ids[3] = {"tfmxsong", "TFMX-SONG", "TFMX_SONG"};
    uint32_t d0, base, d1 = 0, ch;
    int ok = 0, d3 = 0, loops;
    unsigned i;
    if (data == NULL || size < 0x1d4) {
        return HP_TFMX_NONE;
    }
    for (i = 0; i < 3u; i++) {
        if (memcmp(data, ids[i], strlen(ids[i])) == 0) {
            ok = 1;
        }
    }
    if (!ok) {
        return HP_TFMX_NONE;
    }
    d0 = hp_tfmx_be16(data + 0x100);
    base = ((uint32_t)hp_tfmx_be16(data + 0x1d0) << 16) | hp_tfmx_be16(data + 0x1d2);
    if (base == 0) {
        base = 0x800;
    }
    for (loops = 0; loops < 1024; loops++) {
        int16_t off = (int16_t)(uint16_t)((d0 << 4) & 0xffffu);
        uint32_t t, a;
        if (base + 8u > size || (int64_t)base + off < 0 || (uint64_t)base + (uint64_t)(int64_t)off + 8u > size) {
            break;
        }
        a = base + (uint32_t)(int32_t)off;
        if (hp_tfmx_be16(data + a) != 0xeffeu) {
            break;
        }
        t = (hp_tfmx_be16(data + a + 2) * 2u) & 0xffffu;
        if (t >= 10u) {
            t = 0;
            d3 = 0;
        }
        if (t == 0) {
            break;
        } else if (t == 2) { /* test */
            if (d1 == 0) {
                d1 = 0xffffu;
                d0 = (d0 + 1u) & 0xffffu;
                continue;
            } else if ((d1 & 0x8000u) != 0u) { /* bmi: any negative word = paired */
                d1 = hp_tfmx_be16(data + a + 6);
            }
            d1 = (d1 - 1u) & 0xffffu;
            d0 = hp_tfmx_be16(data + a + 4);
        } else if (t == 6) { /* probably not */
            d3 = -1;
            d0 = (d0 + 1u) & 0xffffu;
        } else { /* 4, 8: next */
            d0 = (d0 + 1u) & 0xffffu;
        }
    }
    ch = d3 != 0 ? HP_TFMX_7V : HP_TFMX_PRO;
    return (int)ch;
}
#endif
