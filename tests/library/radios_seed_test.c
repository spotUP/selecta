/* I1397: the shared station table (src/library/radio.c) and the Radios playlist it seeds. Modules.pl Radio is the first
 * station; the seed creates one "Radios" playlist holding every station URL in table order; a second seed (the next start)
 * adds no second list and no duplicate row; a list the user emptied stays empty. */
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

int main(void) {
    const sel_host* host = sel_host_default();
    sel_library* lib = sel_library_open(host, sel_machine_fake("a060"), 0, ":memory:");
    const sel_radio_station* st;
    uint32_t n = 0, id = 0, id2 = 0, count = 0, playlists = 0, entries = 0;
    char keys[4096];

    if (lib == NULL) {
        printf("FAIL open\n");
        return 1;
    }
    st = sel_radio_stations(&n);
    check(st != NULL && n >= 1u, "station table is empty");
    check(n >= 1u && strcmp(st[0].name, "Modules.pl Radio") == 0, "Modules.pl Radio is not the first station");
    check(n >= 1u && strcmp(st[0].url, "http://radio.modules.pl:8500/listen.pls") == 0, "Modules.pl Radio URL");

    check(sel_library_playlist_named(lib, "Radios", &id) == 0, "a new library already has a Radios playlist");
    check(sel_library_radios_seed(lib) == SEL_FOLDER_OK, "first seed failed");
    check(sel_library_playlist_named(lib, "Radios", &id) == 1 && id != 0u, "the seed made no Radios playlist");
    check(sel_library_playlist_keys(lib, id, keys, sizeof keys, &count) == SEL_FOLDER_OK, "Radios keys read");
    check(count == n, "Radios does not hold one row per station");
    check(n >= 1u && strstr(keys, st[0].url) != NULL, "Radios does not hold the Modules.pl Radio URL");

    check(sel_library_radios_seed(lib) == SEL_FOLDER_OK, "second seed failed");
    check(sel_library_playlist_named(lib, "Radios", &id2) == 1 && id2 == id, "second seed changed the Radios playlist");
    check(sel_library_folder_counts(lib, NULL, NULL, &playlists, &entries) == SEL_FOLDER_OK, "folder counts");
    check(playlists == 1u && entries == n, "second seed added a list or a duplicate row");

    check(sel_library_playlist_remove_song(lib, id, 0u) == SEL_FOLDER_OK, "remove the first station");
    check(sel_library_radios_seed(lib) == SEL_FOLDER_OK, "third seed failed");
    check(sel_library_playlist_keys(lib, id, keys, sizeof keys, &count) == SEL_FOLDER_OK && count == n - 1u,
          "a removed station came back");

    sel_library_close(lib);
    if (fails == 0) printf("radios_seed_ok\n");
    return fails != 0;
}
