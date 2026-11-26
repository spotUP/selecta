/* pipcm probe and static hook facts (probe.c), shared by adapter.c and the Amiga manifest unit (I1530d). */
#ifndef SEL_PIPCM_PROBE_H
#define SEL_PIPCM_PROBE_H

#include <selecta/plugin.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The file the engine writes from a Raspberry Pi /pcm reply: "SELPCM16", rate (u32 big-endian), channels (u32
 * big-endian), then signed 16-bit big-endian samples, interleaved (tools/pi/pi_routes.py make_pcm). The engine writes it with
 * sel_pi_decode_file (src/library/net/pi_helper.c); keep both sides in step. */
#define PIPCM_MAGIC "SELPCM16"
#define PIPCM_HEADER 16u

/* 1 and the rate and channels for a valid header (rate 1..192000, 1 or 2 channels), else 0. */
int pipcm_parse(const uint8_t* d, size_t n, uint32_t* rate, uint32_t* channels);
int pipcm_probe(const uint8_t* data, size_t size, const char* name);
void pipcm_set_tag(sel_tag* t, uint32_t tag, uintptr_t value);
/* Fills NAME, VERSION, KIND, EXTENSIONS, PROBE, MIN_CPU, STREAMING and MEMORY and returns how many tags it wrote. */
size_t pipcm_static_hooks(sel_tag* t);

#ifdef __cplusplus
}
#endif

#endif
