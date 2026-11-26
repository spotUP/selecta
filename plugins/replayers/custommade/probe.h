/* custommade probe and static hook facts (I1503H). Probe basis: name only (cm): no magic. */
#ifndef SEL_HN_CUSTOMMADE_PROBE_H
#define SEL_HN_CUSTOMMADE_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_custommade_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_custommade_static_hooks(sel_tag* t);
#endif
