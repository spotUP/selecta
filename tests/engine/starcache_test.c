/* I1388L: the list rating cache (src/engine/starcache.c): a miss queues the key once, a read job takes the queue,
 * answers and RATE writes fill it, the generation moves only on a change, forget makes the key asked again. */
#include "../../src/engine/starcache.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static sel_star_cache c;

int main(void) {
    char blk[SEL_STAR_BLK + 1], key[32];
    uint64_t hash[SEL_STAR_BATCH];
    uint32_t n, g, i;

    memset(&c, 0, sizeof c);
    CHECK(sel_star_get(&c, "local:/a.mod") == 0u, "miss reads 0");
    CHECK(sel_star_get(&c, "local:/a.mod") == 0u, "second miss reads 0");
    CHECK(c.want_n == 1u, "a key is queued once, got %u", c.want_n);
    CHECK(sel_star_get(&c, "") == 0u && sel_star_get(&c, NULL) == 0u && c.want_n == 1u, "empty key is never queued");
    sel_star_get(&c, "local:/b.mod");
    n = sel_star_take(&c, blk, sizeof blk, hash);
    CHECK(n == 2u && c.want_n == 0u && c.want_len == 0u, "take moves both keys, n %u", n);
    CHECK(strcmp(blk, "local:/a.mod") == 0 && strcmp(blk + 13, "local:/b.mod") == 0 && blk[26] == '\0', "take lays keys out NUL-separated with the list end");
    CHECK(hash[0] == sel_star_hash("local:/a.mod"), "hash order follows the keys");
    CHECK(sel_star_get(&c, "local:/a.mod") == 0u && c.want_n == 0u, "a key being read is not queued again");

    g = c.generation;
    sel_star_fill(&c, hash[0], 4);
    sel_star_fill(&c, hash[1], 0); /* unrated answer */
    CHECK(c.generation != g, "an answer moves the generation");
    CHECK(sel_star_get(&c, "local:/a.mod") == 4u, "answer is read back");
    CHECK(sel_star_get(&c, "local:/b.mod") == 0u && c.want_n == 0u, "an unrated answer is known, not asked again");
    g = c.generation;
    sel_star_fill(&c, hash[0], 4);
    CHECK(c.generation == g, "the same value does not move the generation");
    sel_star_fill(&c, hash[0], 9);
    CHECK(sel_star_get(&c, "local:/a.mod") == 5u, "values clamp to 5");
    sel_star_fill(&c, sel_star_hash("local:/c.mod"), 2); /* a RATE of a song no list asked for yet */
    CHECK(sel_star_get(&c, "local:/c.mod") == 2u && c.want_n == 0u, "a RATE fills without a read");

    sel_star_forget(&c, hash[0]);
    CHECK(sel_star_get(&c, "local:/a.mod") == 0u && c.want_n == 1u, "a forgotten key is asked again");
    n = sel_star_take(&c, blk, sizeof blk, hash);
    CHECK(n == 1u, "take after forget, n %u", n);

    for (i = 0; i < SEL_STAR_BATCH + 8u; i++) {
        snprintf(key, sizeof key, "local:/n%u.mod", i);
        sel_star_get(&c, key);
    }
    CHECK(c.want_n == SEL_STAR_BATCH, "the batch holds at most SEL_STAR_BATCH keys, got %u", c.want_n);
    n = sel_star_take(&c, blk, sizeof blk, hash);
    for (i = 0; i < n; i++) sel_star_fill(&c, hash[i], (int)(i % 6u));
    for (i = 0; i < SEL_STAR_BATCH + 8u; i++) {
        snprintf(key, sizeof key, "local:/n%u.mod", i);
        sel_star_get(&c, key);
    }
    CHECK(c.want_n == 8u, "keys that did not fit are asked on the next pass, got %u", c.want_n);
    CHECK(sel_star_get(&c, "local:/n7.mod") == 1u, "filled batch reads back, n7 = %u", sel_star_get(&c, "local:/n7.mod"));
    CHECK(sel_star_get(&c, "local:/c.mod") == 2u, "older entries survive");

    printf(failures ? "starcache-unit: %d failure(s)\n" : "starcache-unit: ok\n", failures);
    return failures ? 1 : 0;
}
