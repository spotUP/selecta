/* davelowe probe and static hook facts (I1503H). Probe basis: name only (dl): no magic. */
#ifndef SEL_HN_DAVELOWE_PROBE_H
#define SEL_HN_DAVELOWE_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_davelowe_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_davelowe_static_hooks(sel_tag* t);
#endif
