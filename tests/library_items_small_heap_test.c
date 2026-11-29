/* I1560: the sidebar Albums and All chips showed "Nothing here yet" on Johan's library (776 227 songs, 58 642 albums). The album part of the
 * items query materialises one row per album and artist, an automatic index on it and the ORDER BY sorter. With SQLITE_TEMP_STORE=2 those
 * temp pages sat in the memsys5 heap, could never be dropped, and the step failed with SQLITE_NOMEM; the engine read the error as zero rows.
 * This opens the library as a 16 MB machine (the 2 MB heap tier), loads more albums with long names than that heap holds as in-memory
 * temp pages, and asks for the Albums and All chips: every album must come back. */
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include <selecta/tags.h>
#include "db.h"
#include "db_internal.h"
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ALBUMS 30000u

static int fails;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void sql(sqlite3* db, const char* text) {
    char* err = NULL;
    if (sqlite3_exec(db, text, NULL, NULL, &err) != SQLITE_OK) {
        printf("FAIL sql: %s (%s)\n", text, err != NULL ? err : "?");
        fails++;
    }
    sqlite3_free(err);
}

int main(void) {
    const sel_host* host = sel_host_default();
    char dir[] = "/tmp/selecta_itemssmallheap_XXXXXX";
    char path[256], gen[1024];
    static sel_library_item rows[64];
    sel_tag machine[2];
    sel_library* lib;
    uint32_t total, i;
    int n;
    if (mkdtemp(dir) == NULL) return 2;
    snprintf(path, sizeof path, "%s/lib.db", dir);
    machine[0].tag = SEL_MACHINE_FAST_RAM;
    machine[0].value = 256u * 1024u * 1024u; /* seed on the 32 MB heap tier: the seeding itself is not under test */
    machine[1].tag = SEL_TAG_END;
    machine[1].value = 0;
    lib = sel_library_open(host, machine, 0, path);
    check(lib != NULL, "open");
    if (lib == NULL) return 1;
    sql(lib->db, "PRAGMA synchronous=OFF");
    sql(lib->db, "CREATE INDEX albums_load ON albums(name)");
    /* Two songs per album by different artists, so sa holds 2 * ALBUMS groups; the padded names make each temp row about 200 bytes. */
    for (i = 0; i < 2u * ALBUMS; i += 1000u) {
        snprintf(gen, sizeof gen,
                 "WITH RECURSIVE g(i) AS (SELECT %u UNION ALL SELECT i+1 FROM g WHERE i<%u) "
                 "INSERT INTO songs(key, source, path, name, artist, album, added) SELECT 's:'||i, 'src', 'p'||i, 'song '||i, "
                 "printf('Artist %%060d', i), printf('Album with a long name to fill the temp pages %%060d', i%%%u), 1000+i FROM g",
                 i, i + 999u, ALBUMS);
        sql(lib->db, gen);
    }
    sql(lib->db, "DROP INDEX albums_load");
    sel_library_close(lib); /* the last close shuts SQLite down, so the reopen takes the 16 MB machine's 2 MB heap */
    machine[0].value = 16u * 1024u * 1024u;
    lib = sel_library_open(host, machine, 0, path);
    check(lib != NULL && lib->heap_bytes == 2u * 1024u * 1024u, "reopen on the 2 MB heap");
    if (lib == NULL) return 1;
    total = 0;
    n = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 0, rows, 64u, &total);
    printf("items_small_heap albums n=%d total=%u\n", n, (unsigned)total);
    check(n > 0 && total == 2u * ALBUMS, "albums chip lists every album on the 2 MB heap"); /* one albums row per name and artist */
    total = 0;
    n = sel_library_items(lib, SEL_LIB_ITEM_ALL, 0, rows, 64u, &total);
    printf("items_small_heap all n=%d total=%u\n", n, (unsigned)total);
    check(n > 0 && total >= 2u * ALBUMS, "all chip lists the albums on the 2 MB heap");
    sel_library_close(lib);
    unlink(path);
    rmdir(dir);
    if (fails == 0) printf("library_items_small_heap_ok\n");
    return fails == 0 ? 0 : 1;
}
