#include "starcache.h"

#include <string.h>

uint64_t sel_star_hash(const char* key) {
    uint64_t h = 1469598103934665603ull;
    for (; *key != '\0'; key++) h = (h ^ (uint8_t)*key) * 1099511628211ull;
    return h != 0u ? h : 1u;
}

/* The slot holding h, or with want_free the first free slot of its probe run; SEL_STAR_CACHE when neither. */
static uint32_t slot_of(const sel_star_cache* c, uint64_t h, int want_free) {
    uint32_t i, at = (uint32_t)(h % (uint64_t)SEL_STAR_CACHE), free_at = SEL_STAR_CACHE;
    for (i = 0; i < (uint32_t)SEL_STAR_PROBE; i++) {
        uint32_t s = (at + i) % (uint32_t)SEL_STAR_CACHE;
        if (c->state[s] != 0u && c->hash[s] == h) return s;
        if (c->state[s] == 0u && free_at == SEL_STAR_CACHE) free_at = s;
    }
    return want_free ? free_at : SEL_STAR_CACHE;
}

uint32_t sel_star_get(sel_star_cache* c, const char* key) {
    uint64_t h;
    uint32_t s;
    size_t len;
    if (key == NULL || key[0] == '\0') return 0u;
    h = sel_star_hash(key);
    s = slot_of(c, h, 0);
    if (s != SEL_STAR_CACHE) return c->state[s] == 2u ? c->stars[s] : 0u;
    len = strlen(key) + 1u;
    if (c->want_n >= (uint32_t)SEL_STAR_BATCH || c->want_len + len + 1u > (size_t)SEL_STAR_BLK) return 0u; /* asked again after the next read lands */
    s = slot_of(c, h, 1);
    if (s == SEL_STAR_CACHE) s = (uint32_t)(h % (uint64_t)SEL_STAR_CACHE); /* probe run full: the home slot is reused */
    c->hash[s] = h;
    c->state[s] = 1u;
    c->stars[s] = 0u;
    memcpy(c->want + c->want_len, key, len);
    c->want_len += (uint32_t)len;
    c->want_hash[c->want_n++] = h;
    return 0u;
}

int sel_star_peek(const sel_star_cache* c, const char* key, uint32_t* stars) {
    uint32_t s;
    if (key == NULL || key[0] == '\0') return 0;
    s = slot_of(c, sel_star_hash(key), 0);
    if (s == SEL_STAR_CACHE || c->state[s] != 2u) return 0;
    *stars = c->stars[s];
    return 1;
}

uint32_t sel_star_take(sel_star_cache* c, char* blk, uint32_t cap, uint64_t* hash) {
    uint32_t n = c->want_n;
    if (n == 0u || c->want_len + 1u > cap) return 0u;
    memcpy(blk, c->want, c->want_len);
    blk[c->want_len] = '\0';
    memcpy(hash, c->want_hash, (size_t)n * sizeof *hash);
    c->want_n = 0u;
    c->want_len = 0u;
    return n;
}

void sel_star_fill(sel_star_cache* c, uint64_t h, int stars) {
    uint32_t s = slot_of(c, h, 1);
    if (stars < 0) stars = 0;
    if (stars > 5) stars = 5;
    if (s == SEL_STAR_CACHE) s = (uint32_t)(h % (uint64_t)SEL_STAR_CACHE);
    if (c->state[s] == 2u && c->hash[s] == h && c->stars[s] == (uint8_t)stars) return;
    c->hash[s] = h;
    c->stars[s] = (uint8_t)stars;
    c->state[s] = 2u;
    c->generation++;
}

void sel_star_forget(sel_star_cache* c, uint64_t h) {
    uint32_t s = slot_of(c, h, 0);
    if (s == SEL_STAR_CACHE) return;
    if (c->state[s] == 2u) c->generation++;
    c->state[s] = 0u;
}
