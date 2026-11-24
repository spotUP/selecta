/* bbmp_skale static hook facts (probe.c), shared by adapter.c and the Amiga manifest unit (I1503A-C17, the bbmp_ptk pattern). */
#ifndef SEL_BBSKALE_PROBE_H
#define SEL_BBSKALE_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bbskale_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY and returns how many tags it wrote (6). */
size_t bbskale_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
