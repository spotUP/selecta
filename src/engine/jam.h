/* Jam / party queue session (I1544a; design thoughts/shared/designs/2026-12-05-i1543-jam-party.md sections 2 and 4).
 * The host's engine queue is the party queue; this object only adds the guest list, the "Added by" side map
 * (queue entry id -> guest id; queue ids are never reused, so the map stays exact across move, swap and shuffle) and
 * the fair insertion rule: round robin by guest, at most SEL_JAM_WAITING_MAX waiting songs per guest, guest songs after
 * the hand-added rows and before the play context. Fixed size, no allocation. Single threaded: the engine thread. */
#ifndef SELECTA_ENGINE_JAM_H
#define SELECTA_ENGINE_JAM_H

#include <stdint.h>

#include <selecta/jam.h> /* the session structs and the UI lookups */

#include "net/http_token.h"
#include "queue.h"

#if SEL_JAM_TOKEN_LEN != SEL_HTTP_TOKEN_LEN
#error "include/selecta/jam.h SEL_JAM_TOKEN_LEN must equal SEL_HTTP_TOKEN_LEN"
#endif

#define SEL_JAM_E_ENTROPY -1 /* no unguessable token: no session */
#define SEL_JAM_E_GUEST -2   /* unknown guest id */
#define SEL_JAM_E_CAP -3     /* the guest already has SEL_JAM_WAITING_MAX songs waiting */
#define SEL_JAM_E_QUEUED -4  /* that song is already waiting */
#define SEL_JAM_E_FULL -5    /* queue or map full */
#define SEL_JAM_E_ENTRY -6   /* no such queue entry */

/* Clears the session and makes a fresh token and join code. 0, or SEL_JAM_E_ENTROPY (session stays inactive). */
int sel_jam_start(sel_jam* j);
/* Ends the session; the token dies with it. */
void sel_jam_end(sel_jam* j);

/* Adds a guest (name cut to SEL_JAM_NAME_MAX - 1 bytes). Returns the guest id, 0 when the list is full or no session. */
uint32_t sel_jam_join(sel_jam* j, const char* name);

/* `from` is the first waiting position (the row after the one playing; 0 when nothing plays). */
uint32_t sel_jam_waiting(const sel_jam* j, const sel_queue* q, uint32_t from, uint32_t guest_id);

/* Where the guest's next song goes: round robin by guest after the hand-added rows, before the first play-context row.
 * SEL_QUEUE_NONE when the guest is at the cap. */
uint32_t sel_jam_fair_slot(const sel_jam* j, const sel_queue* q, uint32_t from, uint32_t guest_id);

/* Inserts `path` for the guest at the fair slot and records "Added by". 0 with *id_out set, or SEL_JAM_E_*. */
int sel_jam_add(sel_jam* j, sel_queue* q, uint32_t from, uint32_t guest_id, const char* path, uint32_t* id_out);

/* Host remove: drops the queue entry and its map row. 0, or SEL_JAM_E_ENTRY when the id is not in the queue. */
int sel_jam_remove(sel_jam* j, sel_queue* q, uint32_t entry_id);

/* Kick: removes the guest and every waiting song of theirs (positions >= from). Returns the songs removed, or
 * SEL_JAM_E_GUEST. Played rows keep their map row. */
int sel_jam_kick(sel_jam* j, sel_queue* q, uint32_t from, uint32_t guest_id);

#endif /* SELECTA_ENGINE_JAM_H */
