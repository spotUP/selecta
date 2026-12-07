/* Library DB open, memsys5 heap and the request handler (plan Phase 1, I144
 * to I146; D-M3-1, D-M3-2). SQLite's heap is process global, so the first
 * open allocates it once through host->mem_alloc and the last close frees it;
 * further libraries (other accounts) share it. */
#include "db_internal.h"
#include "schema.h"

#include <selecta/engine.h>
#include <selecta/machine.h>

#include "../../core/count.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void* g_heap;
static uint32_t g_heap_bytes;
static uint32_t g_heap_users;
static uint32_t g_heap_allocs;

/* The smallest tier of the D-M3-2 table (machines up to 4 MiB): 512 KiB plus 32 KiB (I687c). The songs(album) index of
 * SCHEMA_V11 is one more page of the schema, and with it `library scan` into the 512 KiB heap ran out of memsys5 blocks
 * (SQLITE_NOMEM, peak 311040 of 327680 bytes of the heap part). The extra 32 KiB gives the heap part 20 KiB more. 
 * I790 (D-M3-2): the V14 indexes songs_source_format and songs_source_artist plus the source_new table pushed the :memory:
 * scan past 544 KiB again (SQLITE_NOMEM in sel_library_scan_batch, peak ~333 KB); another 32 KiB makes the tier 576 KiB.
 * I848a (D-M3-2): the V16 partial indexes songs_md5 and songs_source_path (+ I838 item_formats) outgrew it again; 608 KiB
 * still failed (memsys5 power-of-two blocks), so the tier is 640 KiB.
 * I1400c (songs_added) and I1417 (songs_artist_nocase): two more indexes, either one alone tips the :memory: scan over
 * (peak 375200 of the 640 KiB heap part); +32 KiB makes the tier 672 KiB. */
#define HEAP_SMALL_BYTES (672u * 1024u)

/* Lookaside of the small tier: 32400 bytes, just under the 32 KiB memsys5 block (the default asks 48000 -> 64 KiB). */
#define LOOKASIDE_SMALL_SLOT 1200
#define LOOKASIDE_SMALL_COUNT 27

uint32_t sel_library_heap_bytes(const sel_tag* machine) {
    unsigned long long ram =
        (unsigned long long)sel_tag_find(machine, SEL_MACHINE_FAST_RAM, 0) +
        (unsigned long long)sel_tag_find(machine, SEL_MACHINE_CHIP_RAM, 0);

    if (ram <= 4ull * 1024 * 1024) {
        return HEAP_SMALL_BYTES;
    }
    if (ram <= 16ull * 1024 * 1024) {
        return 2u * 1024u * 1024u;
    }
    if (ram <= 128ull * 1024 * 1024) {
        return 8u * 1024u * 1024u;
    }
    return 32u * 1024u * 1024u;
}

const char* sel_library_sqlite_version(void) {
    return sqlite3_libversion();
}

/* The smallest heap of the D-M3-2 table; SQLite still works in it. */
#define HEAP_FLOOR_BYTES HEAP_SMALL_BYTES

/* Page size of every database this build creates (SQLITE_DEFAULT_PAGE_SIZE). */
#define PAGE_BYTES 4096u
/* Page size of a :memory: database on the small tier (sel_library_open), and of the page slots then (heap_configure). */
#define SMALL_MEMORY_PAGE_BYTES 1024u

/* memsys5 rounds every allocation up to a power of two, and a page cache entry is a page plus SQLite's
 * header (4096 + 272 bytes on the host), so each page took 8 KB of the heap: the 41 pages of an empty
 * schema alone used 328 KB of the 512 KB tier heap and `library scan` failed with out_of_memory (I577).
 * Three eighths of the heap block become exact-size page slots (SQLITE_CONFIG_PAGECACHE) and the rest the
 * memsys5 heap; the page cache of the main database is capped at the slot count so it recycles slots
 * instead of overflowing into memsys5. */
static uint32_t g_page_slots;
static uint32_t g_soft_limit; /* nearlyFull threshold of the memsys5 heap part (I787a), applied after sqlite3_initialize */

static uint32_t page_slot_bytes(uint32_t page) {
    int hdr = 0;

    sqlite3_config(SQLITE_CONFIG_PCACHE_HDRSZ, &hdr);
    return (page + (uint32_t)hdr + 7u) & ~7u;
}

/* Splits the granted block into page slots and the memsys5 heap. A small-tier :memory: library uses 1 KiB pages (sel_library_open),
 * so its slots are cut for 1 KiB pages: 4 KiB slots left three quarters of each slot unused and the 91 pages of a V30 scan outgrew
 * the 59 slots into memsys5 (2 KiB blocks) next to the in-memory journal, and the scan ran out of the heap part; 1 KiB slots give
 * 199 slots, so every page stays out of memsys5. */
static int heap_configure(void* block, uint32_t bytes, int memory) {
    uint32_t slot = page_slot_bytes(bytes <= HEAP_SMALL_BYTES && memory ? SMALL_MEMORY_PAGE_BYTES : PAGE_BYTES);
    uint32_t slots = bytes / 8u * 3u / slot;
    uint32_t heap_bytes;
    char* heap = (char*)block + (size_t)slot * slots;

    g_page_slots = slots;
    /* Global SQLITE_CONFIG_LOOKASIDE (default for every connection), set before sqlite3_initialize next to the heap
     * config. The default lookaside (1200 x 40 = 48000 bytes) is one memsys5 request that rounds up to a 64 KiB
     * block; on the small tier 1200 x 27 = 32400 rounds to 32 KiB and frees 32 KiB of the heap part (I687d).
     * Larger tiers keep the SQLite default. */
    if (bytes <= HEAP_SMALL_BYTES) {
        sqlite3_config(SQLITE_CONFIG_LOOKASIDE, LOOKASIDE_SMALL_SLOT, LOOKASIDE_SMALL_COUNT);
    } else {
        sqlite3_config(SQLITE_CONFIG_LOOKASIDE, 1200, 40);
    }
    if (sqlite3_config(SQLITE_CONFIG_PAGECACHE, block, (int)slot, (int)slots) != SQLITE_OK) {
        return 0;
    }
    heap_bytes = bytes - slot * slots;
    if (sqlite3_config(SQLITE_CONFIG_HEAP, heap, (int)heap_bytes, 32) != SQLITE_OK) {
        return 0;
    }
    /* I787a: the sorter (CREATE INDEX, GROUP BY / ORDER BY without an index) budgeted from the page cache size
     * (cache_size * page size = the 3/8 page-slot part) but allocates from this memsys5 heap part, and its single-buffer
     * mode grows by doubling realloc (8 MiB + 16 MiB alive at once): SQLITE_NOMEM on the 594k-song v13 migration. Use the
     * per-record list mode instead (SMALL_MALLOC), which flushes a sorted run to a temp file when
     * sqlite3HeapNearlyFull() is true and the run exceeds PMASZ pages, and make nearlyFull trip at half the heap part
     * (soft limit, set after sqlite3_initialize in heap_acquire): memsys5 rounds every request up to a power of two (up to
     * 2x waste), so half the part is the most that can be requested before the real heap can run dry. A run stays
     * small: PMASZ is a sixteenth of the heap part in pages, at least 1. */
    sqlite3_config(SQLITE_CONFIG_SMALL_MALLOC, 1);
    sqlite3_config(SQLITE_CONFIG_PMASZ, (unsigned)(heap_bytes / 16u / PAGE_BYTES > 0 ? heap_bytes / 16u / PAGE_BYTES : 1u));
    g_soft_limit = heap_bytes / 2u;
    return 1;
}

/* The table size is a ceiling, not a demand: memsys5 needs one contiguous block, and on an Amiga
 * whose fast RAM is fragmented the largest free block can be far below the free total (I227: 50 MB
 * free, 16 MB largest, 32 MB asked). Halve until a block is granted, down to the floor. */
/* memory: the first user is a :memory: database (page slot size, heap_configure).
 * shortcut: the slots follow the first user only; a file library opened while a small-tier :memory: one holds the heap would put its
 * 4 KiB pages in memsys5. No caller does that (one library per process); pass the page size per open if one ever does. */
static int heap_acquire(const sel_host* host, uint32_t bytes, int memory) {
    if (g_heap_users == 0) {
        g_heap = host->mem_alloc(host, bytes, SEL_MEM_FAST);
        while (g_heap == NULL && bytes / 2 >= HEAP_FLOOR_BYTES) {
            bytes /= 2;
            g_heap = host->mem_alloc(host, bytes, SEL_MEM_FAST);
        }
        if (g_heap == NULL) {
            return 0;
        }
        g_heap_bytes = bytes;
        g_heap_allocs++;
        /* SQLite is compiled with MEMSTATUS=0; switch the counters on so sel_library_heap_peak() has data. */
        sqlite3_config(SQLITE_CONFIG_MEMSTATUS, 1);
        if (!heap_configure(g_heap, bytes, memory)) {
            host->mem_free(host, g_heap);
            g_heap = NULL;
            return 0;
        }
    }
    if (g_heap_users == 0) {
        /* The soft limit lives in mem0, which sqlite3_shutdown clears, so it is set on every first acquire. */
        sqlite3_initialize();
        sqlite3_soft_heap_limit64((sqlite3_int64)g_soft_limit);
    }
    sel_library_vfs_init();
    g_heap_users++;
    return 1;
}

static void heap_release(const sel_host* host) {
    if (g_heap_users > 0 && --g_heap_users == 0) {
        sqlite3_shutdown();
        host->mem_free(host, g_heap);
        g_heap = NULL;
    }
}

/* Caps the main page cache at the page slots, so it recycles them instead of growing into memsys5. */
static int set_cache_size(sqlite3* db) {
    char sql[48];

    sqlite3_snprintf((int)sizeof sql, sql, "PRAGMA main.cache_size=%u", (unsigned)g_page_slots);
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

/* I1162: another process (a second Selecta: the text UI beside the desktop app) may hold a lock on the same database file.
 * Without a busy handler SQLite answers SQLITE_BUSY at once, so the open's first write failed and startup said "cannot open the
 * library database", and either instance's later writes could fail the same way. Wait in 20 ms steps for up to 5 s instead.
 * The Amiga build uses the unix-none VFS (no file locking), so it never waits. */
#define SEL_LIBRARY_BUSY_STEP_MS 20
#define SEL_LIBRARY_BUSY_MAX_MS 5000

static int busy_wait(void* ctx, int count) {
    sel_library* lib = (sel_library*)ctx;

    if (count * SEL_LIBRARY_BUSY_STEP_MS >= SEL_LIBRARY_BUSY_MAX_MS) {
        sel_library_trace(lib->host, "library busy, gave up after waits", count);
        return 0;
    }
    if (count == 0) {
        sel_library_trace(lib->host, "library busy, waiting for another process's lock", 0);
    }
    lib->busy_waits++;
    sqlite3_sleep(SEL_LIBRARY_BUSY_STEP_MS);
    return 1;
}

/* I1077b: one count per committed write transaction, on the writer's connection. Returning 0 lets the commit go on. */
static int write_gen_hook(void* ctx) {
    sel_library* lib = (sel_library*)ctx;

    /* I1082f: the engine thread polls these while the writer thread commits, so every access is atomic. I1231b: a search cache
     * write is no model change; counting it would re-run the shown Search (search_refresh), whose answer is stored again, forever. */
    if (SEL_ATOMIC_LOAD_ACQ(&lib->in_cache)) return 0;
    SEL_ATOMIC_INC_REL(&lib->write_gen);
    if (SEL_ATOMIC_LOAD_ACQ(&lib->in_pin)) SEL_ATOMIC_INC_REL(&lib->pin_gen);
    if (SEL_ATOMIC_LOAD_ACQ(&lib->in_touch)) SEL_ATOMIC_INC_REL(&lib->touch_gen);
    return 0;
}

/* IDLE-REDRAW-8C4F: a list read stores each row's format in item_formats (a cache, MAC-ALBUMS-SLOW) and commits it at the savepoint's
 * release. Counted, that commit moved library_serial, the engine re-read the open page, which stored formats again: the Home view
 * redrew identical frames about once a second on a fresh library. The cache changes nothing a reader sees, as the search cache (I1231b). */
void sel_library_cache_release(sel_library* lib, const char* release) {
    SEL_ATOMIC_STORE_REL(&lib->in_cache, 1u);
    sqlite3_exec(lib->db, release, NULL, NULL, NULL);
    SEL_ATOMIC_STORE_REL(&lib->in_cache, 0u);
}

/* I1137: the directory of the running executable's resources: Contents/Resources in a macOS bundle, else the executable's own
 * directory. 0 when unknown (always on the Amiga, where the template lies beside PROGDIR:library.db). Shares sel_app_exe_dir
 * (appdir.c) with sel_app_plugin_dir (src/core/config_dir.c). */
int sel_app_data_dir(char* out, size_t cap) {
    char exe[512];
    char* slash;
    int n;
    if (!sel_app_exe_dir(exe, sizeof exe)) {
        return 0;
    }
    slash = strrchr(exe, '/');
    if (slash != NULL && strcmp(slash, "/MacOS") == 0) {
        *slash = '\0';
        n = snprintf(out, cap, "%s/Resources", exe);
    } else {
        n = snprintf(out, cap, "%s", exe);
    }
    return n > 0 && (size_t)n < cap;
}

/* I625a8e: a missing database is made by copying the prebuilt template SEL_LIBTEMPLATE_NAME from the directory of `path` (the file the
 * build bakes with the same sel_schema_migrate), not by running the 65 DDL statements of SCHEMA_FINAL, which cost 3336 ms on a 68020.
 * The copy goes to <path>.part and is renamed, so an interrupted copy never leaves a half database. 0 = no template or copy failed;
 * the caller then creates the schema with the DDL as before. */
static int copy_template(const sel_host* host, const char* path) {
    char tpl[512], part[512], app[512];
    char buf[4096];
    size_t dirlen = 0, i, n;
    long total = 0;
    FILE *in, *out;
    int ok = 1;

    if (path[0] == '\0' || strcmp(path, ":memory:") == 0 || strncmp(path, "file:", 5) == 0) {
        return 0;
    }
    for (i = 0; path[i] != '\0'; i++) {
        if (path[i] == '/' || path[i] == ':') dirlen = i + 1;
    }
    if (dirlen + sizeof SEL_LIBTEMPLATE_NAME > sizeof tpl || strlen(path) + 6 > sizeof part) {
        return 0;
    }
    if ((out = fopen(path, "rb")) != NULL) { /* the database exists: nothing to copy */
        fclose(out);
        return 0;
    }
    memcpy(tpl, path, dirlen);
    strcpy(tpl + dirlen, SEL_LIBTEMPLATE_NAME);
    sprintf(part, "%s.part", path);
    in = fopen(tpl, "rb");
    /* I1137: the config directory is the user's, an installer cannot write there; the template ships with the app (Contents/Resources
     * in a bundle, else the executable's directory) and is read from there when none lies beside the database. */
    if (in == NULL && sel_app_data_dir(app, sizeof app) && strlen(app) + 1u + sizeof SEL_LIBTEMPLATE_NAME <= sizeof app) {
        strcat(app, "/" SEL_LIBTEMPLATE_NAME);
        in = fopen(app, "rb");
    }
    if (in == NULL) {
        return 0;
    }
    if ((out = fopen(part, "wb")) == NULL) {
        fclose(in);
        return 0;
    }
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = 0;
            break;
        }
        total += (long)n;
    }
    ok = ok && !ferror(in) && total > 0;
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    if (ok) {
        ok = rename(part, path) == 0;
    }
    if (!ok) {
        remove(part);
        return 0;
    }
    sel_library_trace(host, "template copied", (int)total);
    return 1;
}

/* I1440u: --db may name a file in a drawer that does not exist yet (RAM:cfg/library.db). SQLite never makes the drawer, so the open
 * failed with CANTOPEN and the fatal start-up report (an EasyRequest on the Amiga) waited for a click nobody gives on an unattended
 * start. Make the drawer first, with DOS requesters off (sel_config_mkdir); a volume root ("RAM:x") has no drawer to make. */
static void make_parent_drawer(const char* path) {
    char dir[512];
    size_t i, dirlen = 0;

    if (path[0] == '\0' || strcmp(path, ":memory:") == 0 || strncmp(path, "file:", 5) == 0) {
        return;
    }
    for (i = 0; path[i] != '\0'; i++) {
        if (path[i] == '/') dirlen = i;
    }
    if (dirlen == 0 || dirlen >= sizeof dir || path[dirlen - 1] == ':') {
        return;
    }
    memcpy(dir, path, dirlen);
    dir[dirlen] = '\0';
    (void)sel_config_mkdir(dir);
}

/* 1 when the meta table holds `key` (a one-time pass already ran). */
static int meta_has(sqlite3* db, const char* key) {
    sqlite3_stmt* st = NULL;
    int has = 0;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM meta WHERE key=?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        has = sqlite3_step(st) == SQLITE_ROW;
    }
    sqlite3_finalize(st);
    return has;
}

sel_library* sel_library_open(const sel_host* host, const sel_tag* machine, uint32_t account, const char* path) {
    sel_library* lib = host->mem_alloc(host, sizeof *lib, SEL_MEM_FAST);
    char sql[80];

    sel_library_trace(host, "sel_library_open entered", 0);
    if (lib == NULL) {
        return NULL;
    }
    memset(lib, 0, sizeof *lib);
    lib->host = host;
    lib->account = account;
    lib->hide_dups = 1; /* library.hide_duplicates defaults on (I1094c) */
    {   /* I774m: the bake files sit in the directory of library.db (a "/" on every host, a ":" for a device root on the Amiga) */
        size_t n = strlen(path), cut = 0, i;

        for (i = 0; i < n; i++) {
            if (path[i] == '/' || path[i] == ':') cut = i + 1;
        }
        if (cut >= sizeof lib->uade_dir) cut = sizeof lib->uade_dir - 1u;
        memcpy(lib->uade_dir, path, cut);
        lib->uade_dir[cut] = '\0';
    }
    lib->cache_budget = sel_cache_budget(machine);
    if (!heap_acquire(host, sel_library_heap_bytes(machine), strcmp(path, ":memory:") == 0)) {
        host->mem_free(host, lib);
        return NULL;
    }
    lib->heap_bytes = g_heap_bytes;
    lib->heap_allocs = g_heap_allocs;
    sel_library_trace(host, "sqlite heap acquired bytes", (int)g_heap_bytes);
    sel_library_trace(host, "open begin", 0);
    make_parent_drawer(path);
    copy_template(host, path);
    if (sqlite3_open_v2(path, &lib->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_URI, NULL) !=
            SQLITE_OK) {
        goto fail;
    }
    sel_library_trace(host, "sqlite3_open_v2 done", 0);
    sel_query_set_fts5(sqlite3_compileoption_used("ENABLE_FTS5")); /* I774p: text: falls back to LIKE without FTS5 */
    sqlite3_busy_handler(lib->db, busy_wait, lib);
    /* I625a8f: one trace line per statement between open_v2 and "migrate begin", so the log says which one pays for the first
     * sqlite_master parse. */
    /* A :memory: database lives wholly in the heap and cannot evict, and every table and index is at least one page: the 79
     * pages of a V30 scan outgrow the 59 page slots of the small tier, and each extra 4 KiB page (4096 + header) takes an
     * 8 KiB memsys5 block. V28-V30 added five indexes (five more pages, 40 KiB) and the :memory: scan ran out at peak 400640
     * of the 430 KiB heap part. 1 KiB pages fit the 1 KiB page slots heap_configure cuts for this case (199 slots), so no page reaches memsys5;
     * must run before the first table. File
     * databases keep 4 KiB pages: their cache is capped at the slots and never overflows. */
    if (g_heap_bytes <= HEAP_SMALL_BYTES && strcmp(path, ":memory:") == 0 &&
        sqlite3_exec(lib->db, "PRAGMA main.page_size=1024" /* SMALL_MEMORY_PAGE_BYTES */, NULL, NULL, NULL) != SQLITE_OK) {
        goto fail;
    }
    sel_library_trace(host, "first statement begin PRAGMA cache_size", 0);
    if (!set_cache_size(lib->db)) {
        goto fail;
    }
    sel_library_trace(host, "PRAGMA cache_size done", 0);
#ifdef __EMSCRIPTEN__
    /* I694b: WASMFS OPFS unlink() reports success but keeps the file, so a deleted rollback journal would come back as a hot
     * journal and roll back the last commit on the next open. TRUNCATE empties the journal instead of deleting it. */
    sqlite3_exec(lib->db, "PRAGMA journal_mode=TRUNCATE", NULL, NULL, NULL);
#endif
    if (!sel_schema_migrate(lib->db, host) || !sel_library_register_regexp(lib->db)) {
        goto fail;
    }
    sel_library_trace(host, "migrate and regexp done", 0);
    if (sqlite3_exec(lib->db, "INSERT INTO meta(key, value) SELECT 'cover_photo_backfill', '1' WHERE NOT EXISTS (SELECT 1 FROM meta WHERE key = 'cover_photo_backfill')", NULL, NULL, NULL) == SQLITE_OK &&
        sqlite3_changes(lib->db) == 1) {
        sel_art_photo_backfill(lib->db); /* I1488c: one-off over covers scraped before the marker; new photo covers are marked by composer_art */
    }
    if (!meta_has(lib->db, "origin_backfill")) { /* I285n2l (design 2026-11-25-i285n2 D6a): once; a failed pass retries on the next open */
        int merged = 0;
        if (sel_library_origin_backfill(lib->db, &merged) == SQLITE_OK) {
            sqlite3_exec(lib->db, "INSERT OR REPLACE INTO meta(key, value) VALUES('origin_backfill', '1')", NULL, NULL, NULL);
        }
        sel_library_trace(host, "origin backfill merged", merged);
    }
    sqlite3_snprintf((int)sizeof sql, sql, "INSERT OR REPLACE INTO meta(key, value) VALUES('account', '%u')", account);
    sel_user_rating_pending_refresh(lib);
    sel_library_trace(host, "pending ratings refresh done", 0);
    sel_library_source_mirror_open(lib);
    sel_library_trace(host, "source mirror open done", 0);
    sqlite3_commit_hook(lib->db, write_gen_hook, lib);
    if (sqlite3_exec(lib->db, sql, NULL, NULL, NULL) != SQLITE_OK) {
        goto fail;
    }
    sel_library_trace(host, "account row written", 0);
    if (!sel_worker_start(lib)) {
        goto fail;
    }
    sel_library_trace(host, "worker started", 0);
    return lib;
fail:
    if (lib->db != NULL) {
        sel_library_trace(host, sqlite3_errmsg(lib->db), sqlite3_errcode(lib->db));
    }
    sqlite3_close(lib->db);
    if (lib->cache != NULL) {
        host->mem_free(host, lib->cache);
    }
    heap_release(host);
    host->mem_free(host, lib);
    return NULL;
}

void sel_library_close(sel_library* lib) {
    const sel_host* host;

    if (lib == NULL) {
        return;
    }
    host = lib->host;
    sel_library_prefetch_stop(lib);
    sel_pin_job_run(lib); /* I406b: pins queued just before quit; the job thread is joined, the worker still runs */
    sel_worker_stop(lib);
    sel_library_hash_close(lib);
    sqlite3_close(lib->db);
    heap_release(host);
    host->mem_free(host, lib);
}

uint32_t sel_library_account(const sel_library* lib) {
    return lib->account;
}

uint32_t sel_library_heap_size(const sel_library* lib) {
    return lib->heap_bytes;
}

uint32_t sel_library_heap_allocs(const sel_library* lib) {
    return lib->heap_allocs;
}

static int query_int(sqlite3* db, const char* sql, int* out) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);

    if (rc == SQLITE_OK) {
        rc = sqlite3_step(st);
        if (rc == SQLITE_ROW) {
            *out = sqlite3_column_int(st, 0);
            rc = SQLITE_OK;
        }
    }
    sqlite3_finalize(st);
    return rc;
}

static void arg_int(sel_message* m, unsigned i, int v) {
    m->args[i].type = SEL_ARG_INT;
    m->args[i].v.i = v;
}

/* Stats plus an FTS5 self-check: one row goes in and is found by a prefix match inside a savepoint
 * that is rolled back, so the catalogue is left as it was. */
static void handle_stats(sel_library* lib, sel_message* reply) {
    int hits = 0;
    int songs = 0;
    int rc = SQLITE_OK;

    if (sqlite3_exec(lib->db, "SAVEPOINT selftest", NULL, NULL, NULL) == SQLITE_OK) {
        rc = sqlite3_exec(lib->db,
                          "INSERT INTO songs(key, source, path, name, artist, format)"
                          " VALUES('selftest:a.mod', 'selftest', 'a.mod', 'Probe', 'Lizardking', 'Protracker')",
                          NULL, NULL, NULL);
        if (rc == SQLITE_OK) {
            rc = query_int(lib->db, "SELECT count(*) FROM song_fts WHERE song_fts MATCH 'liz*'", &hits);
        }
        sqlite3_exec(lib->db, "ROLLBACK TO selftest", NULL, NULL, NULL);
        sqlite3_exec(lib->db, "RELEASE selftest", NULL, NULL, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = query_int(lib->db, "SELECT count(*) FROM songs", &songs);
    }
    if (rc == SQLITE_OK && lib->has_index) {
        int idx_songs = 0;
        rc = query_int(lib->db, "SELECT count(*) FROM idx.songs", &idx_songs);
        songs += idx_songs;
    }
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_STATS;
    reply->argc = 6;
    arg_int(reply, SEL_LIB_STAT_SCHEMA, sel_schema_version(lib->db));
    arg_int(reply, SEL_LIB_STAT_FTS5, sqlite3_compileoption_used("ENABLE_FTS5"));
    arg_int(reply, SEL_LIB_STAT_FTS_HITS, hits);
    arg_int(reply, SEL_LIB_STAT_SONGS, songs);
    arg_int(reply, SEL_LIB_STAT_SERVED, (int)lib->served);
    arg_int(reply, SEL_LIB_STAT_RC, rc);
}

static void handle_request(sel_library* lib, const sel_message* req, sel_message* reply) {
    lib->served++;
    if (req->id == SEL_LIB_REQ_STATS) {
        handle_stats(lib, reply);
    } else if (req->id == SEL_LIB_REQ_SEARCH || req->id == SEL_LIB_REQ_SEARCH_SOURCES || req->id == SEL_LIB_REQ_SAVE_VIEW ||
               req->id == SEL_LIB_REQ_IMPORT) {
        if (lib->job != NULL) {
            if (req->id == SEL_LIB_REQ_SEARCH) {
                sel_library_search(lib, lib->job);
            } else if (req->id == SEL_LIB_REQ_SEARCH_SOURCES) {
                sel_library_search_sources(lib, lib->job);
            } else if (req->id == SEL_LIB_REQ_SAVE_VIEW) {
                sel_library_save_view(lib, lib->job);
            } else {
                sel_library_import(lib, lib->job);
            }
        }
        reply->kind = SEL_MSG_EVT;
        reply->id = req->id;
        reply->argc = 0;
    } else if (req->id == SEL_LIB_REQ_SCAN_BATCH && req->argc == 1) {
        const sel_scan_batch* sb = (const sel_scan_batch*)req->args[0].v.s;

        lib->in_pin = sb->pin ? 1u : 0u;
        sel_library_scan_batch(lib, sb, reply);
        lib->in_pin = 0u;
    } else if (req->id == SEL_LIB_REQ_REMOVE && req->argc == 1) {
        sel_library_remove(lib, (const sel_remove_batch*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_PRUNE && req->argc == 1) {
        sel_library_prune(lib, (const sel_remove_batch*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_MOVE && req->argc == 1) {
        sel_library_move(lib, (const sel_move*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_MERGE_ORIGIN) {
        sel_library_merge_origin(lib, req->argc == 1 ? (const sel_merge_origin_out*)req->args[0].v.s : NULL, reply);
    } else if (req->id == SEL_LIB_REQ_META && req->argc == 1) {
        sel_library_meta(lib, (const sel_meta_op*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_ANNOTATE && req->argc == 1) {
        sel_library_annotate(lib, (const sel_annotate_batch*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_SRCSTATE && req->argc == 1) {
        sel_library_srcstate(lib, (const sel_srcstate_op*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_SEARCH_CACHE && req->argc == 1) {
        SEL_ATOMIC_STORE_REL(&lib->in_cache, 1u);
        sel_library_search_cache(lib, (const sel_searchcache_op*)req->args[0].v.s, reply);
        SEL_ATOMIC_STORE_REL(&lib->in_cache, 0u);
    } else if (req->id == SEL_LIB_REQ_USER && req->argc == 1) {
        const sel_user_op* uop = (const sel_user_op*)req->args[0].v.s;

        lib->in_touch = uop->op == SEL_USER_LIBRARY_TOUCH ? 1u : 0u;
        sel_library_user(lib, uop, reply);
        lib->in_touch = 0u;
    } else if (req->id == SEL_LIB_REQ_GENRE && req->argc == 1) {
        sel_library_genre_op(lib, (const sel_genre_op*)req->args[0].v.s, reply);
    } else if (req->id == SEL_LIB_REQ_ART && req->argc == 1) {
        sel_library_art_op(lib, (const sel_art_op*)req->args[0].v.s, reply);
    }
}

void sel_library_handle(sel_library* lib, const sel_message* req, sel_message* reply) {
    handle_request(lib, req, reply);
    sel_library_source_mirror_refresh(lib); /* I961c: before the reply goes out, so the caller reads its own write */
}

static int user_call(sel_library* lib, const sel_user_op* op) {
    sel_message reply;
    memset(&reply, 0, sizeof reply);
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, op, &reply) || reply.argc < 1) return 0;
    return reply.args[0].v.i;
}

/* Like user_call, and the reply's third value (rows) when the caller wants it. */
static int user_call_rows(sel_library* lib, const sel_user_op* op, uint32_t* rows) {
    sel_message reply;
    memset(&reply, 0, sizeof reply);
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, op, &reply) || reply.argc < 3) return 0;
    if (rows != NULL) *rows = reply.args[2].v.i > 0 ? (uint32_t)reply.args[2].v.i : 0;
    return reply.args[0].v.i;
}

int sel_library_flag(sel_library* lib, const char* key, const char* kind, const char* note, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_FLAG;
    op.key = key;
    op.name = kind;
    op.value = note;
    return user_call_rows(lib, &op, rows) > 0;
}

int sel_library_flag_skipped(sel_library* lib, const char* key) {
    sel_user_op op;
    sel_library_test_slow("SELECTA_LIB_ORDER_SLOW_MS"); /* I906g test knob: a flag lookup on a busy worker */
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_FLAG_SKIPPED;
    op.key = key;
    return user_call(lib, &op) == 2;
}

int sel_library_key_hidden_duplicate(sel_library* lib, const char* key) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_DUP_HIDDEN;
    op.key = key;
    return user_call(lib, &op) == 2;
}

int sel_library_flags_export(sel_library* lib, const char* path, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_FLAG_EXPORT;
    op.name = path;
    return user_call_rows(lib, &op, rows) > 0;
}

int sel_library_note(sel_library* lib, const char* key, const char* note) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_NOTE;
    op.key = key;
    op.value = note != NULL ? note : "";
    return user_call(lib, &op) > 0;
}

int sel_library_sticker_set(sel_library* lib, const char* key, const char* name, const char* value) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_SET;
    op.key = key;
    op.name = name;
    op.value = value != NULL ? value : "";
    return user_call(lib, &op) > 0;
}

int sel_library_sticker_get(sel_library* lib, const char* key, const char* name, char* out, uint32_t cap) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_GET;
    op.key = key;
    op.name = name;
    op.out = out;
    op.out_cap = cap;
    return user_call(lib, &op) == 2;
}

/* RADIO-OFFLINE-VISIBLE-8C4F: see db.h. */
int sel_library_play_result(sel_library* lib, const char* key, int ok) {
    char have[16];
    long n = sel_library_sticker_get(lib, key, SEL_STICKER_OFFLINE_FAILS, have, sizeof have) ? strtol(have, NULL, 10) : 0;
    if (ok) {
        if (n == 0) return 1;
        if (!sel_library_sticker_del(lib, key, SEL_STICKER_OFFLINE_FAILS)) return 0;
        return n >= SEL_OFFLINE_FAILS ? 2 : 1;
    }
    snprintf(have, sizeof have, "%ld", n + 1);
    if (!sel_library_sticker_set(lib, key, SEL_STICKER_OFFLINE_FAILS, have)) return 0;
    return n + 1 == SEL_OFFLINE_FAILS ? 2 : 1;
}

/* I1521a-HVSCONLINE: see db.h. */
int sel_library_chip_fill(sel_library* lib, const char* key, const char* chip1, const char* chip2, uint32_t clock_hz) {
    const char* chips[2] = {chip1, chip2};
    char name[40], value[12], have[12];
    int i, rc = 1;

    snprintf(value, sizeof value, "%lu", (unsigned long)clock_hz);
    for (i = 0; i < 2; i++) {
        if (chips[i] == NULL || chips[i][0] == '\0') continue;
        snprintf(name, sizeof name, "chip.%s", chips[i]);
        if (sel_library_sticker_get(lib, key, name, have, sizeof have) && strcmp(have, value) == 0) continue;
        if (!sel_library_sticker_set(lib, key, name, value)) return 0;
        rc = 2;
    }
    return rc;
}

int sel_library_sticker_get_many(sel_library* lib, const char* name, const char* keys, char* out, uint32_t cap, uint32_t* done) {
    sel_user_op op;
    uint32_t n = 0;
    if (out == NULL || cap < 2u || keys == NULL || name == NULL) return 0;
    out[0] = '\0';
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_BATCH;
    op.name = name;
    op.value = keys;
    op.out = out;
    op.out_cap = cap;
    if (user_call_rows(lib, &op, &n) <= 0) return 0;
    if (done != NULL) *done = n;
    return 1;
}

int sel_library_rating_get_many(sel_library* lib, const char* keys, char* out, uint32_t cap, uint32_t* done) {
    sel_user_op op;
    uint32_t n = 0;
    if (out == NULL || cap < 2u || keys == NULL) return 0;
    out[0] = '\0';
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_RATING_BATCH;
    op.value = keys;
    op.out = out;
    op.out_cap = cap;
    if (user_call_rows(lib, &op, &n) <= 0) return 0;
    if (done != NULL) *done = n;
    return 1;
}

int sel_library_sticker_del(sel_library* lib, const char* key, const char* name) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_DEL;
    op.key = key;
    op.name = name;
    return user_call(lib, &op) == 2;
}

int sel_library_sticker_list(sel_library* lib, const char* key, char* out, uint32_t cap, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_LIST;
    op.key = key;
    op.out = out;
    op.out_cap = cap;
    return user_call_rows(lib, &op, rows) > 0;
}

int sel_library_song_panel(sel_library* lib, const char* key, char* out, uint32_t cap, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PANEL;
    op.key = key;
    op.out = out;
    op.out_cap = cap;
    if (user_call_rows(lib, &op, rows) <= 0) return 0;
    sel_library_deepsid_panel(lib, key, out, cap, rows); /* I1440k: SID songs add the DeepSID rows */
    sel_library_yt_desc_panel(lib, key, out, cap, rows); /* I285j3: YouTube songs add their description */
    return 1;
}

int sel_library_stats(sel_library* lib, char* out, uint32_t cap, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STATS;
    op.out = out;
    op.out_cap = cap;
    return user_call_rows(lib, &op, rows) > 0;
}

int sel_library_cue_set(sel_library* lib, const char* key, uint32_t idx, uint32_t pos_ms) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_CUE_SET;
    op.key = key;
    op.at = idx;
    op.duration_ms = (int32_t)pos_ms;
    return user_call(lib, &op) > 0;
}

int sel_library_cue_get(sel_library* lib, const char* key, uint32_t idx, uint32_t* pos_ms) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_CUE_GET;
    op.key = key;
    op.at = idx;
    return user_call_rows(lib, &op, pos_ms) == 2;
}

int sel_library_loudness_set_ex(sel_library* lib, const char* key, const char* path, int32_t gain_cdb, int provisional) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LOUDNESS_SET;
    op.key = key;
    op.value = path;
    op.at = gain_cdb;
    op.to = provisional ? 1 : 0;
    return user_call(lib, &op) > 0;
}

int sel_library_loudness_set(sel_library* lib, const char* key, const char* path, int32_t gain_cdb) {
    return sel_library_loudness_set_ex(lib, key, path, gain_cdb, 0);
}

int sel_library_loudness_get(sel_library* lib, const char* key, int32_t* gain_cdb) {
    return sel_library_loudness_get_ex(lib, key, gain_cdb, NULL);
}

int sel_library_loudness_get_ex(sel_library* lib, const char* key, int32_t* gain_cdb, int* provisional) {
    sel_user_op op;
    sel_message reply;
    memset(&op, 0, sizeof op);
    memset(&reply, 0, sizeof reply);
    op.op = SEL_USER_LOUDNESS_GET;
    op.key = key;
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, &op, &reply) || reply.argc < 3) return 0;
    if (reply.args[0].v.i != 2 && reply.args[0].v.i != 3) return 0;
    if (gain_cdb != NULL) *gain_cdb = (int32_t)reply.args[2].v.i;
    if (provisional != NULL) *provisional = reply.args[0].v.i == 3;
    return 1;
}

int sel_library_rating_set(sel_library* lib, const char* key, int stars, int origin) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_RATING_SET;
    op.key = key;
    op.at = stars;
    op.to = origin;
    return user_call(lib, &op) > 0;
}

int sel_library_rating_get(sel_library* lib, const char* key, int* stars) {
    sel_user_op op;
    uint32_t rows = 0;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_RATING_GET;
    op.key = key;
    if (user_call_rows(lib, &op, &rows) != 2) return 0;
    if (stars != NULL) *stars = (int)rows;
    return 1;
}

int sel_library_rating_pending(sel_library* lib, char* out, uint32_t cap, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_RATING_PENDING;
    op.out = out;
    op.out_cap = cap;
    return user_call_rows(lib, &op, rows) > 0;
}

int sel_library_rating_done(sel_library* lib, const char* key) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_RATING_DONE;
    op.key = key;
    return user_call(lib, &op) > 0;
}

int sel_library_like_queue(sel_library* lib, const char* key, const char* payload) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIKE_QUEUE;
    op.key = key;
    op.value = payload;
    return user_call(lib, &op) > 0;
}

int sel_library_like_pending(sel_library* lib, char* out, uint32_t cap, uint32_t* rows) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_RATING_PENDING;
    op.name = "like";
    op.out = out;
    op.out_cap = cap;
    return user_call_rows(lib, &op, rows) > 0;
}

int sel_library_like_done(sel_library* lib, const char* key) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIKE_DONE;
    op.key = key;
    return user_call(lib, &op) > 0;
}

int sel_library_tag_edit(sel_library* lib, const char* key, const char* field, const char* value) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_TAG_EDIT;
    op.key = key;
    op.name = field;
    op.value = value != NULL ? value : "";
    return user_call(lib, &op) > 0;
}

/* I178 folder tree: runs one op; returns SEL_FOLDER_OK or the refusal code from reply [2]. */
static int folder_call(sel_library* lib, const sel_user_op* op, uint32_t* rows) {
    sel_message reply;
    memset(&reply, 0, sizeof reply);
    if (rows != NULL) *rows = 0;
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, op, &reply) || reply.argc < 3) {
        return SEL_FOLDER_ERR_FAILED;
    }
    if (reply.args[0].v.i == 0) {
        return reply.args[1].v.i == SQLITE_CONSTRAINT ? reply.args[2].v.i : SEL_FOLDER_ERR_FAILED;
    }
    if (rows != NULL) *rows = reply.args[2].v.i > 0 ? (uint32_t)reply.args[2].v.i : 0;
    return SEL_FOLDER_OK;
}

int sel_library_folder_add(sel_library* lib, const char* name, uint32_t parent, uint32_t* out_id) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_FOLDER_ADD;
    op.name = name;
    op.at = parent;
    return folder_call(lib, &op, out_id);
}

int sel_library_folder_move(sel_library* lib, uint32_t id, uint32_t parent) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_FOLDER_MOVE;
    op.at = id;
    op.to = parent;
    return folder_call(lib, &op, NULL);
}

int sel_library_folder_del(sel_library* lib, uint32_t id) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_FOLDER_DEL;
    op.at = id;
    return folder_call(lib, &op, NULL);
}

int sel_library_playlist_move(sel_library* lib, uint32_t id, uint32_t folder) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_MOVE;
    op.at = id;
    op.to = folder;
    return folder_call(lib, &op, NULL);
}

int sel_library_playlist_add_song(sel_library* lib, uint32_t id, const char* key) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_ADD_SONG;
    op.at = id;
    op.value = key;
    return folder_call(lib, &op, NULL);
}

int sel_library_playlist_named(sel_library* lib, const char* name, uint32_t* id) {
    /* RADIO-CHIP-8C4F: one query by name; the Your Library item reads no longer list the Radios and Streams playlists. */
    sel_user_op op;
    uint32_t got = 0;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_NAMED;
    op.name = name;
    if (name == NULL || folder_call(lib, &op, &got) != SEL_FOLDER_OK) return -1;
    if (got != 0u) *id = got;
    return got != 0u;
}

int sel_library_playlist_remove_song(sel_library* lib, uint32_t id, uint32_t index) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_REMOVE_SONG;
    op.at = id;
    op.to = index;
    return folder_call(lib, &op, NULL);
}

int sel_library_touch(sel_library* lib, uint32_t kind, const char* key, int64_t at) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIBRARY_TOUCH;
    op.to = kind;
    op.name = key;
    op.at = at;
    return folder_call(lib, &op, NULL);
}

int sel_library_playlist_rename(sel_library* lib, uint32_t id, const char* name) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_RENAME;
    op.at = id;
    op.name = name;
    return folder_call(lib, &op, NULL);
}

int sel_library_playlist_del(sel_library* lib, uint32_t id) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_DEL;
    op.at = id;
    return folder_call(lib, &op, NULL);
}

int sel_library_song_remove(sel_library* lib, const char* ref, uint32_t* removed) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_SONG_REMOVE;
    op.value = ref;
    return folder_call(lib, &op, removed);
}

int sel_library_song_total(sel_library* lib, uint32_t* total) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIBRARY_COUNT;
    return folder_call(lib, &op, total);
}

int sel_library_song_title(sel_library* lib, const char* ref, char* out, size_t cap) {
    sel_user_op op;
    uint32_t found = 0;
    if (out == NULL || cap < 2u) return 0;
    out[0] = '\0';
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_SONG_TITLE;
    op.value = ref;
    op.out = out;
    op.out_cap = (uint32_t)cap;
    return folder_call(lib, &op, &found) == SEL_FOLDER_OK && found == 1u;
}

int sel_library_song_meta(sel_library* lib, const char* ref, char* out, size_t cap) {
    sel_user_op op;
    uint32_t found = 0;
    if (out == NULL || cap < 5u) return 0;
    memset(out, 0, 4u);
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_SONG_META;
    op.value = ref;
    op.out = out;
    op.out_cap = (uint32_t)cap;
    return folder_call(lib, &op, &found) == SEL_FOLDER_OK && found == 1u;
}

int sel_library_song_briefs(sel_library* lib, const char* keys, char* out, size_t cap, uint32_t* done) {
    sel_user_op op;
    uint32_t n = 0;
    if (out == NULL || cap < 2u || keys == NULL) return 0;
    out[0] = '\0';
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_SONG_BRIEFS;
    op.value = keys;
    op.out = out;
    op.out_cap = (uint32_t)cap;
    if (folder_call(lib, &op, &n) != SEL_FOLDER_OK) return 0;
    if (done != NULL) *done = n;
    return 1;
}

int sel_library_song_group(sel_library* lib, const char* ref, char* out, size_t cap) {
    sel_user_op op;
    uint32_t found = 0;
    if (out == NULL || cap < 2u) return 0;
    out[0] = '\0';
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_SONG_GROUP;
    op.value = ref;
    op.out = out;
    op.out_cap = (uint32_t)cap;
    return folder_call(lib, &op, &found) == SEL_FOLDER_OK && found == 1u;
}

int sel_library_clear(sel_library* lib, uint32_t* removed) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIBRARY_CLEAR;
    return folder_call(lib, &op, removed);
}

int sel_library_playlist_add(sel_library* lib, const char* name, uint32_t folder, const char* keys_nl, uint32_t* out_id) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_PLAYLIST_ADD;
    op.name = name;
    op.at = folder;
    op.value = keys_nl;
    return folder_call(lib, &op, out_id);
}

int sel_library_folder_counts(sel_library* lib, uint32_t* folders, uint32_t* in_folders, uint32_t* playlists, uint32_t* entries) {
    sel_user_op op;
    sel_message reply;
    uint32_t* dst[4];
    int i;
    memset(&op, 0, sizeof op);
    memset(&reply, 0, sizeof reply);
    op.op = SEL_USER_FOLDER_COUNTS;
    dst[0] = folders; dst[1] = in_folders; dst[2] = playlists; dst[3] = entries;
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, &op, &reply) || reply.argc < 6 ||
        reply.args[0].v.i == 0) {
        return SEL_FOLDER_ERR_FAILED;
    }
    for (i = 0; i < 4; i++) {
        if (dst[i] != NULL) *dst[i] = reply.args[2 + i].v.i > 0 ? (uint32_t)reply.args[2 + i].v.i : 0;
    }
    return SEL_FOLDER_OK;
}

static int folder_text_call(sel_library* lib, uint32_t op_id, uint32_t at, char* out, uint32_t cap, uint32_t* count) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = op_id;
    op.at = at;
    op.out = out;
    op.out_cap = cap;
    return folder_call(lib, &op, count);
}

int sel_library_folder_playlists(sel_library* lib, uint32_t folder, char* out, uint32_t cap, uint32_t* count) {
    return folder_text_call(lib, SEL_USER_FOLDER_PLAYLISTS, folder, out, cap, count);
}

int sel_library_playlist_keys(sel_library* lib, uint32_t playlist, char* out, uint32_t cap, uint32_t* count) {
    return folder_text_call(lib, SEL_USER_PLAYLIST_KEYS, playlist, out, cap, count);
}

int sel_library_folder_tree(sel_library* lib, char* out, uint32_t cap, uint32_t* count) {
    return folder_text_call(lib, SEL_USER_FOLDER_TREE, 0, out, cap, count);
}

int sel_library_home(sel_library* lib, uint32_t limit, char* out, uint32_t cap, uint32_t* lines) {
    return sel_library_home_chip(lib, 0, limit, out, cap, lines);
}

int sel_library_home_chip(sel_library* lib, uint32_t chip, uint32_t limit, char* out, uint32_t cap, uint32_t* lines) {
    sel_user_op op;
    sel_message reply;
    memset(&op, 0, sizeof op);
    memset(&reply, 0, sizeof reply);
    op.op = SEL_USER_HOME;
    op.chip = chip;
    op.at = limit;
    op.out = out;
    op.out_cap = cap;
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, &op, &reply) || reply.argc < 3 || reply.args[0].v.i < 1) {
        return 0;
    }
    if (lines != NULL) *lines = (uint32_t)reply.args[2].v.i;
    return 1;
}

int sel_library_user_counts(sel_library* lib, uint32_t* history, uint32_t* flags, uint32_t* notes, uint32_t* pending_push) {
    sel_user_op op;
    sel_message reply;
    memset(&op, 0, sizeof op);
    memset(&reply, 0, sizeof reply);
    op.op = SEL_USER_COUNTS;
    if (lib == NULL || !sel_library_request(lib, SEL_LIB_REQ_USER, &op, &reply) || reply.argc < 6 ||
        reply.args[0].v.i < 1) {
        return 0;
    }
    if (history != NULL) *history = (uint32_t)reply.args[2].v.i;
    if (flags != NULL) *flags = (uint32_t)reply.args[3].v.i;
    if (notes != NULL) *notes = (uint32_t)reply.args[4].v.i;
    if (pending_push != NULL) *pending_push = (uint32_t)reply.args[5].v.i;
    return 1;
}

int sel_library_history_add(sel_library* lib, const char* key, int64_t at, int skipped) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_HISTORY;
    op.key = key;
    op.at = at;
    op.skipped = skipped;
    return user_call(lib, &op) > 0;
}

int sel_library_song_meta_fill(sel_library* lib, const char* key, const char* title, const char* author, const char* album, int32_t year,
                               int32_t duration_ms, int create) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_META_FILL;
    op.to = create;
    op.key = key;
    op.name = title;
    op.value = author;
    op.duration_ms = duration_ms;
    op.album = album;
    op.year = year;
    return user_call(lib, &op);
}

int sel_library_like(sel_library* lib, const char* key, int64_t at) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIKE;
    op.key = key;
    op.at = at;
    return user_call(lib, &op) > 0;
}

int sel_library_unlike(sel_library* lib, const char* key, int64_t at) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_UNLIKE;
    op.key = key;
    op.at = at;
    return user_call(lib, &op) > 0;
}

int sel_library_liked(sel_library* lib, const char* key) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_LIKE_GET;
    op.key = key;
    return user_call(lib, &op) > 1;
}

int sel_library_keep(sel_library* lib, const char* key, int64_t at) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_KEEP;
    op.key = key;
    op.at = at;
    return user_call(lib, &op) > 0;
}

int sel_library_unkeep(sel_library* lib, const char* key, int64_t at) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_UNKEEP;
    op.key = key;
    op.at = at;
    return user_call(lib, &op) > 0;
}

int sel_library_song_config_set(sel_library* lib, const char* key, const char* list) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_SET;
    op.key = key;
    op.name = "rp.config";
    op.value = list != NULL ? list : "";
    return user_call(lib, &op) > 0;
}

int sel_library_song_config_get(sel_library* lib, const char* key, char* out, uint32_t cap) {
    sel_user_op op;
    memset(&op, 0, sizeof op);
    op.op = SEL_USER_STICKER_GET;
    op.key = key;
    op.name = "rp.config";
    op.out = out;
    op.out_cap = cap;
    return user_call(lib, &op) > 0;
}
