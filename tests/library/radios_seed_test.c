/* I1397: the shared station table (src/library/radio.c) and the Radios playlist it seeds. Modules.pl Radio is the first
 * station; the seed creates one "Radios" playlist holding every station URL in table order; a second seed (the next start)
 * adds no second list and no duplicate row; a list the user emptied stays empty. */
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void first_name(void* ctx, const char* const* f) { /* RADIOLIST-D4F7b: the first row's name, as the page sorts and filters by it */
    char* out = ctx;
    if (out[0] == '\0') snprintf(out, 64, "%s", f[1]);
}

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

    { /* RADIOLIST-D4F7: the Radios and Streams rows are titled by station name or host, never the URL's file name "listen.pls" */
        static const char req[] = "http://radio.modules.pl:8500/listen.pls\0https://stream.example.org:8000/live.m3u\0/no/such/song.mod\0";
        char out[2048], t[64];
        const char* r = out;
        uint32_t done = 0;
        int f;
        check(sel_library_song_briefs(lib, req, out, sizeof out, &done) == 1 && done == 3u, "song briefs read");
        check(strcmp(out, "Modules.pl Radio") == 0, "station URL brief is not the station name");
        for (f = 0; f < 6; f++) r += strlen(r) + 1u;
        check(strcmp(r, "stream.example.org") == 0, "unknown stream URL brief is not its host");
        for (f = 0; f < 6; f++) r += strlen(r) + 1u;
        check(r[0] == '\0', "a missing local song got a title");
        check(sel_radio_stream_title("/a/listen.pls", t, sizeof t) == 0, "a path is no stream");
        /* RADIO-UNDER-SOURCE-8C4F: Play Random on Modules.pl > Radio did nothing; it plays a station of the source, any draw */
        check(sel_radio_station_pick("modulespl", 0u) != NULL && strcmp(sel_radio_station_pick("modulespl", 0xdeadbeefu), "http://radio.modules.pl:8500/listen.pls") == 0,
              "Modules.pl Play Random picks no station");
        check(sel_radio_station_pick("modland", 7u) == NULL && sel_radio_station_pick(NULL, 0u) == NULL, "a source without a station picked one");
        { /* RADIOLIST-D4F7b: the playlist page rows carry the same title, so the Radios filter finds "module" */
            char pid[16], name[64] = "";
            snprintf(pid, sizeof pid, "%u", (unsigned)id);
            check(sel_library_collection(lib, SEL_LIB_ITEM_PLAYLIST, pid, SEL_COLL_SONGS, first_name, name) >= 1, "Radios page read");
            check(strcmp(name, "Modules.pl Radio") == 0, "Radios page row is not titled by station name");
        }
    }
    check(sel_library_radios_seed(lib) == SEL_FOLDER_OK, "second seed failed");
    check(sel_library_playlist_named(lib, "Radios", &id2) == 1 && id2 == id, "second seed changed the Radios playlist");
    check(sel_library_folder_counts(lib, NULL, NULL, &playlists, &entries) == SEL_FOLDER_OK, "folder counts");
    check(playlists == 0u && entries == n, "second seed added a list or a duplicate row (I1558: Radios is no playlist count)");
    { /* I1558, RADIO-CHIP-8C4F, STREAMS-PLAYLIST-8C4F: Radios lists nowhere; the user's Streams list is a Playlists row, never a Radio row */
        sel_library_item it[8];
        char tree[512];
        uint32_t sid = 0, j, got, rows = 0, mine = 0, streams = 0, radio = 0;
        check(sel_library_playlist_add(lib, "Streams", 0u, "", &sid) == SEL_FOLDER_OK, "Streams create");
        check(sel_library_playlist_add(lib, "Mine", 0u, "", &sid) == SEL_FOLDER_OK, "Mine create");
        got = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST), 0u, it, 8u, NULL);
        for (j = 0; j < got; j++) {
            check(strcmp(it[j].name, "Radios") != 0, "Radios is a Playlists chip row");
            mine += strcmp(it[j].name, "Mine") == 0;
            streams += strcmp(it[j].name, "Streams") == 0;
        }
        check(mine == 1u && streams == 1u, "Mine or Streams is not a Playlists chip row");
        got = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_ALL, 0u, it, 8u, NULL);
        for (j = 0; j < got; j++) check(strcmp(it[j].name, "Radios") != 0, "Radios is an All chip row");
        got = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_RADIO), 0u, it, 8u, NULL);
        for (j = 0; j < got; j++) radio += strcmp(it[j].name, "Radios") == 0 || strcmp(it[j].name, "Streams") == 0;
        check(radio == 0u, "the Radio chip lists a playlist");
        check(sel_library_folder_tree(lib, tree, sizeof tree, &rows) == SEL_FOLDER_OK, "folder tree");
        check(strstr(tree, "Radios") == NULL && strstr(tree, "Streams") != NULL && rows == 2u,
              "the Playlists tree lists Radios or misses Streams");
        check(sel_library_playlist_named(lib, "Streams", &id2) == 1 && id2 != 0u, "STREAM_ADD's lookup lost Streams");
        check(sel_library_folder_counts(lib, NULL, NULL, &playlists, NULL) == SEL_FOLDER_OK && playlists == 2u, "playlist count");
        check(sel_library_playlist_named(lib, "Radios", &id2) == 1 && id2 == id, "Radios lookup");
        { /* PLAYLIST-BYYOU-CHIP-8C4F: By You keeps creator "You"; a HippoPlayer sync list is not the user's */
            uint32_t fid = 0, hid = 0, you = 0, hippo = 0;
            check(sel_library_folder_add(lib, "HippoPlayer", 0u, &fid) == SEL_FOLDER_OK, "HippoPlayer folder");
            check(sel_library_playlist_add(lib, "Synced List", fid, "", &hid) == SEL_FOLDER_OK, "synced list create");
            got = (uint32_t)sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST), 0u, it, 8u, NULL);
            for (j = 0; j < got; j++) {
                you += strcmp(it[j].name, "Mine") == 0 && strcmp(it[j].sub, "You") == 0;
                hippo += strcmp(it[j].name, "Synced List") == 0 && strcmp(it[j].sub, "HippoPlayer") == 0;
            }
            check(you == 1u, "the user's own playlist is not owned by You");
            check(hippo == 1u, "a HippoPlayer sync playlist is owned by You (By You shows it)");
        }
    }

    check(sel_library_playlist_remove_song(lib, id, 0u) == SEL_FOLDER_OK, "remove the first station");
    check(sel_library_radios_seed(lib) == SEL_FOLDER_OK, "third seed failed");
    check(sel_library_playlist_keys(lib, id, keys, sizeof keys, &count) == SEL_FOLDER_OK && count == n - 1u,
          "a removed station came back");

    sel_library_close(lib);
    if (fails == 0) printf("radios_seed_ok\n");
    return fails != 0;
}
