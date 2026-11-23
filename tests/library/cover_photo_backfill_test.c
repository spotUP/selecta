/* I1488c: sel_art_photo_backfill marks covers that came from a composer photo (dz_key stills + a ds_composer row with a real photo) with the
 * 'cover_photo' marker; an album cover and a cover whose composer has no photo stay unmarked; a second run changes nothing. */
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include "db_internal.h"
#include <stdio.h>
#include <string.h>

static int fails;

static int marked(sqlite3* db, int id) {
    sqlite3_stmt* st = NULL;
    int n = 0;

    sqlite3_prepare_v2(db, "SELECT count(*) FROM artwork WHERE album_id = ?1 AND kind = 'cover_photo'", -1, &st, NULL);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

static void put(sqlite3* db, int id, const char* kind, const char* data) {
    sqlite3_stmt* st = NULL;

    sqlite3_prepare_v2(db, "INSERT INTO artwork(album_id, kind, data) VALUES(?1, ?2, ?3)", -1, &st, NULL);
    sqlite3_bind_int(st, 1, id);
    sqlite3_bind_text(st, 2, kind, -1, SQLITE_STATIC);
    sqlite3_bind_blob(st, 3, data, (int)strlen(data), SQLITE_STATIC);
    sqlite3_step(st);
    sqlite3_finalize(st);
}

#define CHECK(c, what) do { if (!(c)) { printf("FAIL %s\n", what); fails++; } } while (0)

int main(void) {
    sel_library* lib = sel_library_open(sel_host_default(), sel_machine_fake("a060"), 0, ":memory:");
    int photo, nophoto, album, a, b;

    if (lib == NULL) return 1;
    photo = sel_art_dz_id("hvsc:GAMES/A/Ace.sid");
    nophoto = sel_art_dz_id("hvsc:GAMES/B/Bee.sid");
    album = 7;
    put(lib->db, photo, "cover", "jpg");
    put(lib->db, photo, "dz_key", "hvsc:GAMES/A/Ace.sid");
    put(lib->db, sel_art_dz_id("hvsc:GAMES/A"), "ds_composer", "{\"name\":\"A\",\"photo\":\"a.jpg\"}");
    put(lib->db, nophoto, "cover", "png");
    put(lib->db, nophoto, "dz_key", "hvsc:GAMES/B/Bee.sid");
    put(lib->db, sel_art_dz_id("hvsc:GAMES/B"), "ds_composer", "{\"name\":\"B\",\"photo\":\"composer.png\"}");
    put(lib->db, album, "cover", "album");
    a = sel_art_photo_backfill(lib->db);
    CHECK(a == 1, "first run adds exactly one marker");
    CHECK(marked(lib->db, photo) == 1, "old photo cover gets the marker");
    CHECK(marked(lib->db, nophoto) == 0, "placeholder composer.png cover is not marked");
    CHECK(marked(lib->db, album) == 0, "album cover is not marked");
    b = sel_art_photo_backfill(lib->db);
    CHECK(b == 0 && marked(lib->db, photo) == 1, "second run changes nothing");
    sel_library_close(lib);
    if (fails != 0) return 1;
    printf("cover_photo_backfill_ok\n");
    return 0;
}
