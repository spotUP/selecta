/* bbmp_musicline probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry
 * links (I427e, I1503A). */
#ifndef SEL_BBMP_MUSICLINE_PROBE_H
#define SEL_BBMP_MUSICLINE_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bbml_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, MEMORY and returns how many tags it wrote. */
size_t bbml_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
