/* SID probe and static hook facts (probe.c), shared by adapter.c and the Amiga manifest unit (I427e, I1503A). */
#ifndef SEL_SID_PROBE_H
#define SEL_SID_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POLLY_LOAD     0x0801u
#define POLLY_PLAYER   962u
#define POLLY_HEADER   0x7Cu /* the RSID v2 header in front of the player */
#define POLLY_END_HIGH 43u   /* in the player: the high byte of the module's last address */
#define POLLY_TEXTS    0x16u /* the header's name, author and released texts, 3 x 32 bytes */
#define POLLY_MIN_SIZE 512u
#define POLLY_MAX_SIZE (0x10000u - POLLY_LOAD - (POLLY_PLAYER - 2u))


int sid_polly_has_ext(const char* name);
int sid_polly_shape(const uint8_t* d, size_t size);
void sid_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, PRIORITY, NEEDS_FLOAT, MEMORY and returns how many tags it wrote. */
size_t sid_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
