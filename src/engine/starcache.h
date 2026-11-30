/* I1388L: the engine's cache of song ratings for list rows (view rows and the published queue), so every list shows
 * and sorts by the same stars without a library call on the pump thread. A miss queues the key; the engine reads the
 * queued keys on a library read thread (sel_library_rating_get_many) and files the answers with sel_star_fill. */
#ifndef SELECTA_ENGINE_STARCACHE_H
#define SELECTA_ENGINE_STARCACHE_H

#include <stdint.h>

enum { SEL_STAR_CACHE = 1024, SEL_STAR_BATCH = 64, SEL_STAR_BLK = 8192, SEL_STAR_PROBE = 16 };

typedef struct sel_star_cache {
    uint64_t hash[SEL_STAR_CACHE];
    uint8_t stars[SEL_STAR_CACHE];
    uint8_t state[SEL_STAR_CACHE]; /* 0 free, 1 asked (queued or being read), 2 known */
    char want[SEL_STAR_BLK];       /* queued keys, each NUL-terminated */
    uint64_t want_hash[SEL_STAR_BATCH];
    uint32_t want_n, want_len;
    uint32_t generation; /* moves whenever a known rating changes: lists read their stars again */
} sel_star_cache;

/* The FNV-1a hash the cache files a song key under (never 0). */
uint64_t sel_star_hash(const char* key);
/* The rating 0..5 of key; 0 also while unknown, then the key is queued (when the batch has room) for the next read. */
uint32_t sel_star_get(sel_star_cache* c, const char* key);
/* MAC-RATING-DARK: 1 and the rating in *stars when key is known (read, or a RATE just sent); 0 otherwise. Never queues. */
int sel_star_peek(const sel_star_cache* c, const char* key, uint32_t* stars);
/* Moves the queued keys to a read job: copies want[] (plus the list terminator "\0") into blk (cap bytes) and the
 * hashes into hash[]; returns their number and empties the queue. 0 when nothing is queued or blk is too small. */
uint32_t sel_star_take(sel_star_cache* c, char* blk, uint32_t cap, uint64_t* hash);
/* Files a rating (clamped to 0..5) for a hash: a read answer, or a RATE the user just sent. */
void sel_star_fill(sel_star_cache* c, uint64_t h, int stars);
/* Drops a hash so the next sel_star_get asks again (a read that a rating write overtook, a failed write). */
void sel_star_forget(sel_star_cache* c, uint64_t h);

#endif
