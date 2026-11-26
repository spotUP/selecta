/* aon8 probe and static hook facts (I1503H). Probe basis: magic AON8 at 0 (UNVERIFIED against a file; same family as AON4). */
#ifndef SEL_HN_AON8_PROBE_H
#define SEL_HN_AON8_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_aon8_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_aon8_static_hooks(sel_tag* t);
#endif
