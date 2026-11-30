/* I1391: a Synology-style folder-view Browse reply (tests/net/fixtures/dlna-synology-folder-browse.xml, synthetic until
 * row I1391-LIVE) gives tag titles, a cover URL from upnp:albumArtURI, and a file-name dc:title loses its extension
 * before the I1410 artist split. argv[1] = the fixture path; argv[2] (optional) = the real DS218+ reply
 * tests/net/fixtures/dlna-synology-real-browse.xml (row I1391-LIVE), whose tag titles must pass through unchanged. */
#include "upnp/upnp.h"
#include "dlna_artist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static char didl[16384];

static int load(const char* path) {
    FILE* f = path != NULL ? fopen(path, "rb") : NULL;
    size_t len;

    if (f == NULL) {
        return 0;
    }
    len = fread(didl, 1, sizeof didl - 1u, f);
    fclose(f);
    didl[len] = '\0';
    return 1;
}

static void check(const sel_upnp_entry* e, const char* want_artist, const char* want_title, int want_art) {
    char raw[SEL_UPNP_TEXT_BYTES], a[SEL_UPNP_TEXT_BYTES], t[SEL_UPNP_TEXT_BYTES];

    snprintf(raw, sizeof raw, "%s", e->title);
    (void)sel_dlna_file_title(raw); /* the same two steps as add_item in plugins/sources/dlna/dlna.c */
    sel_dlna_artist(e->artist, raw, a, t, sizeof a);
    if (strcmp(a, want_artist) != 0 || strcmp(t, want_title) != 0 || (e->art_url[0] != '\0') != want_art) {
        printf("FAIL '%s' -> '%s' / '%s' art=[%s]\n", e->title, a, t, e->art_url);
        failures++;
    }
}

int main(int argc, char** argv) {
    sel_upnp_entry e[8];
    int n;

    if (!load(argc > 1 ? argv[1] : NULL)) {
        printf("dlna_didl_fixture_fail no fixture\n");
        return 1;
    }
    n = sel_upnp_parse_didl(didl, e, 8);
    if (n != 4 || !e[0].is_container || e[1].is_container) {
        printf("dlna_didl_fixture_fail n=%d\n", n);
        return 1;
    }
    if (strcmp(e[1].genre, "Jazz") != 0 || e[2].genre[0] != '\0') { /* I1392k: upnp:genre arrives, an item without it stays empty */
        printf("FAIL genre [%s] [%s]\n", e[1].genre, e[2].genre);
        failures++;
    }
    check(&e[1], "Tag Artist", "Tag Title One", 1);
    check(&e[2], "Some Band", "Second Song", 0);
    check(&e[3], SEL_DLNA_UNKNOWN_ARTIST, "03 Third Song", 0);
    {
        char keep[] = "Mr. Tag";
        if (sel_dlna_file_title(keep) || strcmp(keep, "Mr. Tag") != 0) { /* a dot that is no audio extension stays */
            printf("FAIL kept title '%s'\n", keep);
            failures++;
        }
    }
    if (argc > 2) {
        if (!load(argv[2]) || (n = sel_upnp_parse_didl(didl, e, 8)) != 3 || !e[0].is_container) {
            printf("dlna_didl_fixture_fail real n=%d\n", n);
            return 1;
        }
        check(&e[1], "Bob James", "Pure Imagination", 1);
        check(&e[2], "Bob James", "Where The Wind Blows Free", 1);
    }
    if (failures == 0) {
        printf("dlna_didl_fixture_ok\n");
    }
    return failures != 0;
}
