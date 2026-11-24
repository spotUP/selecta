/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Mend slightly damaged ZX/Atari/Hively song files (port of bbmp backends/mend.py, row I1503). */
#ifndef SELECTA_ZXTUNE_SONG_MEND_H
#define SELECTA_ZXTUNE_SONG_MEND_H

#include <stddef.h>
#include <stdint.h>

/* Returns a malloc'd mended copy of the song (free with free()), or NULL when there is no rule for the
 * extension of `name` or nothing to mend. Only details the replay never uses are changed. */
uint8_t* zx_mend(const char* name, const uint8_t* data, size_t size, size_t* out_size);

#endif
