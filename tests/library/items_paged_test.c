/* SNAPPY-ITEMS-PAGED-8C4F (design chip-snappy-8c4f.md row 3): the Your Library list reads the v37 summary tables and pages in SQL.
 *   1. An album with no songs (an albums row only) is still listed, with 0 songs.
 *   2. An artist named only on an album (no songs) is still listed in the Artists chip.
 *   3. Rows come A-Z, case-insensitive, within a kind.
 *   4. Every window (offset, max) is the matching slice of the whole list, and the total is the same for every window,
 *      a window past the end included.
 *   5. CHIP-SNAPPY-8C4F: each bulk part is capped at the window end (offset + size), so a small window must still be the slice of
 *      the uncapped list (offset 0, MAX rows: the cap reaches every row), with and without a name filter, and the total matches. */
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include "db.h"
#include "db_internal.h"
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

enum { MAX = 64 };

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

static int find(const sel_library_item* rows, int n, unsigned kind, const char* name) {
    int i;

    for (i = 0; i < n; i++) {
        if (rows[i].kind == kind && strcmp(rows[i].name, name) == 0) return i;
    }
    return -1;
}

static void sorted(const sel_library_item* rows, int n, const char* what) {
    int i;

    for (i = 1; i < n; i++) {
        if (rows[i].kind == rows[i - 1].kind && strcasecmp(rows[i - 1].name, rows[i].name) > 0) {
            printf("FAIL %s order: '%s' before '%s'\n", what, rows[i - 1].name, rows[i].name);
            fails++;
        }
    }
}

static void windows_match(sel_library* lib, uint32_t mask, const char* filter, const char* what) {
    static sel_library_item all[MAX], part[MAX];
    uint32_t total = 0, t, off, size;
    int n, m, i;

    n = sel_library_items_match(lib, mask, 0, all, MAX, &total, filter);
    check(n > 2 && (uint32_t)n == total, what);
    sorted(all, n, what);
    for (size = 1; size <= 3; size++) {
        for (off = 0; off <= (uint32_t)n + 1; off++) {
            t = 0;
            m = sel_library_items_match(lib, mask, off, part, size, &t, filter);
            if (t != total || m != (off >= (uint32_t)n ? 0 : (int)((uint32_t)n - off < size ? (uint32_t)n - off : size))) {
                printf("FAIL %s window off=%u size=%u: rows=%d total=%u want total=%u\n", what, (unsigned)off, (unsigned)size, m,
                       (unsigned)t, (unsigned)total);
                fails++;
                continue;
            }
            for (i = 0; i < m; i++) {
                if (part[i].kind != all[off + (uint32_t)i].kind || strcmp(part[i].key, all[off + (uint32_t)i].key) != 0) {
                    printf("FAIL %s window off=%u size=%u row %d differs\n", what, (unsigned)off, (unsigned)size, i);
                    fails++;
                }
            }
        }
    }
}

static void windows(sel_library* lib, uint32_t mask, const char* what) {
    windows_match(lib, mask, NULL, what);
}

int main(void) {
    static sel_library_item rows[MAX];
    uint32_t total = 0;
    sel_library* lib;
    sqlite3* db;
    int n, i;

    lib = sel_library_open(sel_host_default(), sel_machine_fake("a060"), 0, ":memory:");
    check(lib != NULL, "open");
    if (lib == NULL) return 1;
    db = lib->db;

    sql(db, "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES"
            "('local:1','local','1.mod','s1','beta','zeta tunes',1),('local:2','local','2.mod','s2','beta','zeta tunes',2),"
            "('local:3','local','3.xm','s3','Alpha','Mid Album',3),('local:4','local','4.xm','s4','alpha','Mid Album',4),"
            "('local:5','local','5.mod','s5','Gamma','apple',5),('local:6','local','6.mod','s6','delta','Banana',6)");
    sql(db, "INSERT INTO albums(name, artist, source) VALUES('Empty Shelf','beta','local'),('Only Here','Lonely Ghost','local')");

    /* albums */
    n = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 0, rows, MAX, &total);
    printf("albums rows=%d total=%u\n", n, (unsigned)total);
    i = find(rows, n, SEL_LIB_ITEM_ALBUM, "Empty Shelf");
    check(i >= 0, "an album with no songs is listed");
    check(i < 0 || rows[i].songs == 0, "the empty album shows 0 songs");
    i = find(rows, n, SEL_LIB_ITEM_ALBUM, "zeta tunes");
    check(i >= 0 && rows[i].songs == 2 && rows[i].added == 2, "an album counts its songs and the newest added from album_items");
    check(i < 0 || strcmp(rows[i].format, "mod") == 0, "the album format comes from its songs");
    check(n > 0 && strcmp(rows[0].name, "apple") == 0, "albums start at 'apple' (case-insensitive A-Z)");
    sorted(rows, n, "albums");

    /* artists */
    n = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST), 0, rows, MAX, &total);
    printf("artists rows=%d total=%u\n", n, (unsigned)total);
    check(find(rows, n, SEL_LIB_ITEM_ARTIST, "Lonely Ghost") >= 0, "an artist named only on an album is listed");
    i = find(rows, n, SEL_LIB_ITEM_ARTIST, "Alpha");
    if (i < 0) i = find(rows, n, SEL_LIB_ITEM_ARTIST, "alpha");
    check(i >= 0 && rows[i].songs == 2, "two spellings of one artist are one row with both songs");
    check(n == 5, "five artists: alpha, beta, delta, Gamma, Lonely Ghost");
    sorted(rows, n, "artists");
    i = find(rows, n, SEL_LIB_ITEM_ARTIST, "beta");
    check(i >= 0 && strcmp(rows[i].format, "mod") == 0, "the artist format comes from its songs");
    /* a second read answers the format from artist_items.fmt; a new song sets it NULL again and the read rescans */
    sql(db, "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES"
            "('local:7','local','7.xm','s7','beta','',7),('local:8','local','8.xm','s8','beta','',8),('local:9','local','9.xm','s9','beta','',9)");
    n = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST), 0, rows, MAX, &total);
    i = find(rows, n, SEL_LIB_ITEM_ARTIST, "beta");
    check(i >= 0 && rows[i].songs == 5 && strcmp(rows[i].format, "xm") == 0, "a new song moves the artist's count and format");

    /* paging, alone and mixed with other kinds */
    windows(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), "albums");
    windows(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST), "artists");
    windows(lib, SEL_LIB_ITEM_ALL, "all");
    windows(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), "artists and albums");
    windows_match(lib, SEL_LIB_ITEM_ALL, "a", "all, filter a");
    windows_match(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), "e", "albums, filter e");
    n = sel_library_items_match(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 0, rows, 1, &total, "E");
    check(n == 1 && total == 4, "a filter counts every match (apple, Empty Shelf, Only Here, zeta tunes), not the window");
    check(n == 1 && strcmp(rows[0].name, "apple") == 0, "the first filtered window starts at the first match");
    n = sel_library_items_match(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 3, rows, 2, &total, "e");
    check(n == 1 && total == 4 && strcmp(rows[0].name, "zeta tunes") == 0, "a filtered window skips matches only (offset 3 = 4th match)");
    n = sel_library_items_match(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), 9, rows, 2, &total, "e");
    check(n == 0 && total == 4, "a filtered window past the end still reports the filtered total");

    /* a cancelled read stops at the first row, before any per-row format scan (CHIP-SNAPPY-8C4F) */
    sql(db, "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES('local:10','local','10.xm','s10','delta','',10)");
    sel_library_items_cancel(lib, 1);
    n = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST), 0, rows, MAX, &total);
    sel_library_items_cancel(lib, 0);
    check(n <= 0, "a cancelled artists read returns no rows");
    {
        sqlite3_stmt* st = NULL;
        int null_fmt = 0;
        if (sqlite3_prepare_v2(db, "SELECT fmt IS NULL FROM artist_items WHERE name='delta'", -1, &st, NULL) == SQLITE_OK &&
            sqlite3_step(st) == SQLITE_ROW) null_fmt = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        check(null_fmt == 1, "a cancelled read leaves the artist format unscanned");
    }
    n = sel_library_items(lib, SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST), 0, rows, MAX, &total);
    i = find(rows, n, SEL_LIB_ITEM_ARTIST, "delta");
    check(i >= 0 && rows[i].songs == 2, "the read after a cancel works again");

    sel_library_close(lib);
    if (fails == 0) printf("items_paged_ok\n");
    return fails != 0;
}
