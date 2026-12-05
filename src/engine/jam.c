/* Jam / party queue session; see jam.h. */
#include "jam.h"

#include <string.h>

#include "entropy.h"

int sel_jam_start(sel_jam* j) {
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; /* 32 symbols, no 0/O or 1/I */
    unsigned char raw[SEL_JAM_CODE_LEN];
    unsigned i;

    memset(j, 0, sizeof *j);
    if (sel_http_token_make(j->token) != 0 || sel_entropy_bytes(raw, sizeof raw) != 0) {
        memset(j, 0, sizeof *j);
        return SEL_JAM_E_ENTROPY;
    }
    for (i = 0; i < SEL_JAM_CODE_LEN; i++) {
        j->code[i] = alphabet[raw[i] & 31];
    }
    j->code[SEL_JAM_CODE_LEN] = '\0';
    j->next_guest_id = 1;
    j->active = 1;
    return 0;
}

void sel_jam_end(sel_jam* j) {
    memset(j, 0, sizeof *j);
}

static int guest_index(const sel_jam* j, uint32_t guest_id) {
    uint32_t i;

    for (i = 0; i < j->guest_count; i++) {
        if (j->guests[i].id == guest_id) {
            return (int)i;
        }
    }
    return -1;
}

uint32_t sel_jam_join(sel_jam* j, const char* name) {
    sel_jam_guest* g;
    size_t n = name ? strlen(name) : 0;

    if (!j->active || j->guest_count >= SEL_JAM_GUESTS_MAX) {
        return 0;
    }
    g = &j->guests[j->guest_count++];
    memset(g, 0, sizeof *g);
    if (n >= SEL_JAM_NAME_MAX) {
        n = SEL_JAM_NAME_MAX - 1;
    }
    if (n) {
        memcpy(g->name, name, n);
    }
    g->id = j->next_guest_id++;
    return g->id;
}

const sel_jam_guest* sel_jam_guest_find(const sel_jam* j, uint32_t guest_id) {
    int i = guest_index(j, guest_id);

    return i < 0 ? NULL : &j->guests[i];
}

uint32_t sel_jam_added_by(const sel_jam* j, uint32_t entry_id) {
    uint32_t i;

    for (i = 0; i < j->added_count; i++) {
        if (j->added[i].entry_id == entry_id) {
            return j->added[i].guest_id;
        }
    }
    return 0;
}

static void forget(sel_jam* j, uint32_t entry_id) {
    uint32_t i;

    for (i = 0; i < j->added_count; i++) {
        if (j->added[i].entry_id == entry_id) {
            j->added[i] = j->added[--j->added_count];
            return;
        }
    }
}

/* Drops map rows of entries no longer in the queue (removed or cleared by the engine). */
static void prune(sel_jam* j, const sel_queue* q) {
    uint32_t i = 0;

    while (i < j->added_count) {
        if (sel_queue_index_of(q, j->added[i].entry_id) == SEL_QUEUE_NONE) {
            j->added[i] = j->added[--j->added_count];
        } else {
            i++;
        }
    }
}

uint32_t sel_jam_waiting(const sel_jam* j, const sel_queue* q, uint32_t from, uint32_t guest_id) {
    uint32_t i, n = 0;

    for (i = from; i < q->count; i++) {
        if (sel_jam_added_by(j, q->entries[i].id) == guest_id) {
            n++;
        }
    }
    return n;
}

uint32_t sel_jam_fair_slot(const sel_jam* j, const sel_queue* q, uint32_t from, uint32_t guest_id) {
    uint32_t rounds[SEL_JAM_GUESTS_MAX];
    uint32_t r, i, at;

    if (from > q->count) {
        from = q->count;
    }
    r = sel_jam_waiting(j, q, from, guest_id);
    if (r >= SEL_JAM_WAITING_MAX) {
        return SEL_QUEUE_NONE;
    }
    /* The new song is the guest's round r: it goes after every hand-added row and after every guest row of round <= r,
     * so with guests A, B, C the waiting rows read A1 B1 C1 A2 B2 C2 ... whatever order they were added in. */
    memset(rounds, 0, sizeof rounds);
    at = from;
    for (i = from; i < q->count && !(q->entries[i].flags & SEL_QUEUE_FLAG_CONTEXT); i++) {
        int gi = guest_index(j, sel_jam_added_by(j, q->entries[i].id));

        if (gi < 0 || rounds[gi]++ <= r) { /* gi < 0: a host row (guest id 0 is never in the list) */
            at = i + 1;
        }
    }
    return at;
}

int sel_jam_add(sel_jam* j, sel_queue* q, uint32_t from, uint32_t guest_id, const char* path, uint32_t* id_out) {
    int gi = guest_index(j, guest_id);
    uint32_t i, at, id;

    if (!j->active || gi < 0) {
        return SEL_JAM_E_GUEST;
    }
    for (i = from; i < q->count; i++) {
        if (!(q->entries[i].flags & SEL_QUEUE_FLAG_DIVIDER) && strcmp(sel_queue_path(q, i), path) == 0) {
            return SEL_JAM_E_QUEUED;
        }
    }
    at = sel_jam_fair_slot(j, q, from, guest_id);
    if (at == SEL_QUEUE_NONE) {
        return SEL_JAM_E_CAP;
    }
    if (j->added_count >= SEL_JAM_ADDED_MAX) {
        prune(j, q);
        if (j->added_count >= SEL_JAM_ADDED_MAX) {
            return SEL_JAM_E_FULL;
        }
    }
    if (!sel_queue_insert(q, at, path, &id)) {
        return SEL_JAM_E_FULL;
    }
    j->added[j->added_count].entry_id = id;
    j->added[j->added_count].guest_id = guest_id;
    j->added_count++;
    j->guests[gi].adds++;
    if (id_out) {
        *id_out = id;
    }
    return 0;
}

int sel_jam_remove(sel_jam* j, sel_queue* q, uint32_t entry_id) {
    if (sel_queue_remove(q, entry_id) == SEL_QUEUE_NONE) {
        return SEL_JAM_E_ENTRY;
    }
    forget(j, entry_id);
    return 0;
}

int sel_jam_kick(sel_jam* j, sel_queue* q, uint32_t from, uint32_t guest_id) {
    int gi = guest_index(j, guest_id);
    uint32_t i;
    int n = 0;

    if (gi < 0) {
        return SEL_JAM_E_GUEST;
    }
    /* Back to front: a removal shifts only the rows after it. */
    for (i = q->count; i > from; i--) {
        uint32_t id = q->entries[i - 1].id;

        if (sel_jam_added_by(j, id) == guest_id) {
            (void)sel_queue_remove(q, id);
            forget(j, id);
            n++;
        }
    }
    j->guest_count--;
    memmove(&j->guests[gi], &j->guests[gi + 1], (j->guest_count - (uint32_t)gi) * sizeof j->guests[0]);
    return n;
}
