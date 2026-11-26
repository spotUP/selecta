/* I1521a-HVSCCHIP: SID model of a PSID/RSID file for the Chip browse level. Stored as sticker "chip.<name>" = clock in Hz
 * (same scheme as vgm_chips.h). Needs file bytes; the HVSC catalogue sync has none, so the caller is a fetch/scan with bytes. */
#ifndef SEL_SID_CHIPS_H
#define SEL_SID_CHIPS_H
#include <stddef.h>
#include <stdint.h>

/* Writes up to 2 chip names ("MOS 6581", "MOS 8580") into out; returns how many (0: unknown, not a PSID/RSID, or header v1). */
unsigned sel_sid_chips(const uint8_t* d, size_t n, const char* out[2]);
/* CPU clock in Hz from the PSID v2+ clock flags: 1022727 for NTSC-only tunes, else 985248 (PAL; also for unknown/both). */
uint32_t sel_sid_clock(const uint8_t* d, size_t n);
#endif
