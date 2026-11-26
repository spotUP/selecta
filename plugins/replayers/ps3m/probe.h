/* ps3m probe and static hook facts (I1503H). Probe basis: magic 'DIGI Booster' at 0 (UNVERIFIED against a file). */
#ifndef SEL_HN_PS3M_PROBE_H
#define SEL_HN_PS3M_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_ps3m_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_ps3m_static_hooks(sel_tag* t);
#endif
