/* Furnace probe and static hook facts (probe.c), shared by adapter.c and the Amiga manifest unit (I427e, I1503A). */
#ifndef SEL_FURNACE_PROBE_H
#define SEL_FURNACE_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FU_EXTENSIONS "fur,dmf,ftm,tfm"

void furnace_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, FORMATS, NEEDS_FLOAT, MEMORY and returns how many tags it wrote. */
size_t furnace_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
