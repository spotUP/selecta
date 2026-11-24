/* sampleplayer6 probe and static hook facts (I1503H-C6). Probe basis: container magic (RIFF WAVE, FORM AIFF/AIFC/8SVX), file name as fallback. */
#ifndef SEL_HN_SAMPLEPLAYER6_PROBE_H
#define SEL_HN_SAMPLEPLAYER6_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_sampleplayer6_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_sampleplayer6_static_hooks(sel_tag* t);
#endif
