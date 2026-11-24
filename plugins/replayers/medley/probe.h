/* medley probe and static hook facts (I1503H). Probe basis: magic MSOB at 0 (nuade signatures.c row). */
#ifndef SEL_HN_MEDLEY_PROBE_H
#define SEL_HN_MEDLEY_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_medley_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_medley_static_hooks(sel_tag* t);
#endif
