/* hippelcoso probe and static hook facts (I1503H). Probe basis: magic COSO at 0 and TFMX at $20 (from the source's own check comment, line 701). */
#ifndef SEL_HN_HIPPELCOSO_PROBE_H
#define SEL_HN_HIPPELCOSO_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_hippelcoso_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_hippelcoso_static_hooks(sel_tag* t);
#endif
