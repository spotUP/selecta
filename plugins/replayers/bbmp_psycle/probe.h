/* bbmp_psycle probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry
 * links (I427e, I1503A). */
#ifndef SEL_BBMP_PSYCLE_PROBE_H
#define SEL_BBMP_PSYCLE_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bbpsy_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
int bbpsy_is_psy(const uint8_t* d, size_t n);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, MEMORY and returns how many tags it wrote. */
size_t bbpsy_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
