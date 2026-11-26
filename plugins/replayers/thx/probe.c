/* thx (AHX / THX) signature probe (I1503H-a5). Port of id_thx_ in HippoPlayer puu016.s: the first three bytes are
 * "THX" (the fourth is the format revision, 0 or 1, passed on to InitPlayer as the filter flag). */
#include "probe.h"

int hp_thx_probe(const uint8_t* data, size_t size, const char* name) {
    (void)name;
    if (data == NULL || size < 8u) {
        return SEL_PROBE_NO;
    }
    return (data[0] == 'T' && data[1] == 'H' && data[2] == 'X') ? SEL_PROBE_YES : SEL_PROBE_NO;
}

/* Memory 0x65400 = InitPlayer's AllocMem of 0x649F4 (public, MEMF_CLEAR) + 0xA00 (chip), thx.asm lines near
 * `MOVE.L #$649F4,D0` / `MOVE.L #$A00,D0`, rounded up; the module copy is not counted (as in the other players).
 * Entry offsets from the thx.asm jump table: InitPlayer +4, InitModule +8, InitSubSong +12, Interrupt +16,
 * StopSong +20 (KillPlayer +24 follows, see HP_F_AHX). Driven by CIA-B timer A (HP_F_CIA) at the rate the AHX tempo
 * callback sets, as Hippo does; the replayer writes Paula itself and has no chip-resident data of its own (it
 * AllocMems its own chip block), so no HP_F_CHIP. Module copy is chip RAM (SEL_MEM_SAMPLE). UNVERIFIED on m68k. */
const hp_player hp_thx_player = {"thx", "sel_thx", "ahx,thx", 0x65400u, hp_thx_probe, HP_ARG_NONE, {0, 0, 0, 0, 0, 0}, 4, 16, 20, 0, HP_F_AHX | HP_F_CIA, {0, 0, 0, 0}};
#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];
const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = hp_static_hooks(&hp_thx_player, g_hooks);
    g_hooks[n].tag = SEL_TAG_END;
    g_hooks[n].value = 0;
    g_desc[0].tag = SEL_PLUGIN_KIND; g_desc[0].value = SEL_PLUGIN_KIND_REPLAYER;
    g_desc[1].tag = SEL_PLUGIN_ID; g_desc[1].value = (uintptr_t)"thx";
    g_desc[2].tag = SEL_PLUGIN_VERSION; g_desc[2].value = 1;
    g_desc[3].tag = SEL_PLUGIN_TAGS; g_desc[3].value = (uintptr_t)g_hooks;
    g_desc[4].tag = SEL_PLUGIN_MODULE; g_desc[4].value = (uintptr_t)"sel_thx";
    g_desc[5].tag = SEL_TAG_END; g_desc[5].value = 0;
    return g_desc;
}
#endif
