/* Synced Jam (I1543b, design thoughts/shared/designs/2026-12-05-i1543-jam-party.md section 6). Engine-agnostic: the host
 * side (pusher) and the follower talk to their player through sel_jam_ops, so the sync rule is testable with fake players
 * (tests/engine/jam_follow_test.c) and the glue (jam_host.c) binds the ops to the engine.
 * - Host: sel_jam_pusher_tick each turn pushes `jam now key=<song key> sub=<n> pos_ms=<p> at=<host clock ms> paused=<0|1>`
 *   to the followers (sel_remote_push) when the song, subsong or pause state changes, the position jumps (seek), a
 *   follower joined, or every 5 s (heartbeat).
 * - Follower: joins over the remote protocol (AUTH, 3 PINGs for the clock offset, JAM_FOLLOW, paged SNAPSHOT_QUEUE) as
 *   a state machine stepped by sel_jam_follow_turn (I1543c: the engine thread never waits on the network), then each
 *   turn reads pushes without blocking, mirrors the host queue after `changed QUEUE_CHANGED`, opens the host's key and
 *   re-seeks only when the drift passes SEL_JAM_DRIFT_MS. Env SELECTA_JAM_NO_RESEEK=1 turns the re-seek off (red proof).
 * C89, no threads (the Amiga runs it too). */
#ifndef SEL_JAM_FOLLOW_H
#define SEL_JAM_FOLLOW_H

#include <stddef.h>
#include <stdint.h>

#include "remote/remote_proto.h"

#define SEL_JAM_KEY_MAX 1200u    /* SEL_SONG_KEY_MAX */
#define SEL_JAM_DRIFT_MS 1500u   /* design 6: re-seek only past 1.5 s */
#define SEL_JAM_JUMP_MS 1000u    /* host: a position this far off the expected one is a seek, pushed at once */
#define SEL_JAM_BEAT_MS 5000u    /* host heartbeat */
#define SEL_JAM_SNAP_PAGE 50u    /* SNAPSHOT_QUEUE rows per request: fits SEL_REMOTE_REPLY_MAX */

typedef struct sel_jam_ops {
    /* 1 while a song plays, 2 while it is paused: its song key, subsong and position; 0 none (key left ""). Both sides. */
    int (*now)(void* ctx, char* key, size_t cap, uint32_t* sub, uint32_t* pos_ms);
    /* Follower: start `key` at subsong `sub`; -1 when the key is not available here (local file, no player). */
    int (*open)(void* ctx, const char* key, uint32_t sub);
    void (*seek)(void* ctx, uint32_t pos_ms);
    void (*stop)(void* ctx);
    /* Follower: replace the queue with the host's `n` paths ("p\0p\0..."). */
    void (*mirror)(void* ctx, const char* paths, uint32_t n);
    /* Follower: pause (1) or resume (0) the playing song. */
    void (*pause)(void* ctx, int on);
} sel_jam_ops;

typedef struct sel_jam_pusher {
    char key[SEL_JAM_KEY_MAX];
    uint32_t sub, pos;
    unsigned long at, beat; /* host clock of the last sample and of the last push */
    int have, paused;
} sel_jam_pusher;

/* Host: one turn. Pushes to the JAM_FOLLOW connections of `s` when due. */
void sel_jam_pusher_tick(sel_jam_pusher* p, sel_remote* s, const sel_jam_ops* ops, void* ctx);
/* Formats the push line; exposed for the test. */
void sel_jam_now_line(char* out, size_t cap, const char* key, uint32_t sub, uint32_t pos_ms, unsigned long at, int paused);

#define SEL_JAM_STEP_FOLLOW 0 /* joined */

typedef struct sel_jam_follower {
    int h; /* connection, -1 none */
    int step;             /* join step (jam_follow.c), SEL_JAM_STEP_FOLLOW once joined */
    int snapping;         /* a SNAPSHOT_QUEUE page is in flight */
    unsigned long deadline; /* the step in flight fails at this local clock */
    void (*row)(struct sel_jam_follower* f, const char* row); /* reply rows of the request in flight */
    char token[SEL_REMOTE_TOKEN_MAX + 1u];
    unsigned long ping_t0, best;
    int pings;
    uint32_t snap_from;
    int paused;           /* the host is paused: the anchor does not advance */
    const sel_jam_ops* ops;
    void* ctx;
    long offset;          /* host clock - local clock, ms */
    char host[64];        /* "ip:port" for the UI */
    int idle;             /* IDLE QUEUE_CHANGED parked on the host */
    int changed;          /* the host queue moved: re-snapshot when the IDLE answer is in */
    int no_reseek;        /* SELECTA_JAM_NO_RESEEK=1 */
    int unavailable;      /* the host's song is "Not available here" */
    int have;             /* an anchor arrived */
    char key[SEL_JAM_KEY_MAX];
    uint32_t sub, pos;    /* host anchor: pos at host clock `at` */
    unsigned long at, next_check;
    unsigned long reseeks; /* drift corrections, for the test */
    size_t rb_len, rb_pos, len;
    char rb[512];
    char line[SEL_REMOTE_LINE_MAX + 1u];
    char* snap;           /* queue mirror being built: "p\0p\0..." */
    size_t snap_len, snap_cap;
    uint32_t snap_n, snap_rows;
    unsigned long pong;
} sel_jam_follower;

/* Splits `selecta://jam/<ip>:<port>/<token>` (or `<ip>:<port>/<token>`). 0 ok, -1 malformed. */
int sel_jam_link_parse(const char* link, char* ip, size_t ip_cap, unsigned* port, char* token, size_t token_cap);
/* Starts a join without blocking: parses the link and starts the connect. 0 started (step the join with
 * sel_jam_follow_turn), -1 failed (nothing changed locally). */
int sel_jam_follow_join(sel_jam_follower* f, const char* link, const sel_jam_ops* ops, void* ctx);
/* One turn without blocking: advances the join, then follows. 0 joining or following (f->step tells which), -1 the join
 * failed or timed out, or the host went away (the follower is closed). */
int sel_jam_follow_turn(sel_jam_follower* f);
/* Closes the connection and stops the host's song. The glue restores the own queue. */
void sel_jam_follow_leave(sel_jam_follower* f);
/* Expected host position now (local clock + offset), ms. */
uint32_t sel_jam_follow_expected(const sel_jam_follower* f);

#endif
