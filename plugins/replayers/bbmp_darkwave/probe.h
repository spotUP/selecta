/* bbmp_darkwave probe and static hook facts (probe.c), shared by adapter.c and, on the Amiga, by the manifest unit the registry links (I1503A, the arkos pattern). */
#ifndef SEL_BBMP_DARKWAVE_PROBE_H
#define SEL_BBMP_DARKWAVE_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int bbmp_darkwave_probe(const uint8_t* data, size_t size, const char* name);
void bbmp_darkwave_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, MEMORY (and COMPANIONS, SYSFILE, NEEDS_FLOAT where the plugin has them); returns the tag count. */
size_t bbmp_darkwave_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
