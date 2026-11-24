/* xmaplay060 probe and static hook facts (I1503H). Probe basis: magic 'Extended Module:' at 0 (FastTracker 2 XM header; not in nuade signatures.c, UNVERIFIED against a file). */
#ifndef SEL_HN_XMAPLAY060_PROBE_H
#define SEL_HN_XMAPLAY060_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_xmaplay060_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_xmaplay060_static_hooks(sel_tag* t);
#endif
