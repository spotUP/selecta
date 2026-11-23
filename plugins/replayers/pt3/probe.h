/* Pro Tracker 3 replayer: the probe and the static hook facts (I421a1). Same split as arkos (probe.c). */
#ifndef SEL_PT3_PROBE_H
#define SEL_PT3_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int pt3_probe(const uint8_t* data, size_t size, const char* name);
void pt3_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Writes the static hook tags (NAME..NEEDS_FLOAT) and returns their count. */
size_t pt3_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
