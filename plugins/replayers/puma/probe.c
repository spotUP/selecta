/* puma (PumaTracker) signature probe (I1503H-a4). Port of id_pumatracker_ from HippoPlayer puu016.s: header fields
 * song length (+$c), pattern count (+$e), sound count (+$10), sample offsets (+$14, +$18) must be non-negative and the
 * word "patt" must occur twice (2048-byte window from offset 0, then from the end of the first match: puu016.s search).
 * No build or run
 * in I1503H. */
#include "probe.h"

#include <string.h>

int hp_puma_probe(const uint8_t* data, size_t size, const char* name) {
    size_t i, win;
    (void)name;
    if (data == NULL || size < 0x1c) {
        return SEL_PROBE_NO;
    }
    if ((data[0xc] & 0x80) || (data[0xe] & 0x80) || (data[0x10] & 0x80) || (data[0x14] & 0x80) || (data[0x18] & 0x80)) {
        return SEL_PROBE_NO;
    }
    /* Hippo search(): scan from offset 0, match start < min(2048, size); the second search starts at the end of the
     * first match with its own 2048-byte window (end clamp to the file here, Hippo reads past it). */
    win = size < 2048 ? size : 2048;
    for (i = 0; i < win && i + 4 <= size; i++) {
        if (memcmp(data + i, "patt", 4) == 0) {
            size_t j, end = i + 4 + win;
            for (j = i + 4; j < end && j + 4 <= size; j++) {
                if (memcmp(data + j, "patt", 4) == 0) {
                    return SEL_PROBE_YES;
                }
            }
            return SEL_PROBE_NO;
        }
    }
    return SEL_PROBE_NO;
}

/* Memory 5046 = assembled image size (I1503H-A5, vasm -Fbin); was a 16384 guess. Original note: Puma_Replay.S header says modules cannot exceed 8 KB; sample data is played from the module, so
 * HP_F_CHIP. Init a0=module (Mt_init), play Mt_Music at +4, end Mt_end at +8 (jump table at start). Mt_init has no
 * error return: HP_F_NOERR. The replayer is VBlank-driven (called per tick by the adapter, not CIA): UNVERIFIED. */
const hp_player hp_puma_player = {"puma", "sel_puma", "puma,pt", 5046u, hp_puma_probe, HP_ARG_NONE, {HP_ARG_MODULE, 0, 0, 0, 0, 0}, 0, 4, 8, 0, HP_F_CHIP | HP_F_NOERR, {0, 0, 0, 0}};
#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[9];
static sel_tag g_desc[6];
const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = hp_static_hooks(&hp_puma_player, g_hooks);
    g_hooks[n].tag = SEL_TAG_END;
    g_hooks[n].value = 0;
    g_desc[0].tag = SEL_PLUGIN_KIND; g_desc[0].value = SEL_PLUGIN_KIND_REPLAYER;
    g_desc[1].tag = SEL_PLUGIN_ID; g_desc[1].value = (uintptr_t)"puma";
    g_desc[2].tag = SEL_PLUGIN_VERSION; g_desc[2].value = 1;
    g_desc[3].tag = SEL_PLUGIN_TAGS; g_desc[3].value = (uintptr_t)g_hooks;
    g_desc[4].tag = SEL_PLUGIN_MODULE; g_desc[4].value = (uintptr_t)"sel_puma";
    g_desc[5].tag = SEL_TAG_END; g_desc[5].value = 0;
    return g_desc;
}
#endif
