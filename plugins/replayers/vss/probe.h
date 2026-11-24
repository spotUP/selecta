/* vss probe and static hook facts (I1503H). Probe basis: name only (vss): footer VSS0 in the last bytes is unverified. */
#ifndef SEL_HN_VSS_PROBE_H
#define SEL_HN_VSS_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_vss_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_vss_static_hooks(sel_tag* t);
#endif
