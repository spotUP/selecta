/* soundmon3 probe and static hook facts (I1503H). Probe basis: magic V.3 at 26 (nuade signatures.c row). */
#ifndef SEL_HN_SOUNDMON3_PROBE_H
#define SEL_HN_SOUNDMON3_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_soundmon3_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_soundmon3_static_hooks(sel_tag* t);
#endif
