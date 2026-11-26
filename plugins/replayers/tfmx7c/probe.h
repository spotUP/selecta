/* tfmx7c probe and static hook facts (I1503H), shared by adapter.c and the Amiga manifest unit. */
#ifndef SEL_HP_tfmx7c_PROBE_H
#define SEL_HP_tfmx7c_PROBE_H
#include "hippo.h"
int hp_tfmx7c_probe(const uint8_t* data, size_t size, const char* name);
extern const hp_player hp_tfmx7c_player;
#endif
