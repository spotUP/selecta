/* RADIO-DBLCLICK-8C4F: prints the rows sel_library_collection gives for Top Rated (liked) or one playlist of a library file,
 * one "row=<key>|<name>|<artist>" line each, so tests/net/radio_prune.cmake can see a pruned station listed as Offline.
 * usage: collection_dump <db> liked | collection_dump <db> playlist <id> */
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include <stdio.h>
#include <string.h>

static void print_row(void* ctx, const char* const* f) {
    (void)ctx;
    printf("row=%s|%s|%s\n", f[0], f[1], f[2]);
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    int liked = strcmp(argv[2], "liked") == 0;
    sel_library* lib = sel_library_open(sel_host_default(), sel_machine_fake("a060"), 0, argv[1]);
    if (lib == NULL) return 1;
    int n = sel_library_collection(lib, liked ? SEL_LIB_ITEM_LIKED : SEL_LIB_ITEM_PLAYLIST, liked ? "" : (argc > 3 ? argv[3] : "1"),
                                   SEL_COLL_SONGS, print_row, NULL);
    printf("rows=%d\n", n);
    sel_library_close(lib);
    return n < 0;
}
