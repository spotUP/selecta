/* I1521a-HVSCCHIP: see sid_chips.h. PSID v2+ header: big-endian flags word at 0x76, bits 4-5 = SID model of the first SID. */
#include "sid_chips.h"
#include <string.h>

unsigned sel_sid_chips(const uint8_t* d, size_t n, const char* out[2]) {
    unsigned model;

    if (n < 0x78 || (memcmp(d, "PSID", 4) != 0 && memcmp(d, "RSID", 4) != 0) || d[4] != 0 || d[5] < 2) {
        return 0;
    }
    model = (d[0x77] >> 4) & 3u;
    if (model == 1 || model == 3) {
        out[0] = "MOS 6581";
        if (model == 3) {
            out[1] = "MOS 8580";
            return 2;
        }
        return 1;
    }
    if (model == 2) {
        out[0] = "MOS 8580";
        return 1;
    }
    return 0;
}

/* Flags bits 2-3: 1 PAL, 2 NTSC, 3 both, 0 unknown. Only a pure NTSC tune reports the NTSC clock. */
uint32_t sel_sid_clock(const uint8_t* d, size_t n) {
    return n >= 0x78 && ((d[0x77] >> 2) & 3u) == 2 ? 1022727u : 985248u;
}
