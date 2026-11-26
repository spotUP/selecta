/* tfmx LoadSeg module (I1503H): hands the replayer blob to the generic HippoPlayer adapter (hippo_common/hippo.c). */
#include "probe.h"

extern uint8_t sel_tfmx_code[];
extern const uint32_t sel_tfmx_size;

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
    return hp_entry(&hp_tfmx_player, sel_tfmx_code, sel_tfmx_size);
}
