/* I1521a-HVSCCHIP: SID model from synthetic PSID/RSID headers. I1521a-HVSCONLINE: sel_library_chip_fill, the play-time chip.* write of
 * an online HVSC song (engine chip_fill_writeback), writes once and leaves a sticker that holds the value alone. */
#include "sid_chips.h"
#include "db/db.h"
#include <selecta/host.h>
#include <selecta/machine.h>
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
    {
        sel_library* lib = sel_library_open(sel_host_default(), sel_machine_fake("a060"), 0, ":memory:");
        const char* key = "hvsc:MUSICIANS/H/Hubbard_Rob/Commando.sid";
        char v[16];

        check(lib != NULL, "open");
        if (lib != NULL) {
            check(sel_library_chip_fill(lib, key, "MOS 6581", "", 985248u) == 2, "fill writes");
            check(sel_library_sticker_get(lib, key, "chip.MOS 6581", v, sizeof v) && strcmp(v, "985248") == 0, "sticker value");
            check(!sel_library_sticker_get(lib, key, "chip.", v, sizeof v), "empty second chip skipped");
            check(sel_library_chip_fill(lib, key, "MOS 6581", NULL, 985248u) == 1, "second play writes nothing");
            check(sel_library_chip_fill(lib, key, "MOS 6581", "MOS 8580", 985248u) == 2, "new chip writes");
            check(sel_library_sticker_get(lib, key, "chip.MOS 8580", v, sizeof v) && strcmp(v, "985248") == 0, "second sticker");
            sel_library_close(lib);
        }
    }
    if (fails == 0) {
        printf("library_sid_chips_ok\n");
    }
    return fails != 0;
}
