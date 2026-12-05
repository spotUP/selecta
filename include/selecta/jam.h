/* Jam / party session state the UIs read (I1544; design thoughts/shared/designs/2026-12-05-i1543-jam-party.md sections 4
 * and 7): the guest list, the "Added by" map and the two lookups. Public so the UI plugins read the engine-owned session
 * (sel_engine_jam) through the SDK; the mutating calls stay engine-private in src/engine/jam.h. */
#ifndef SELECTA_JAM_H
#define SELECTA_JAM_H

#include <stdint.h>

#define SEL_JAM_GUESTS_MAX 32
#define SEL_JAM_NAME_MAX 32
#define SEL_JAM_ADDED_MAX 256 /* map rows; rows of entries no longer in the queue are pruned when it fills */
#define SEL_JAM_WAITING_MAX 3 /* waiting songs per guest (decision 11.3) */
#define SEL_JAM_CODE_LEN 6
#define SEL_JAM_TOKEN_LEN 32 /* SEL_HTTP_TOKEN_LEN; src/engine/jam.h checks they agree */

typedef struct sel_jam_guest {
    uint32_t id; /* 1.. never reused within a session; 0 is the host */
    uint32_t adds;
    char name[SEL_JAM_NAME_MAX];
} sel_jam_guest;

typedef struct sel_jam_added {
    uint32_t entry_id;
    uint32_t guest_id;
} sel_jam_added;

typedef struct sel_jam {
    int active;
    char token[SEL_JAM_TOKEN_LEN + 1];
    char code[SEL_JAM_CODE_LEN + 1]; /* typed join code, from an alphabet without 0/O and 1/I */
    sel_jam_guest guests[SEL_JAM_GUESTS_MAX];
    uint32_t guest_count;
    uint32_t next_guest_id;
    sel_jam_added added[SEL_JAM_ADDED_MAX];
    uint32_t added_count;
} sel_jam;

const sel_jam_guest* sel_jam_guest_find(const sel_jam* j, uint32_t guest_id);

/* Guest id that added this queue entry, 0 for the host (or not a session row). */
uint32_t sel_jam_added_by(const sel_jam* j, uint32_t entry_id);

#endif /* SELECTA_JAM_H */
