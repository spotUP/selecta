/* p61a probe and static hook facts (I1503H). Probe basis: magic BeEp at 0 (nuade signatures.c row). */
#ifndef SEL_HN_P61A_PROBE_H
#define SEL_HN_P61A_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_p61a_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_p61a_static_hooks(sel_tag* t);
#endif
