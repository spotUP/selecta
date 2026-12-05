/* I1544a: party queue fair order (design 2026-12-05-i1543-jam-party.md sections 4, 9, 11.3). Round robin by guest over
 * 3 guests after the hand-added rows and before the play context, the 3-waiting cap, duplicate refusal, kick drops the
 * guest's waiting songs, host remove, and "Added by" surviving a swap. */
#include <selecta/host.h>

#include <stdio.h>
#include <string.h>

#include "jam.h"

static int g_fail;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

/* The paths from position `from` on, space separated. */
static const char* order(const sel_queue* q, uint32_t from) {
    static char buf[512];
    uint32_t i;

    buf[0] = '\0';
    for (i = from; i < q->count; i++) {
        if (buf[0]) strcat(buf, " ");
        strcat(buf, sel_queue_path(q, i));
    }
    return buf;
}

static uint32_t id_of(const sel_queue* q, const char* path) {
    uint32_t i;

    for (i = 0; i < q->count; i++) {
        if (strcmp(sel_queue_path(q, i), path) == 0) return q->entries[i].id;
    }
    return 0;
}

int main(void) {
    const sel_host* host = sel_host_default();
    static sel_jam j;
    sel_queue q;
    uint32_t a, b, c, id, ctx;
    const uint32_t from = 1; /* "now" at position 0 is playing */

    CHECK(sel_queue_init(&q, host, 64, 4096));
    CHECK(sel_jam_start(&j) == 0);
    CHECK(j.active && strlen(j.token) == SEL_HTTP_TOKEN_LEN && strlen(j.code) == SEL_JAM_CODE_LEN);
    CHECK(sel_queue_insert(&q, SEL_QUEUE_NONE, "now", &id));
    CHECK(sel_queue_insert(&q, SEL_QUEUE_NONE, "h1", &id));
    CHECK(sel_queue_insert(&q, SEL_QUEUE_NONE, "ctx1", &ctx));
    q.entries[sel_queue_index_of(&q, ctx)].flags |= SEL_QUEUE_FLAG_CONTEXT;

    a = sel_jam_join(&j, "Anna");
    b = sel_jam_join(&j, "Bo");
    c = sel_jam_join(&j, "Cia");
    CHECK(a && b && c && a != b && b != c);

    /* Round robin: added in a burst per guest, played in turns. */
    CHECK(sel_jam_add(&j, &q, from, a, "a1", NULL) == 0);
    CHECK(sel_jam_add(&j, &q, from, a, "a2", NULL) == 0);
    CHECK(sel_jam_add(&j, &q, from, a, "a3", NULL) == 0);
    CHECK(sel_jam_add(&j, &q, from, b, "b1", NULL) == 0);
    CHECK(sel_jam_add(&j, &q, from, b, "b2", NULL) == 0);
    CHECK(sel_jam_add(&j, &q, from, c, "c1", NULL) == 0);
    CHECK(strcmp(order(&q, from), "h1 a1 b1 c1 a2 b2 a3 ctx1") == 0);
    printf("round robin: %s\n", order(&q, from));
    CHECK(sel_jam_added_by(&j, id_of(&q, "b2")) == b);
    CHECK(sel_jam_added_by(&j, id_of(&q, "h1")) == 0);

    /* Cap at 3 waiting, duplicates refused, unknown guest refused. */
    CHECK(sel_jam_waiting(&j, &q, from, a) == 3);
    CHECK(sel_jam_fair_slot(&j, &q, from, a) == SEL_QUEUE_NONE);
    CHECK(sel_jam_add(&j, &q, from, a, "a4", NULL) == SEL_JAM_E_CAP);
    CHECK(sel_jam_add(&j, &q, from, c, "b1", NULL) == SEL_JAM_E_QUEUED);
    CHECK(sel_jam_add(&j, &q, from, 99, "x", NULL) == SEL_JAM_E_GUEST);

    /* "Added by" is keyed by entry id, so a swap keeps it. */
    CHECK(sel_queue_swap(&q, id_of(&q, "a1"), id_of(&q, "c1")));
    CHECK(sel_jam_added_by(&j, id_of(&q, "a1")) == a && sel_jam_added_by(&j, id_of(&q, "c1")) == c);
    CHECK(sel_queue_swap(&q, id_of(&q, "a1"), id_of(&q, "c1")));

    /* Kick drops the guest and their waiting songs only. */
    CHECK(sel_jam_kick(&j, &q, from, b) == 2);
    CHECK(strcmp(order(&q, from), "h1 a1 c1 a2 a3 ctx1") == 0);
    CHECK(sel_jam_guest_find(&j, b) == NULL && sel_jam_guest_find(&j, c) != NULL);
    CHECK(sel_jam_add(&j, &q, from, b, "b3", NULL) == SEL_JAM_E_GUEST);

    /* Host remove frees a turn; the next songs still take their round. */
    id = id_of(&q, "a1");
    CHECK(sel_jam_remove(&j, &q, id) == 0);
    CHECK(sel_jam_added_by(&j, id) == 0);
    CHECK(sel_jam_remove(&j, &q, id) == SEL_JAM_E_ENTRY);
    CHECK(sel_jam_add(&j, &q, from, a, "a4", NULL) == 0);
    CHECK(sel_jam_add(&j, &q, from, c, "c2", NULL) == 0);
    CHECK(strcmp(order(&q, from), "h1 c1 a2 a3 c2 a4 ctx1") == 0);
    printf("after kick and remove: %s\n", order(&q, from));

    sel_jam_end(&j);
    CHECK(!j.active && sel_jam_join(&j, "late") == 0);
    sel_queue_free(&q, host);
    if (g_fail) {
        printf("jam_fair_order FAILED (%d)\n", g_fail);
        return 1;
    }
    printf("jam_fair_order_ok\n");
    return 0;
}
