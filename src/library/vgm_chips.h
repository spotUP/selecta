/* I1521a-VGMCHIP: which sound chips a VGM/VGZ file uses, from the clock fields of its header. Pure C99, no state.
 * Storage is the stickers table (name "chip.<Name>", value = clock in Hz), written through SEL_LIB_REQ_ANNOTATE by the
 * local scan; the Chip browse level reads the rows with name between "chip." and "chip/". */
#ifndef SELECTA_VGM_CHIPS_H
#define SELECTA_VGM_CHIPS_H

#include <stddef.h>
#include <stdint.h>

#define SEL_VGM_CHIP_N 41u

/* Fills clocks[SEL_VGM_CHIP_N] (0 = chip unused, else the clock in Hz with the dual-chip and flag bits masked off).
 * `data` is a raw VGM ("Vgm ") or a gzip VGZ; a field counts only when it lies below the header's data offset
 * (version 1.50 and later) or below 0x40 (older). Returns the number of chips used, 0 for anything else. */
uint32_t sel_vgm_chips(const uint8_t* data, size_t size, uint32_t clocks[SEL_VGM_CHIP_N]);

/* Display name of chip index i (< SEL_VGM_CHIP_N), e.g. "YM2612". */
const char* sel_vgm_chip_name(uint32_t i);

#endif
