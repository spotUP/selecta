/* bbmp_nez probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry links (I1503A, the arkos pattern). */
#ifndef SEL_BBMP_NEZ_PROBE_H
#define SEL_BBMP_NEZ_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int bbmp_nez_probe(const uint8_t* data, size_t size, const char* name);
void bbmp_nez_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, MEMORY, NEEDS_FLOAT; returns the tag count. */
size_t bbmp_nez_static_hooks(sel_tag* t);
int bbmp_nez_is_sgc(const uint8_t* d, size_t n);
int bbmp_nez_is_gbr(const uint8_t* d, size_t n);

#ifdef __cplusplus
}
#endif

#endif
