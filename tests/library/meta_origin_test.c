/* I285n2b (design 2026-11-25-i285n2-merge-saved-row sections 3 and 10): SEL_LIB_REQ_MERGE_ORIGIN fixtures. A saved file row carries sticker
 * origin = the online key; the merge moves the online row's user data onto the file (file value wins, online fills gaps) and drops the
 * online row. The sel_meta_key route ORIGIN (I285n2e) is tested here too. */
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include "db_internal.h"
#include <stdio.h>
#include <string.h>

static int fails;

static int count(sqlite3* db, const char* sql) {
    sqlite3_stmt* st = NULL;
    int n = -1;

    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

static void expect(sqlite3* db, const char* sql, int want, const char* what) {
    int got = count(db, sql);

    if (got != want) {
        printf("FAIL %s: got %d want %d\n", what, got, want);
        fails++;
    }
}

static int merge(sel_library* lib) {
    sel_message reply;

    memset(&reply, 0, sizeof reply);
    if (!sel_library_request(lib, SEL_LIB_REQ_MERGE_ORIGIN, NULL, &reply) || reply.args[1].v.i != 0) {
        printf("FAIL merge request rc\n");
        fails++;
        return -1;
    }
    return (int)reply.args[0].v.i;
}

int main(void) {
    sel_library* lib = sel_library_open(sel_host_default(), sel_machine_fake("a060"), 0, ":memory:");
    sqlite3* db;

    if (lib == NULL) return 1;
    db = lib->db;
    if (sqlite3_exec(db,
                     "INSERT INTO songs(key, source, path, name, artist, md5, format) VALUES"
                     "('local:/m/aaaaaaaaaaa.m4a','local','/m/aaaaaaaaaaa.m4a','Tune','Eve','','m4a'),"
                     "('youtube:aaaaaaaaaaa','youtube','aaaaaaaaaaa','Tune','Eve','','youtube'),"
                     "('local:/m/b.m4a','local','/m/b.m4a','Other','Eve','','m4a'),"
                     "('youtube:bbbbbbbbbbb','youtube','bbbbbbbbbbb','Other','Eve','','youtube'),"
                     "('local:/m/orphan.m4a','local','/m/orphan.m4a','Orphan','Eve','','m4a');"
                     "INSERT INTO stickers VALUES('local:/m/aaaaaaaaaaa.m4a','origin','youtube:aaaaaaaaaaa'),"
                     "('youtube:aaaaaaaaaaa','lengths_ms','1000'),('youtube:aaaaaaaaaaa','tag.x','online'),"
                     "('local:/m/aaaaaaaaaaa.m4a','tag.y','file'),"
                     "('local:/m/b.m4a','origin','youtube:bbbbbbbbbbb'),"
                     "('local:/m/orphan.m4a','origin','youtube:ccccccccccc');" /* online row gone: nothing to merge */
                     "INSERT INTO ratings(key, rating) VALUES('local:/m/aaaaaaaaaaa.m4a',5),('youtube:aaaaaaaaaaa',2),('youtube:bbbbbbbbbbb',3);"
                     "INSERT INTO notes VALUES('youtube:aaaaaaaaaaa','online note');"
                     "INSERT INTO history(key, played_at) VALUES('local:/m/aaaaaaaaaaa.m4a',1),('youtube:aaaaaaaaaaa',2),('youtube:aaaaaaaaaaa',3);"
                     "INSERT INTO cues VALUES('youtube:aaaaaaaaaaa',0,10,'x'),('local:/m/b.m4a',0,5,'f'),('youtube:bbbbbbbbbbb',0,9,'o'),"
                     "('youtube:bbbbbbbbbbb',1,19,'o');"
                     "INSERT INTO liked VALUES('youtube:aaaaaaaaaaa',1);",
                     NULL, NULL, NULL) != SQLITE_OK) {
        printf("FAIL fixture: %s\n", sqlite3_errmsg(db));
        return 1;
    }
    if (merge(lib) != 2) {
        printf("FAIL merged count\n");
        fails++;
    }
    expect(db, "SELECT count(*) FROM songs WHERE key LIKE 'youtube:%'", 0, "online rows gone");
    expect(db, "SELECT count(*) FROM songs WHERE key LIKE 'local:%'", 3, "file rows stay");
    expect(db, "SELECT rating FROM ratings WHERE key='local:/m/aaaaaaaaaaa.m4a'", 5, "file rating wins");
    expect(db, "SELECT rating FROM ratings WHERE key='local:/m/b.m4a'", 3, "online rating fills the gap");
    expect(db, "SELECT count(*) FROM ratings WHERE key LIKE 'youtube:%'", 0, "no online rating left");
    expect(db, "SELECT count(*) FROM notes WHERE key='local:/m/aaaaaaaaaaa.m4a' AND note='online note'", 1, "online note fills the gap");
    expect(db, "SELECT count(*) FROM history WHERE key='local:/m/aaaaaaaaaaa.m4a'", 3, "play count is the sum");
    expect(db, "SELECT count(*) FROM cues WHERE key='local:/m/b.m4a'", 1, "file cues win as a set");
    expect(db, "SELECT count(*) FROM cues WHERE key='local:/m/aaaaaaaaaaa.m4a'", 1, "online cues move when the file has none");
    expect(db, "SELECT count(*) FROM cues WHERE key LIKE 'youtube:%'", 0, "no online cue left");
    expect(db, "SELECT count(*) FROM liked WHERE key='local:/m/aaaaaaaaaaa.m4a'", 1, "like moves");
    expect(db, "SELECT count(*) FROM stickers WHERE key LIKE 'youtube:%'", 0, "no online sticker left");
    expect(db, "SELECT count(*) FROM stickers WHERE key='local:/m/aaaaaaaaaaa.m4a' AND name='lengths_ms'", 0, "online length dropped");
    expect(db, "SELECT count(*) FROM stickers WHERE key='local:/m/aaaaaaaaaaa.m4a' AND name='tag.x'", 1, "other online stickers move");
    expect(db, "SELECT count(*) FROM stickers WHERE key='local:/m/aaaaaaaaaaa.m4a' AND name='origin' AND value='youtube:aaaaaaaaaaa'", 1,
           "origin link kept");
    expect(db, "SELECT count(*) FROM stickers WHERE key='local:/m/orphan.m4a' AND name='origin'", 1, "orphan link kept");
    { /* I285n2e: the ORIGIN route; the cached row of the file key was cleared by the merge. */
        char mk[1200];

        if (sel_meta_key(db, "local:/m/aaaaaaaaaaa.m4a", mk, sizeof mk) != SEL_META_ORIGIN || strcmp(mk, "youtube:aaaaaaaaaaa") != 0) {
            printf("FAIL origin route of linked file: %s\n", mk);
            fails++;
        }
        if (sel_meta_key(db, "local:/m/orphan.m4a", mk, sizeof mk) != SEL_META_ORIGIN || strcmp(mk, "youtube:ccccccccccc") != 0) {
            printf("FAIL origin route of orphan link: %s\n", mk);
            fails++;
        }
        if (sel_meta_key(db, "youtube:zzzzzzzzzzz", mk, sizeof mk) != SEL_META_OWN) {
            printf("FAIL unlinked key not own\n");
            fails++;
        }
    }
    if (merge(lib) != 0) {
        printf("FAIL second merge not idempotent\n");
        fails++;
    }
    sel_library_close(lib);
    if (fails == 0) printf("meta_origin_ok\n");
    return fails != 0;
}
