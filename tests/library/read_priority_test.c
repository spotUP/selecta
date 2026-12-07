/* 8c4f row 4b (design chip-snappy-8c4f.md "Row 4 replaced: reads jump the queue"): a read queued behind a long sync write batch
 * runs within one slice (scan.c SCAN_SLICE_MS), and the sliced batch still writes every row.
 *   1. Grow one SEL_LIB_REQ_SCAN_BATCH until it alone takes at least 4 x BUDGET_MS (no reader waits, so it is one transaction).
 *   2. Send a batch of the same size from a sync thread; 30 ms in, the main thread makes a read (sel_library_liked).
 *      Before row 4b the read waited for the whole batch; now it must return within BUDGET_MS.
 *   3. Every row of both batches is in `songs` (whole slices only, none lost between them).
 * argv[1]: database path (a file is slower and closer to the app); default ":memory:". */
#define _POSIX_C_SOURCE 200809L
#include <selecta/host.h>
#include <selecta/machine.h>
#include "db.h"
#include "db_internal.h"
#include <pthread.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { MAX_ROWS = 32000, BUDGET_MS = 60 }; /* the slice is ~20 ms; the rest is margin for a loaded CI machine */

static sel_scan_row rows[MAX_ROWS];
static char paths[MAX_ROWS][32];
static sel_library* lib;
static const sel_host* host;
static uint32_t nrows;
static int batch_ok;
static int fails;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static uint32_t now_ms(void) {
    return host->clock_ms(host);
}

static void fill(int gen) {
    uint32_t i;

    memset(rows, 0, sizeof rows);
    for (i = 0; i < nrows; i++) {
        snprintf(paths[i], sizeof paths[i], "g%d/song%05u.mod", gen, (unsigned)i);
        rows[i].source = "testsrc";
        rows[i].path = paths[i];
        rows[i].name = paths[i];
        rows[i].artist = "A";
        rows[i].album = "";
        rows[i].md5 = "";
        rows[i].format = "ProTracker";
    }
}

static void* writer(void* arg) {
    sel_scan_batch b;
    sel_message reply;

    (void)arg;
    memset(&b, 0, sizeof b);
    b.rows = rows;
    b.count = nrows;
    b.now = 1000;
    memset(&reply, 0, sizeof reply);
    batch_ok = sel_library_request(lib, SEL_LIB_REQ_SCAN_BATCH, &b, &reply) && reply.args[1].v.i == 0
               && reply.args[0].v.i == (int)nrows;
    return NULL;
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : ":memory:";
    struct timespec ts = {0, 30000000L};
    pthread_t th;
    uint32_t t, alone = 0, wait, total = 0;
    sqlite3_stmt* st = NULL;
    sqlite3_int64 songs = -1;
    int gen = 0;

    if (strcmp(path, ":memory:") != 0) remove(path);
    host = sel_host_default();
    lib = sel_library_open(host, sel_machine_fake("a060"), 0, path);
    check(lib != NULL, "open");
    if (lib == NULL) return 1;

    for (nrows = 500;; nrows *= 2) {
        fill(gen++);
        t = now_ms();
        writer(NULL);
        alone = now_ms() - t;
        check(batch_ok, "batch alone");
        total += nrows;
        if (!batch_ok || alone >= 4u * BUDGET_MS || nrows * 2u > MAX_ROWS) break;
    }
    printf("batch rows=%u alone_ms=%u\n", (unsigned)nrows, (unsigned)alone);
    check(alone >= 2u * BUDGET_MS, "the batch is long enough to prove the read jumped it");

    fill(gen++);
    check(pthread_create(&th, NULL, writer, NULL) == 0, "writer thread");
    nanosleep(&ts, NULL);
    t = now_ms();
    (void)sel_library_liked(lib, "testsrc:none");
    wait = now_ms() - t;
    pthread_join(th, NULL);
    total += nrows;
    printf("read wait_ms=%u (budget %u)\n", (unsigned)wait, (unsigned)BUDGET_MS);
    check(wait <= BUDGET_MS, "a read behind a sync batch waits at most one slice");
    check(batch_ok, "the sliced batch reports every row written");

    if (sqlite3_prepare_v2(lib->db, "SELECT count(*) FROM songs", -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
        songs = sqlite3_column_int64(st, 0);
    }
    sqlite3_finalize(st);
    printf("songs=%lld want=%u\n", (long long)songs, (unsigned)total);
    check(songs == (sqlite3_int64)total, "every row of the sliced batch is stored");

    sel_library_close(lib);
    if (strcmp(path, ":memory:") != 0) remove(path);
    if (fails == 0) printf("read_priority_ok\n");
    return fails != 0;
}
