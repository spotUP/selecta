/* AMIGA-GO-8C4F: libvgm codepage conversion backend for the Amiga (utils/StrUtils.h API).
 *
 * libvgm's utils only ship an iconv and a WinAPI backend. The bebbo toolchain carries newlib's iconv.h in sys-include
 * but no library defines iconv_open/iconv/iconv_close, and the toolchain's CMAKE_TRY_COMPILE_TARGET_TYPE
 * STATIC_LIBRARY turns FindIconv's "built in" probe into a compile-only check, so CMake used to pick the iconv backend
 * and the plugin failed to link. The libvgm plugin CMake turns UTIL_CHARSET_CONV off on the Amiga and adds this file
 * to vgm-utils instead.
 *
 * Conversions the players ask for: VGM GD3 tags "UTF-16LE" -> "UTF-8" (vgmplayer.cpp), GYM "CP1252" -> "UTF-8"
 * (gymplayer.cpp); also UTF-16BE, ISO-8859-1 and UTF-8 pass-through. S98's "CP932" (Shift-JIS) needs a 7k-entry
 * table and is refused (CPConv_Init returns 0x80); s98player.cpp then keeps its tags empty, as it does for any iconv
 * that lacks CP932. UTF-8 encoding reuses the ID3 reader's encoder (plugins/shared/stream/id3.h). */
#include <stdlib.h>
#include <string.h>

#include "stream/id3.h"
#include "utils/StrUtils.h"

enum { CPC_UTF16LE, CPC_UTF16BE, CPC_CP1252, CPC_LATIN1, CPC_UTF8 };

struct _codepage_conversion {
    int from;
};

static int cpc_same(const char* a, const char* b) {
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        char x = (*a >= 'a' && *a <= 'z') ? (char)(*a - 32) : *a;
        char y = (*b >= 'a' && *b <= 'z') ? (char)(*b - 32) : *b;
        if (x != y) {
            return 0;
        }
    }
    return *a == *b;
}

/* CP1252 0x80..0x9F; 0 = undefined in CP1252 (decoded as U+FFFD). */
static const uint16_t cp1252_hi[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,
    0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A,
    0x0153, 0,      0x017E, 0x0178};

UINT8 CPConv_Init(CPCONV** retCPC, const char* cpFrom, const char* cpTo) {
    CPCONV* cpc;
    int from;
    if (!cpc_same(cpTo, "UTF-8")) {
        return 0x80;
    }
    if (cpc_same(cpFrom, "UTF-16LE")) {
        from = CPC_UTF16LE;
    } else if (cpc_same(cpFrom, "UTF-16BE")) {
        from = CPC_UTF16BE;
    } else if (cpc_same(cpFrom, "CP1252") || cpc_same(cpFrom, "WINDOWS-1252")) {
        from = CPC_CP1252;
    } else if (cpc_same(cpFrom, "ISO-8859-1") || cpc_same(cpFrom, "LATIN1")) {
        from = CPC_LATIN1;
    } else if (cpc_same(cpFrom, "UTF-8")) {
        from = CPC_UTF8;
    } else {
        return 0x80;
    }
    cpc = (CPCONV*)malloc(sizeof(CPCONV));
    if (cpc == NULL) {
        return 0xFF;
    }
    cpc->from = from;
    *retCPC = cpc;
    return 0x00;
}

void CPConv_Deinit(CPCONV* cpc) {
    free(cpc);
}

/* Same contract as StrUtils-CPConv_IConv.c: inSize 0 = measure up to and including the terminator; *outStr NULL =
 * allocate; *outSize = bytes written. 0x00 ok, 0x10 output buffer too small (truncated), 0x80 invalid input. */
UINT8 CPConv_StrConvert(CPCONV* cpc, size_t* outSize, char** outStr, size_t inSize, const char* inStr) {
    const uint8_t* in = (const uint8_t*)inStr;
    int wide = cpc->from == CPC_UTF16LE || cpc->from == CPC_UTF16BE;
    int be = cpc->from == CPC_UTF16BE;
    size_t cap, o = 0, i = 0;
    UINT8 ret = 0x00;
    if (inSize == 0u) {
        if (wide) {
            while (in[inSize] != 0u || in[inSize + 1u] != 0u) {
                inSize += 2u;
            }
            inSize += 2u;
        } else {
            inSize = strlen(inStr) + 1u;
        }
    }
    if (*outStr == NULL) {
        cap = inSize * 3u + 1u; /* one UTF-16 unit or one byte -> at most 3 UTF-8 bytes; a surrogate pair -> 4 */
        *outStr = (char*)malloc(cap);
        if (*outStr == NULL) {
            *outSize = 0;
            return 0xFF;
        }
    } else {
        cap = *outSize;
    }
    while (i < inSize) {
        uint32_t cp;
        size_t before = o;
        if (wide) {
            if (i + 1u >= inSize) {
                ret = 0x80; /* odd trailing byte */
                break;
            }
            cp = sel_id3_u16(in + i, be);
            i += 2u;
            if (cp >= 0xD800u && cp < 0xDC00u && i + 1u < inSize) {
                uint32_t lo = sel_id3_u16(in + i, be);
                if (lo >= 0xDC00u && lo < 0xE000u) {
                    cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                    i += 2u;
                }
            }
            if (cp >= 0xD800u && cp < 0xE000u) {
                cp = 0xFFFDu; /* unpaired surrogate */
                ret = 0x80;
            }
        } else {
            cp = in[i++];
            if (cpc->from == CPC_CP1252 && cp >= 0x80u && cp < 0xA0u) {
                cp = cp1252_hi[cp - 0x80u] != 0u ? cp1252_hi[cp - 0x80u] : 0xFFFDu;
            } else if (cpc->from == CPC_UTF8) {
                if (o >= cap) {
                    ret = 0x10;
                    break;
                }
                (*outStr)[o++] = (char)cp;
                continue;
            }
        }
        sel_id3_put(*outStr, cap + 1u, &o, cp); /* +1: the encoder keeps a terminator byte this API does not need */
        if (o == before) {
            ret = 0x10;
            break;
        }
    }
    *outSize = o;
    return ret;
}
