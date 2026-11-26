/* snsf probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry links (I1503A, the arkos pattern). */
#ifndef SEL_SNSF_PROBE_H
#define SEL_SNSF_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SNSF_VERSION 0x23

int snsf_probe(const uint8_t* data, size_t size, const char* name);
void snsf_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, MEMORY, NEEDS_FLOAT; returns the tag count. */
size_t snsf_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
