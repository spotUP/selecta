/* futureplayer probe and static hook facts (I1503H-C10). Probe basis: nuade signatures.c row (one-hunk file, code moveq #-1,d0; rts, "F.PLAYER"). */
#ifndef SEL_HN_FUTUREPLAYER_PROBE_H
#define SEL_HN_FUTUREPLAYER_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_futureplayer_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_futureplayer_static_hooks(sel_tag* t);
#endif
