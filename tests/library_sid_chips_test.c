/* I1521a-HVSCCHIP: SID model from synthetic PSID/RSID headers. */
#include "sid_chips.h"
#include <stdio.h>
#include <string.h>

static int fails;

static unsigned run(const char* magic, int ver, int flags_lo, size_t n, const char* out[2]) {
    uint8_t h[0x7C];

    memset(h, 0, sizeof h);
    memcpy(h, magic, 4);
    h[5] = (uint8_t)ver;
    h[0x77] = (uint8_t)flags_lo;
    return sel_sid_chips(h, n, out);
}

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

int main(void) {
    const char* o[2] = {NULL, NULL};

    check(run("PSID", 2, 0x10, 0x7C, o) == 1 && strcmp(o[0], "MOS 6581") == 0, "6581");
    check(run("RSID", 3, 0x20, 0x7C, o) == 1 && strcmp(o[0], "MOS 8580") == 0, "8580");
    check(run("PSID", 2, 0x30, 0x7C, o) == 2 && strcmp(o[0], "MOS 6581") == 0 && strcmp(o[1], "MOS 8580") == 0, "both");
    check(run("PSID", 2, 0x00, 0x7C, o) == 0, "unknown");
    check(run("PSID", 1, 0x10, 0x7C, o) == 0, "v1 has no flags");
    check(run("PSID", 2, 0x10, 0x70, o) == 0, "truncated");
    check(run("MUS!", 2, 0x10, 0x7C, o) == 0, "not sid");
    {
        uint8_t h[0x7C];

        memset(h, 0, sizeof h);
        h[0x77] = 0x08;
        check(sel_sid_clock(h, sizeof h) == 1022727u, "ntsc clock");
        h[0x77] = 0x04;
        check(sel_sid_clock(h, sizeof h) == 985248u, "pal clock");
        h[0x77] = 0x0C;
        check(sel_sid_clock(h, sizeof h) == 985248u, "both clock is pal");
    }
    if (fails == 0) {
        printf("library_sid_chips_ok\n");
    }
    return fails != 0;
}
