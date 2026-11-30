/* I1392a/o-8C4F: where songs.genre comes from, and which writer wins (design 2026-11-30-genres-page.md 1.2).
 * Precedence: user edit (sticker tag.genre) > source or file tag (rank 3, a scan row's genre or a source "genre" note) >
 * DEViLBOX lookup (rank 2, SEL_GENRE_APPLY) > format-family fallback (rank 1: "Amiga" for tracker and Amiga formats, "C64" for
 * SID, "Chip" for other chip formats, none for plain music files). Sentinel: "library_genre_source_ok". */
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include "db_internal.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void scan(sel_library* lib, const char* source, const char* path, const char* genre) {
    sel_scan_row row;
    sel_scan_batch b;
    sel_message reply;

    memset(&row, 0, sizeof row);
    row.source = source;
    row.path = path;
    row.format = "x";
    row.name = path;
    row.genre = genre;
    memset(&b, 0, sizeof b);
    b.rows = &row;
    b.count = 1;
    b.now = 1;
    check(sel_library_request(lib, SEL_LIB_REQ_SCAN_BATCH, &b, &reply) && reply.args[1].v.i == 0, "scan batch");
}

static void note(sel_library* lib, const char* source, const char* path, const char* genre) {
    sel_sticker st = {"genre", genre};
    sel_annotation a;
    sel_annotate_batch b;
    sel_message reply;

    memset(&a, 0, sizeof a);
    a.path = path;
    a.stickers = &st;
    a.sticker_n = 1;
    b.source = source;
    b.items = &a;
    b.count = 1;
    check(sel_library_request(lib, SEL_LIB_REQ_ANNOTATE, &b, &reply) && reply.args[1].v.i == 0, "annotate");
}

static void lookup(sel_library* lib, const char* key, const char* genre) {
    sel_genre_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_GENRE_APPLY;
    op.key = key;
    op.value = genre;
    check(sel_genre_call(lib, &op, NULL) >= 0, "genre apply");
}

static void source_genre(sel_library* lib, const char* key, const char* genre) {
    sel_genre_op op;

    memset(&op, 0, sizeof op);
    op.op = SEL_GENRE_SOURCE;
    op.key = key;
    op.value = genre;
    check(sel_genre_call(lib, &op, NULL) >= 0, "source genre apply");
}

static void genre_is(sel_library* lib, const char* key, const char* want, int prov, const char* what) {
    sqlite3_stmt* st = NULL;
    const char* got = NULL;
    int p = -1;

    if (sqlite3_prepare_v2(lib->db, "SELECT genre, genre_prov FROM songs WHERE key = ?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) {
            got = (const char*)sqlite3_column_text(st, 0);
            p = sqlite3_column_int(st, 1);
        }
    }
    if (want == NULL ? got != NULL : (got == NULL || strcmp(got, want) != 0 || p != prov)) {
        printf("FAIL %s: genre '%s' rank %d, want '%s' rank %d\n", what, got != NULL ? got : "(null)", p, want != NULL ? want : "(null)",
               prov);
        fails++;
    }
    sqlite3_finalize(st);
}

int main(void) {
    sel_library* lib = sel_library_open(sel_host_default(), sel_machine_fake("a060"), 0, ":memory:");

    check(lib != NULL, "open");
    if (lib == NULL) return 1;

    /* I1392o: the family fallback */
    check(sel_genre_of_family("pub/modules/Protracker/x/a.mod") != NULL && strcmp(sel_genre_of_family("a.mod"), "Amiga") == 0,
          "tracker module is Amiga");
    check(strcmp(sel_genre_of_family("MUSICIANS/L/LMan/a.sid"), "C64") == 0, "SID is C64");
    check(strcmp(sel_genre_of_family("x/a.nsf"), "Chip") == 0, "NSF is Chip");
    check(sel_genre_of_family("music/a.mp3") == NULL, "MP3 has no family genre");

    scan(lib, "modland", "pub/modules/Protracker/x/a.mod", NULL);
    genre_is(lib, "modland:pub/modules/Protracker/x/a.mod", "Amiga", 1, "fallback on a fresh module");
    scan(lib, "local", "/music/a.mp3", NULL);
    genre_is(lib, "local:/music/a.mp3", NULL, 0, "plain music file stays without genre");

    /* I1392a: a lookup beats the fallback; a later rescan without a tag keeps the lookup */
    lookup(lib, "modland:pub/modules/Protracker/x/a.mod", "Techno");
    genre_is(lib, "modland:pub/modules/Protracker/x/a.mod", "Techno", 2, "lookup beats fallback");
    scan(lib, "modland", "pub/modules/Protracker/x/a.mod", NULL);
    genre_is(lib, "modland:pub/modules/Protracker/x/a.mod", "Techno", 2, "rescan fallback keeps lookup");

    /* source or file tag (scan row genre) beats the lookup; a lookup never replaces it */
    scan(lib, "modland", "pub/modules/Protracker/x/a.mod", "Chiptune");
    genre_is(lib, "modland:pub/modules/Protracker/x/a.mod", "Chiptune", 3, "source tag beats lookup");
    lookup(lib, "modland:pub/modules/Protracker/x/a.mod", "Techno");
    genre_is(lib, "modland:pub/modules/Protracker/x/a.mod", "Chiptune", 3, "lookup never replaces a source tag");

    /* Hippo/UHC "genre" note: rank 3 over the fallback */
    scan(lib, "hippo", "C64Music/b.sid", NULL);
    genre_is(lib, "hippo:C64Music/b.sid", "C64", 1, "SID fallback");
    note(lib, "hippo", "C64Music/b.sid", "Demo");
    genre_is(lib, "hippo:C64Music/b.sid", "Demo", 3, "genre note beats fallback");
    scan(lib, "hippo", "C64Music/b.sid", NULL);
    genre_is(lib, "hippo:C64Music/b.sid", "Demo", 3, "resync keeps the note genre");

    /* I1392l: a DeepSID genre tag (SEL_GENRE_SOURCE) is rank 3: beats fallback and lookup, never a user edit */
    scan(lib, "hvsc", "C64Music/d.sid", NULL);
    genre_is(lib, "hvsc:C64Music/d.sid", "C64", 1, "SID fallback before DeepSID");
    source_genre(lib, "hvsc:C64Music/d.sid", "Rock");
    genre_is(lib, "hvsc:C64Music/d.sid", "Rock", 3, "DeepSID genre beats fallback");
    lookup(lib, "hvsc:C64Music/d.sid", "Techno");
    genre_is(lib, "hvsc:C64Music/d.sid", "Rock", 3, "lookup never replaces the DeepSID genre");

    /* the user edit outranks every writer */
    check(sqlite3_exec(lib->db, "INSERT INTO stickers(key, name, value) VALUES('hippo:C64Music/b.sid','tag.genre','Jazz');"
                                "UPDATE songs SET genre='Jazz' WHERE key='hippo:C64Music/b.sid'",
                       NULL, NULL, NULL) == SQLITE_OK,
          "user edit");
    scan(lib, "hippo", "C64Music/b.sid", "Rock");
    note(lib, "hippo", "C64Music/b.sid", "Pop");
    lookup(lib, "hippo:C64Music/b.sid", "Techno");
    source_genre(lib, "hippo:C64Music/b.sid", "Metal");
    genre_is(lib, "hippo:C64Music/b.sid", "Jazz", 3, "user edit survives scan, note, lookup and DeepSID");

    sel_library_close(lib);
    if (fails == 0) puts("library_genre_source_ok");
    return fails != 0;
}
