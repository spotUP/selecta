/* bbmp_cybertracker probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry links (I1503A, the arkos pattern). */
#ifndef SEL_BBMP_CYBERTRACKER_PROBE_H
#define SEL_BBMP_CYBERTRACKER_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int bbmp_cybertracker_probe(const uint8_t* data, size_t size, const char* name);
void bbmp_cybertracker_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills the static tags (NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, MEMORY, plus SYSFILE, COMPANIONS and NEEDS_FLOAT where set); returns the tag count. */
size_t bbmp_cybertracker_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
