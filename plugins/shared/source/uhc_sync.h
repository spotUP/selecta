/* The UHC bulk catalogue sync (row I1521b, design 2026-11-25-i1521-source-browse.md section 9, D5 as revised): one GET of
 * the whole UHC index for a searchtype (empty searchwords, no searchlimit) into the plugin's cache dir, every row through the
 * plugin's own UHC row callback into the host catalogue (cat->song), at most once a day. Modules.pl rows carry a genre; it is
 * stored as the song sticker "genre" (the hippo_sync pattern). The sink is shared with the Turran file-list sync. */
#ifndef SELECTA_SHARED_UHC_SYNC_H
#define SELECTA_SHARED_UHC_SYNC_H

#include <selecta/catalogue.h>
#include <selecta/host.h>
#include <selecta/source.h>

#include "source/sync_stat.h"
#include "source/uhc.h"

#include <stdint.h>

#define SEL_UHC_SYNC_DAY 86400
#define SEL_UHC_SYNC_NOTES 32
#define SEL_UHC_SYNC_PATH 400

typedef struct sel_uhc_sync_stats {
    uint32_t rows;     /* songs written */
    uint32_t requests; /* HTTP requests */
    uint32_t bytes;    /* index bytes downloaded */
    int fresh;         /* 1 when the last sync is under a day old and nothing was fetched */
} sel_uhc_sync_stats;

/* A sel_search_sink whose rows become catalogue songs. `sink` is first so a row callback that takes a sel_search_sink* ctx
 * (sel_amp_row, sel_turran_row) works on it unchanged. */
typedef struct sel_uhc_sync_sink {
    sel_search_sink sink;
    const sel_host* host;
    const sel_catalogue* cat;
    const char* source_id;
    sel_uhc_sync_stats* st;
    const char* md5;    /* next row's md5, "" = unknown (Turran file list) */
    int64_t size;       /* next row's size, 0 = unknown */
    char genre[64];     /* next row's genre, "" = none */
    int failed;
    uint32_t note_n;
    char note_path[SEL_UHC_SYNC_NOTES][SEL_UHC_SYNC_PATH];
    char note_genre[SEL_UHC_SYNC_NOTES][64];
} sel_uhc_sync_sink;

void sel_uhc_sync_sink_init(sel_uhc_sync_sink* s, const sel_host* host, const sel_catalogue* cat, const char* source_id,
                            sel_uhc_sync_stats* st);
/* Writes the genre notes still queued. 0 when the catalogue rejected them. */
int sel_uhc_sync_sink_flush(sel_uhc_sync_sink* s);

/* With a batch open: 1 when the source synced less than a day before `now` (the caller aborts and fetches nothing). */
int sel_uhc_sync_fresh(const sel_host* host, const sel_catalogue* cat, int64_t now);
void sel_uhc_sync_stamp(const sel_host* host, const sel_catalogue* cat, int64_t now);

/* Syncs `source_id` from the UHC index `searchtype` at https://uhc.megaburken.net. A plugin's sync argument is the site
 * home, not the index, so it is not taken (SYNC-AGAIN-D4F7); `base_env` names the environment variable that replaces the
 * base (tests). Returns 1 on success (also when fresh), 0 on a failure (the batch is aborted, the catalogue keeps its rows). */
int sel_uhc_sync(const sel_host* host, const char* source_id, const char* base_env, const char* searchtype, sel_uhc_row_fn row,
                 int64_t now, sel_uhc_sync_stats* st);

/* The counters a plugin's sync op reports (the asma_sync_host pattern). */
static inline void sel_uhc_sync_report(sel_tag* stats, uint32_t cap, const sel_uhc_sync_stats* st) {
    sel_sync_stat(stats, cap, SEL_SYNC_LISTING_ROWS, st->rows);
    sel_sync_stat(stats, cap, SEL_SYNC_NET_BYTES, st->bytes);
    sel_sync_stat(stats, cap, SEL_SYNC_NET_REQUESTS, st->requests);
}

#endif
