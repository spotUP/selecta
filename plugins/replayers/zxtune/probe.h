/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ZXTune static hook facts (probe.c), shared by adapter.c and the Amiga manifest unit (I1503, the bbmp_ptk pattern). */
#ifndef SEL_ZXTUNE_PROBE_H
#define SEL_ZXTUNE_PROBE_H

#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void zx_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE (the given one), NEEDS_FLOAT and returns how many tags it wrote. */
size_t zx_static_hooks(sel_tag* t, sel_rp_probe_fn probe);

#ifdef __cplusplus
}
#endif

#endif
