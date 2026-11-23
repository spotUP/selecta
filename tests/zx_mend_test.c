/* SPDX-License-Identifier: GPL-3.0-or-later */
/* I1503: unit test for the zxtune mend helper (port of bbmp backends/mend.py) on synthetic damaged buffers. */
#include "song_mend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

int main(void) {
    size_t n = 0;
    uint8_t* r;

    /* ftc: padded by 3 + 256*5 zeros; wrong magic and other extensions are left alone */
    static const uint8_t ftc[16] = "Module: abcdefg";
    r = zx_mend("a.FTC", ftc, sizeof ftc, &n);
    CHECK(r != NULL && n == sizeof ftc + 3u + 256u * 5u && memcmp(r, ftc, sizeof ftc) == 0 && r[n - 1u] == 0);
    free(r);
    CHECK(zx_mend("a.ftc", (const uint8_t*)"Xodule: abcdefg", 16, &n) == NULL);
    CHECK(zx_mend("a.mod", ftc, sizeof ftc, &n) == NULL);

    /* ahx: names start at 16 and 3 zero bytes are expected (title + 2 instruments); the file holds one */
    {
        uint8_t h[24] = {'T', 'H', 'X'};
        h[5] = 16;
        h[12] = 2;
        h[16] = 'a';
        h[17] = 0;
        h[18] = 'b';
        r = zx_mend("x.ahx", h, 19, &n);
        CHECK(r != NULL && n == 21u && r[19] == 0 && r[20] == 0);
        free(r);
        CHECK(zx_mend("x.ahx", h, 24, &n) == NULL); /* already enough zeros */
    }

    /* sap: block 0x1000..0x1003 declares 4 bytes, file holds 2 */
    {
        uint8_t s[16];
        size_t k = 0;
        memcpy(s, "SAP\r\n\xff\xff", 7);
        k = 7;
        s[k++] = 0x00;
        s[k++] = 0x10;
        s[k++] = 0x03;
        s[k++] = 0x10;
        s[k++] = 1;
        s[k++] = 2;
        r = zx_mend("a.sap", s, k, &n);
        CHECK(r != NULL && n == k + 2u && r[k] == 0 && r[k + 1u] == 0);
        free(r);
        s[k++] = 3;
        s[k++] = 4;
        CHECK(zx_mend("a.sap", s, k, &n) == NULL); /* complete */
    }

    /* st11: bad noise and tone bits cleared, loop past the end dropped, rows past the pattern length zeroed */
    {
        size_t len = 3009u + 576u * 2u;
        uint8_t* b = (uint8_t*)calloc(len, 1u);
        b[3008] = 2;
        b[32] = 0x20;
        b[65] = 0xE0;
        b[128] = 40;
        b[129] = 5;
        b[3009 + 2 * 9] = 7;
        r = zx_mend("a.st11", b, len, &n);
        CHECK(r != NULL && n == len && r[32] == 0 && r[65] == 0 && r[128] == 0 && r[129] == 0 && r[3009 + 18] == 0);
        free(r);
        memset(b, 0, len);
        b[3008] = 2;
        CHECK(zx_mend("a.st11", b, len, &n) == NULL); /* nothing to mend */
        free(b);
    }

    puts(fails == 0 ? "zx_mend_ok" : "zx_mend_FAILED");
    return fails != 0;
}
