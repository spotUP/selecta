/* MPS-1b: the Settings rows each machine shows (src/uimodel/features.c). Host SID rows are dead knobs on the Amiga; playsid.* and
 * ui.desktop.overscan do nothing on the host. Both Settings UIs read this one filtered list. */
#include <selecta/uimodel.h>
#include <stdio.h>
#include <string.h>

static int g_fail;

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static int has(uint32_t m, const char* key) {
    uint32_t i;
    for (i = 0; i < sel_uim_pref_row_count_for(m); i++) {
        if (strcmp(sel_uim_pref_row_at_for(m, i)->key, key) == 0) {
            return 1;
        }
    }
    return 0;
}

int main(void) {
    static const char* const host_only[] = {"sid.model", "sid.clock", "sid.filter", "sid.digiboost", "sid.rom.kernal"};
    static const char* const amiga_only[] = {"playsid.filter", "playsid.boost", "playsid.oversample", "ui.desktop.overscan"};
    uint32_t i;
    for (i = 0; i < 5; i++) {
        CHECK(has(SEL_UIM_MACH_HOST, host_only[i]) && !has(SEL_UIM_MACH_AMIGA, host_only[i]));
    }
    for (i = 0; i < 4; i++) {
        CHECK(!has(SEL_UIM_MACH_HOST, amiga_only[i]) && has(SEL_UIM_MACH_AMIGA, amiga_only[i]));
    }
    CHECK(has(SEL_UIM_MACH_HOST, "mix.loudness") && has(SEL_UIM_MACH_AMIGA, "mix.loudness"));
    CHECK(has(SEL_UIM_MACH_HOST, "view.status_format") && has(SEL_UIM_MACH_AMIGA, "view.status_format"));
    CHECK(sel_uim_pref_row_count_for(SEL_UIM_MACH_HOST) == 29u && sel_uim_pref_row_count_for(SEL_UIM_MACH_AMIGA) == 23u);
    CHECK(sel_uim_pref_row_count_for(SEL_UIM_MACH_ALL) == 35u && sel_uim_pref_row_count_for(SEL_UIM_MACH_ALL) <= SEL_UIM_PREF_ROWS_MAX);
    CHECK(sel_uim_pref_row_at_for(SEL_UIM_MACH_HOST, 29u) == NULL);
    /* I1390b3: the TV screen window is SDL only (desktop_ui.c SELECTA_DESKTOP_SDL); the Amiga TV twin waits on I1390bM measures. */
    CHECK(has(SEL_UIM_MACH_HOST, "tv.screen") && !has(SEL_UIM_MACH_AMIGA, "tv.screen"));
    /* I1390d: TV Screen picks the window (index 0, also the old check row's "on"/"1"), the AirPlay stream, or off. */
    for (i = 0; i < sel_uim_pref_row_count_for(SEL_UIM_MACH_HOST); i++) {
        const sel_uim_pref_row* r = sel_uim_pref_row_at_for(SEL_UIM_MACH_HOST, i);
        if (strcmp(r->key, "tv.screen") == 0) {
            CHECK(r->ui == (uint32_t)SEL_UIM_PREF_CYCLE && sel_uim_pref_choice_index(r->choices, "on") == 0u);
            CHECK(sel_uim_pref_choice_index(r->choices, "airplay") == 1u && sel_uim_pref_choice_index(r->choices, "off") == 2u);
        }
    }
    CHECK(has(SEL_UIM_MACH_HOST, "tv.resolution") && has(SEL_UIM_MACH_HOST, "tv.fps"));
    /* I1530c: the Raspberry Pi helper group is on every machine. */
    CHECK(has(SEL_UIM_MACH_HOST, "pi.address") && has(SEL_UIM_MACH_AMIGA, "pi.address") && has(SEL_UIM_MACH_AMIGA, "pi.scrobble"));
    CHECK(has(SEL_UIM_MACH_HOST, "pi.tls") && has(SEL_UIM_MACH_AMIGA, "pi.tls")); /* I1530e */
    /* The unsuffixed iterator is the one both UIs call: it is the filtered list of this build's machine. */
    CHECK(sel_uim_pref_row_count() == sel_uim_pref_row_count_for(sel_uim_machine_here()));
    CHECK(sel_uim_pref_row_at(0) == sel_uim_pref_row_at_for(sel_uim_machine_here(), 0));
    if (g_fail == 0) {
        printf("pref-rows: ok\n");
    }
    return g_fail != 0;
}
