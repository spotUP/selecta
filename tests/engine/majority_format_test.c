/* I691c: the majority format (platform family) of an item's songs, through the real builders: the Your Library list
 * (sel_engine_library_items), a collection shelf (sel_library_collection) and the Home view (sel_library_home + sel_view_set_home).
 * Design: thoughts/shared/research/2026-10-29-i691-platform-covers.md section 4.
 * Fixture: Mixed = 1 mp3 first, then 3 mod (the minority song comes first, so first-song logic fails); Tied = 2 xm + 2 mod
 * (tie goes to the earlier family, Amiga before PC Tracker); Plain = mp3 + ogg (Music only when alone); Stray = 1 mp3 + 1 xm (Music
 * loses to any other family). library_items_calls is the sentinel that the call reached the library. */
#include <selecta/engine.h>
#include <selecta/gui/gui_genart.h>
#include <selecta/host.h>
#include <selecta/library_item.h>
#include <selecta/machine.h>
#include <selecta/registry.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "db/db.h"
#include "db/db_internal.h"
#include "engine_test_db_lock.h"
#include "view.h"

static int g_fail;

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static uint32_t fam(const char* name_or_ext) { return sel_platform_of_ext(name_or_ext); }

typedef struct shelf_ctx {
    char fmt[4][16];
    char name[4][32];
    uint32_t n;
} shelf_ctx;

static void count_row(void* ctx, const char* const* f) {
    (void)f;
    (*(unsigned*)ctx)++;
}

static void shelf_row(void* ctx, const char* const* f) {
    shelf_ctx* k = (shelf_ctx*)ctx;

    if (k->n >= 4u) return;
    snprintf(k->name[k->n], sizeof k->name[0], "%s", f[1]);
    snprintf(k->fmt[k->n], sizeof k->fmt[0], "%s", f[5]);
    k->n++;
}

static const sel_engine_library_item* find(const sel_engine_library_item* rows, uint32_t n, uint32_t kind, const char* name) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (rows[i].kind == kind && strcmp(rows[i].name, name) == 0) return &rows[i];
    }
    return NULL;
}

int main(void) {
    const sel_host* host = sel_host_default();
    char dir[] = "/tmp/selecta_majfmt_XXXXXX";
    char db[256], *err = NULL;
    static sel_engine_library_item all[64];
    sel_engine_config cfg;
    sel_engine* e;
    sel_library* lib;
    sel_engine_stats st0, st1;
    sel_view v;
    shelf_ctx sc;
    uint32_t n, total = 0, i, lines = 0;
    const sel_engine_library_item* it;
    int seen_tile = 0;

    if (mkdtemp(dir) == NULL) return 2;
    snprintf(db, sizeof db, "%s/lib.db", dir);
    CHECK(sel_registry_init(host) > 0);
    lib = sel_library_open(host, sel_machine_probe(host), 0, db);
    CHECK(lib != NULL);
    memset(&cfg, 0, sizeof cfg);
    cfg.library = lib;
    cfg.registry_count = sel_registry_count;
    cfg.registry_get = sel_registry_get;
    e = sel_engine_create(host, &cfg);
    CHECK(e != NULL);
    if (lib == NULL || e == NULL) return 2;

    db_enter(lib);
    CHECK(sqlite3_exec(lib->db,
                       "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES"
                       "('local:m0.mp3','local','m0.mp3','m0','Ann','Mixed',1),('local:m1.mod','local','m1.mod','m1','Ann','Mixed',2),"
                       "('local:m2.mod','local','m2.mod','m2','Ann','Mixed',3),('local:m3.mod','local','m3.mod','m3','Ann','Mixed',4),"
                       "('local:t0.xm','local','t0.xm','t0','Bob','Tied',5),('local:t1.xm','local','t1.xm','t1','Bob','Tied',6),"
                       "('local:t2.mod','local','t2.mod','t2','Bob','Tied',7),('local:t3.mod','local','t3.mod','t3','Bob','Tied',8),"
                       "('local:p0.mp3','local','p0.mp3','p0','Cy','Plain',9),('local:p1.ogg','local','p1.ogg','p1','Cy','Plain',10),"
                       "('local:s0.mp3','local','s0.mp3','s0','Di','Stray',11),('local:s1.xm','local','s1.xm','s1','Di','Stray',12);"
                       "INSERT INTO songs(key, source, path, name, artist, album, added) VALUES"
                       "('csdb:1','csdb','a.mod','o1','Eve','Opq',13),('csdb:2','csdb','b.mod','o2','Eve','Opq',14);"
                       "INSERT INTO playlists(name) VALUES('Mod Mix');"
                       "INSERT INTO playlist_entries(playlist_id, pos, key) VALUES(1,0,'local:m0.mp3'),(1,1,'local:m1.mod'),"
                       "(1,2,'local:m2.mod');"
                       "INSERT INTO playlists(name) VALUES('Opaque Keys');"
                       "INSERT INTO playlist_entries(playlist_id, pos, key) VALUES(2,0,'csdb:1'),(2,1,'csdb:2');"
                       "INSERT INTO history(key, played_at) VALUES('local:m1.mod',500),('local:t2.mod',400);",
                       NULL, NULL, &err) == SQLITE_OK);
    db_leave(lib);

    /* 1. The Your Library list through the engine entry. */
    sel_engine_stats_get(e, &st0);
    n = sel_engine_library_items(e, SEL_LIB_ITEM_ALL, 0, all, 64u, &total);
    sel_engine_stats_get(e, &st1);
    CHECK(st1.library_items_calls == st0.library_items_calls + 1u); /* sentinel: the call reached the library */
    CHECK(n >= 9u);
    it = find(all, n, SEL_LIB_ITEM_ALBUM, "Mixed");
    CHECK(it != NULL && it->format[0] != '\0' && fam(it->format) == SEL_PLATFORM_FAMILY_AMIGA); /* 3 mod beat 1 mp3 */
    it = find(all, n, SEL_LIB_ITEM_ALBUM, "Tied");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_AMIGA); /* 2 mod / 2 xm: Amiga before PC Tracker */
    it = find(all, n, SEL_LIB_ITEM_ALBUM, "Plain");
    CHECK(it != NULL && it->format[0] != '\0' && fam(it->format) == SEL_PLATFORM_FAMILY_MUSIC); /* Music when alone */
    it = find(all, n, SEL_LIB_ITEM_ALBUM, "Stray");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_PC_TRACKER); /* one tracker song beats a stray mp3 */
    it = find(all, n, SEL_LIB_ITEM_ARTIST, "Bob");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_AMIGA);
    it = find(all, n, SEL_LIB_ITEM_PLAYLIST, "Mod Mix");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_AMIGA);
    /* I1291: the sidebar tile tallies the same strings as the page hero (the playlist's entry keys, desktop_ui pls_key), never the
     * songs.path behind them: keys without an extension are Music on both, even when the path says .mod. */
    it = find(all, n, SEL_LIB_ITEM_PLAYLIST, "Opaque Keys");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_MUSIC);

    /* 2. A collection shelf: the artist's albums carry the album's format in field 5. */
    memset(&sc, 0, sizeof sc);
    CHECK(sel_library_collection(lib, SEL_LIB_ITEM_ARTIST, "Bob", SEL_COLL_ALBUMS, shelf_row, &sc) >= 0);
    CHECK(sc.n == 1u && strcmp(sc.name[0], "Tied") == 0 && sc.fmt[0][0] != '\0' && fam(sc.fmt[0]) == SEL_PLATFORM_FAMILY_AMIGA);
    memset(&sc, 0, sizeof sc);
    CHECK(sel_library_collection(lib, SEL_LIB_ITEM_ARTIST, "Ann", SEL_COLL_ALBUMS, shelf_row, &sc) >= 0);
    CHECK(sc.n == 1u && sc.fmt[0][0] != '\0' && fam(sc.fmt[0]) == SEL_PLATFORM_FAMILY_AMIGA);

    /* 3. Home: the album tile of the played album, through the library text and the view parser. */
    memset(&v, 0, sizeof v);
    CHECK(sel_view_init(&v, host, 20u));
    CHECK(sel_library_home(lib, 10, v.htext, SEL_VIEW_HOME_TEXT_MAX, &lines));
    sel_view_set_home(&v, v.htext);
    for (i = 0; i < v.frow_n; i++) {
        /* I678j: Home item cards ("#<kind>:<id>") carry the item's majority format after 0x1d like the song shelf tiles do. */
        if (v.frows[i].item_kind == SEL_LIB_ITEM_ALBUM + 1u && strcmp(v.frows[i].text, "Mixed") == 0) {
            seen_tile = 1;
            CHECK(v.frows[i].format != NULL && v.frows[i].format[0] != '\0' && fam(v.frows[i].format) == SEL_PLATFORM_FAMILY_AMIGA);
        }
    }
    CHECK(seen_tile);

    /* 4. I838: a source's format survives an unrelated write. Before, the answer lived in a memory cache stamped with
     * sqlite3_total_changes64, so a play or a pin emptied it and the next Sources reply rescanned every song of the source (Modland:
     * 516 000 paths, seconds on the worker). sel_db_majority_scans counts those scans: zero after the write. Then a real change to the
     * source (more sid songs than mod songs) must move the answer. */
    db_enter(lib);
    CHECK(sqlite3_exec(lib->db,
                       "WITH RECURSIVE c(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM c WHERE i<199)"
                       " INSERT INTO songs(key, source, path, name, added) SELECT 'big:a'||i||'.mod','big','a'||i||'.mod','a'||i,100+i FROM c;",
                       NULL, NULL, &err) == SQLITE_OK);
    db_leave(lib);
    n = sel_engine_library_items(e, 1u << SEL_LIB_ITEM_SOURCE, 0, all, 64u, &total);
    it = find(all, n, SEL_LIB_ITEM_SOURCE, "big");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_AMIGA);
    db_enter(lib);
    CHECK(sqlite3_exec(lib->db, "INSERT INTO history(key, played_at) VALUES('local:m2.mod',600);", NULL, NULL, &err) == SQLITE_OK);
    db_leave(lib);
    {
        unsigned long scans0 = sel_db_majority_scans();

        sel_engine_stats_get(e, &st0);
        n = sel_engine_library_items(e, 1u << SEL_LIB_ITEM_SOURCE, 0, all, 64u, &total);
        sel_engine_stats_get(e, &st1);
        CHECK(st1.library_items_calls == st0.library_items_calls + 1u); /* the reply came from the library, not a reply cache */
        printf("I838 scans after unrelated write: %lu\n", sel_db_majority_scans() - scans0);
        CHECK(sel_db_majority_scans() == scans0); /* no source rescanned after a write that touches no source */
        it = find(all, n, SEL_LIB_ITEM_SOURCE, "big");
        CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_AMIGA);
    }
    db_enter(lib);
    CHECK(sqlite3_exec(lib->db,
                       "WITH RECURSIVE c(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM c WHERE i<299)"
                       " INSERT INTO songs(key, source, path, name, added) SELECT 'big:c'||i||'.sid','big','c'||i||'.sid','c'||i,400+i FROM c;",
                       NULL, NULL, &err) == SQLITE_OK);
    db_leave(lib);
    n = sel_engine_library_items(e, 1u << SEL_LIB_ITEM_SOURCE, 0, all, 64u, &total);
    it = find(all, n, SEL_LIB_ITEM_SOURCE, "big");
    CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_COMMODORE_64); /* 300 sid beat 200 mod: the stored answer moved */

    /* B39-REGRESSION-8C4F: an artist row's format seeks the person's composers; it must not run sel_person() on every composer
     * (77k artists x 18k composers on the real library kept the sidebar on its old Artists list for minutes). The reversed
     * spelling "brimble allister" is still the artist's composer credit. */
    {
        char fmt[32];
        unsigned long calls0;

        db_enter(lib);
        CHECK(sqlite3_exec(lib->db,
                           "WITH RECURSIVE c(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM c WHERE i<499)"
                           " INSERT INTO composers(canon, display, songs) SELECT 'composer '||i,'Composer '||i,1 FROM c;"
                           "INSERT INTO songs(key, source, path, name, artist, added) VALUES"
                           "('local:ab0.xm','local','ab0.xm','ab0','Allister Brimble',900),('local:ab1.sid','local','ab1.sid','ab1','',901),"
                           "('local:ab2.sid','local','ab2.sid','ab2','',902),('local:ab3.sid','local','ab3.sid','ab3','',903);"
                           "INSERT INTO song_composers(song_key, canon, display) VALUES('local:ab1.sid','brimble allister','Brimble, Allister'),"
                           "('local:ab2.sid','brimble allister','Brimble, Allister'),('local:ab3.sid','brimble allister','Brimble, Allister');",
                           NULL, NULL, &err) == SQLITE_OK);
        calls0 = sel_db_person_calls();
        sel_db_majority_format_cached(lib->db, SEL_LIB_ITEM_ARTIST, "Allister Brimble", fmt, sizeof fmt);
        printf("B39 sel_person calls for one artist format: %lu\n", sel_db_person_calls() - calls0);
        CHECK(sel_db_person_calls() - calls0 < 100u); /* was > 1000: two scans of 500+ composers */
        CHECK(fam(fmt) == SEL_PLATFORM_FAMILY_COMMODORE_64); /* the three composer credits (sid) outvote the one artist song (xm) */
        db_leave(lib);
    }

    /* ARTIST-CHIP-SLOW-8C4F: an Artists read stamps each row's format from the row's own song count, so a write that adds a song
     * for one artist rescans that artist only. Before, the stamp held the songs generation and ran PERSON_IDS per row: every
     * sync re-ran the majority scan of every artist (9.6 s for a 16 384-row read of the real library) and a warm read still
     * paid 0.4 ms a row for the stamp. */
    {
        const uint32_t art = 1u << SEL_LIB_ITEM_ARTIST; /* composer rows keep the generation stamp (composers table counts) */
        unsigned long scans0;

        n = sel_engine_library_items(e, art, 0, all, 64u, &total);
        CHECK(find(all, n, SEL_LIB_ITEM_ARTIST, "Allister Brimble") != NULL);
        db_enter(lib);
        CHECK(sqlite3_exec(lib->db,
                           "INSERT INTO songs(key, source, path, name, artist, added) VALUES('local:nw.mod','local','nw.mod','nw','Newcomer',950);",
                           NULL, NULL, &err) == SQLITE_OK);
        db_leave(lib);
        scans0 = sel_db_majority_scans();
        n = sel_engine_library_items(e, art, 0, all, 64u, &total);
        printf("8C4F artist scans after one new song: %lu\n", sel_db_majority_scans() - scans0);
        CHECK(sel_db_majority_scans() - scans0 <= 1u); /* only Newcomer; was every artist row */
        it = find(all, n, SEL_LIB_ITEM_ARTIST, "Allister Brimble");
        CHECK(it != NULL && fam(it->format) == SEL_PLATFORM_FAMILY_COMMODORE_64); /* the cached answer, same as the direct call above */
    }

    /* ARTIST-ONLINE-SONGS-8C4F: clicking Mortimer Twang on the Artists chip listed two songs (Johan 2026-12-07). His online songs
     * credit him with others ("Mortimer Twang,Ganja" on amp); every such song belongs on his page, from every source. The co-credit
     * row keeps its own page, and "Brimble, Allister" is still one person, not two. */
    {
        unsigned got = 0;

        db_enter(lib);
        CHECK(sqlite3_exec(lib->db,
                           "INSERT INTO songs(key, source, path, name, artist, added) VALUES"
                           "('modland:mt0.mod','modland','mt0.mod','mt0','Mortimer Twang',960),"
                           "('amp:mt1.mod','amp','mt1.mod','mt1','Mortimer Twang,Ganja',961),"
                           "('amp:mt2.mod','amp','mt2.mod','mt2','Subi,Mortimer Twang',962),"
                           "('modulespl:mt3.xm','modulespl','mt3.xm','mt3','mortimer twang',963),"
                           "('amp:mt4.mod','amp','mt4.mod','mt4','Mortimer Twangy',964),"
                           "('aminet:ab5.mod','aminet','ab5.mod','ab5','Brimble, Allister',965);",
                           NULL, NULL, &err) == SQLITE_OK);
        db_leave(lib);
        CHECK(sel_library_collection(lib, SEL_LIB_ITEM_ARTIST, "Mortimer Twang", SEL_COLL_SONGS, count_row, &got) >= 0);
        printf("8C4F Mortimer Twang page songs: %u\n", got);
        CHECK(got == 4u); /* was 2: the two co-credits were missing */
        got = 0;
        CHECK(sel_library_collection(lib, SEL_LIB_ITEM_ARTIST, "Ganja", SEL_COLL_SONGS, count_row, &got) >= 0);
        CHECK(got == 1u); /* the co-credit song is on Ganja's page too */
        got = 0;
        CHECK(sel_library_collection(lib, SEL_LIB_ITEM_ARTIST, "Mortimer Twang,Ganja", SEL_COLL_SONGS, count_row, &got) >= 0);
        CHECK(got == 1u); /* the co-credit row's own page */
        got = 0;
        CHECK(sel_library_collection(lib, SEL_LIB_ITEM_ARTIST, "Brimble", SEL_COLL_SONGS, count_row, &got) >= 0);
        CHECK(got == 0u); /* "Brimble, Allister" is Last, First: Allister Brimble's song, not a Brimble co-credit */
    }

    sel_engine_destroy(e);
    sel_library_close(lib);
    printf(g_fail == 0 ? "majority_format_ok\n" : "majority_format_test: %d FAIL\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
