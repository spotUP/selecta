/* Catalogue service for source plugins (I517 D2). `sel_host.catalogue` returns the table. A source never sees the
 * database: it opens a batch, queues rows, commits. The engine batches the rows into library requests. */
#ifndef SELECTA_CATALOGUE_H
#define SELECTA_CATALOGUE_H

#include <selecta/host.h>
#include <selecta/source.h>

SEL_EXTERN_C_BEGIN

typedef struct sel_catalogue_song {
    const char* path;   /* path inside the source */
    const char* format; /* "" = unknown */
    const char* artist;
    const char* album;
    const char* name;
    const char* md5;    /* "" = unknown */
    int64_t size;
    int32_t duration_ms; /* 0 = unknown */
    int32_t year;        /* 0 = unknown */
    const char* cover_url; /* I1401d: http(s) image URL the song's source offers as its cover; NULL or "" = none */
    /* I1443b: a C64 SID's raw header author and released text; the host splits them into artist, group (album) and year with
     * sel_sid_credit. NULL = none. A source that sets them zeroes the struct first. */
    const char* sid_author;
    const char* sid_released;
    /* I1521a: the group or publisher (Browse by Group), NULL or "" = unknown. A SID credit's group fills group when the source
     * gives none. The sound chip is a chip.<Name> sticker (I1521a-CHIPCOL), not a catalogue field. */
    const char* group;
    /* I1392k/p: the genre the source names (DLNA upnp:genre, a radio station's first tag), NULL or "" = none; stored at rank 3
     * (a lookup never overwrites it). */
    const char* genre;
} sel_catalogue_song;

/* Side data for a song that already has a row (HVSC Songlengths.md5 and STIL): stickers are name/value notes stored
 * under the song. */
typedef struct sel_catalogue_sticker {
    const char* name;
    const char* value;
} sel_catalogue_sticker;

typedef struct sel_catalogue_note {
    const char* path;   /* path inside the source; a path without a row is skipped */
    const char* md5;    /* "" or NULL = keep */
    int32_t duration_ms; /* 0 = keep */
    const sel_catalogue_sticker* stickers;
    uint32_t sticker_n;
} sel_catalogue_note;

typedef struct sel_catalogue_dir_sink {
    void* ctx;
    int (*entry)(void* ctx, const char* name, int is_dir); /* nonzero stops the listing */
} sel_catalogue_dir_sink;

typedef struct sel_catalogue {
    /* Starts a batch for `source_id`. 0 when one is open already or the library is absent. */
    int (*begin)(const sel_host* host, const char* source_id);
    /* Queues one song row; flushes to the library when the queue is full. 0 on failure. */
    int (*song)(const sel_host* host, const sel_catalogue_song* s);
    /* Removes the songs at `paths` of the open source (a changelog's deleted entries). */
    int (*remove)(const sel_host* host, const char* const* paths, uint32_t count);
    /* Re-keys the row at `from` to the song `to` in place; ratings, history and playlist entries stay. */
    int (*move)(const sel_host* host, const char* from, const sel_catalogue_song* to);
    /* Writes what is queued and ends the batch. 0 when any write failed. */
    int (*commit)(const sel_host* host);
    /* Drops the queue and ends the batch. */
    void (*abort)(const sel_host* host);
    /* The directory a source keeps downloads in, created; "<cache>/sync/<source_id>". 0 when it cannot be made. */
    int (*cache_dir)(const sel_host* host, const char* source_id, char* out, uint32_t n);
    /* Lists one directory of the machine (a local mirror copy). 0 when it cannot be listed. */
    int (*list_dir)(const sel_host* host, const char* path, const sel_catalogue_dir_sink* sink);
    /* Epoch seconds the engine stamps on new rows. */
    int64_t (*now)(const sel_host* host);
    /* Writes `count` notes onto songs already in the library, after the queued rows. Returns the number of songs
     * annotated, or -1 when the batch is rejected. */
    int32_t (*annotate)(const sel_host* host, const sel_catalogue_note* notes, uint32_t count);
    /* I894a6: the open source's sync state, kept by the engine in the library db under `key` and dropped when the
     * source's last row goes (a removed source, a reset db, another db all start with no state). state_get copies up
     * to `cap` bytes into `buf` (NULL = size query) and sets *len to the full size; 1 when the key exists.
     * state_set stores the blob (data NULL = delete the key); 1 when stored. Both need an open batch. */
    int (*state_get)(const sel_host* host, const char* key, void* buf, uint32_t cap, uint32_t* len);
    int (*state_set)(const sel_host* host, const char* key, const void* data, uint32_t len);
    /* I1026: reports how far the fetch has come, `done` of `total` units (rows, files, bytes: the source's choice). The UI
     * draws a progress bar from it; a source that never calls it (or passes total 0) shows an indeterminate sweep. */
    void (*progress)(const sel_host* host, uint32_t done, uint32_t total);
    /* I1053a: searches the synced rows of `source_id` (FTS scoped to that source) for `query`; every hit goes to `out` like a live
     * source's. Returns the hits delivered, SEL_CATALOGUE_NOT_SYNCED (I1053b) when the source has no rows yet, -1 on a failure.
     * Needs no open batch; it runs through the library's serialised request path, so it is safe on the job thread. */
    int (*search)(const sel_host* host, const char* source_id, const char* query, sel_search_sink* out);
    /* I1231: the same search over `n` sources in ONE library request: one FTS5 query over the synced rows, grouped by source.
     * rc[i] = the hits delivered to outs[i], or SEL_CATALOGUE_NOT_SYNCED. Returns 1 when it ran, 0 when the query needs each
     * source's own `search` (not bare words), -1 on a failure. Same thread rules as `search`. */
    int (*search_many)(const sel_host* host, const char* const* source_ids, uint32_t n, const char* query, sel_search_sink* outs,
                       int* rc);
} sel_catalogue;

#define SEL_CATALOGUE_NOT_SYNCED (-2)

/* The one search hook body of every catalogue source (I1053a): the descriptor's `search` calls this with its own id. */
static inline int sel_catalogue_search(const sel_host* host, const char* source_id, const char* query, sel_search_sink* out) {
    const sel_catalogue* c = host != NULL && host->catalogue != NULL ? host->catalogue(host) : NULL;

    return c != NULL && c->search != NULL ? c->search(host, source_id, query, out) : -1;
}

SEL_EXTERN_C_END

#endif /* SELECTA_CATALOGUE_H */
