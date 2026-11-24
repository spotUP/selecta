/* gmc probe and static hook facts (I1503H). Probe basis: name only (gmc); Hippo has its own check routine near source line 75. */
#ifndef SEL_HN_GMC_PROBE_H
#define SEL_HN_GMC_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_gmc_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_gmc_static_hooks(sel_tag* t);
#endif
