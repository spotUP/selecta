/* Remote protocol over TCP (I1543a, shared with I1115; design thoughts/shared/designs/2026-12-05-i1543-jam-party.md sections 1,
 * 6, 8; architecture plan section 8). Newline commands from commands.def on a LAN socket, single threaded and polled from the
 * engine thread like cast_http and jam_http. Per connection:
 * - the first line must be `AUTH <token>`; anything else, or a wrong token, answers `ERR auth` and closes;
 * - `IDLE [event...]` parks the connection until the host reports one of those events (no names: any event), then answers
 *   one `changed <EVENT>` line per fired event and `OK`; any line sent while parked ends the IDLE with a bare `OK` first;
 * - every other line goes to the host's exec hook (the shared sel_ctl_exec_fwd dispatcher, no second parser): its result
 *   lines and `OK`, or `ERR <code> [detail]`.
 * Off by default: nothing listens until a host calls sel_remote_open. */
#ifndef SELECTA_SHARED_REMOTE_PROTO_H
#define SELECTA_SHARED_REMOTE_PROTO_H

#include <stddef.h>
#include <stdint.h>

/* Design section 8: cap connections and line length. The Amiga socket table has 8 slots in all (net.h), so fewer there. */
#if defined(__amigaos__) || defined(AMIGA)
#define SEL_REMOTE_CONN_MAX 3
#else
#define SEL_REMOTE_CONN_MAX 8
#endif
#define SEL_REMOTE_LINE_MAX 1024u  /* the dispatcher's decode pool is 1024 bytes too */
#define SEL_REMOTE_REPLY_MAX 16384u /* SEL_CTL_REPLY_MAX: COMMANDS is about 7 KB */
#define SEL_REMOTE_TOKEN_MAX 64u

/* One line in: fill reply (result lines joined by '\n'), set *rc 0 on success or non-zero with reply = `<code> [detail]`.
 * Same shape as the ARexx executor, so a host passes a wrapper around sel_ctl_exec_fwd. */
typedef int (*sel_remote_exec)(void* ctx, const char* line, char* reply, size_t cap, int* rc);

typedef struct sel_remote_conn {
    int h;          /* connection handle, -1 = free slot */
    int authed;
    int idle;       /* parked in IDLE */
    uint32_t want;  /* IDLE event mask (bit = sel_evt_id) */
    uint32_t fired; /* events seen since the IDLE began */
    int jam;        /* I1543b: sent JAM_FOLLOW, gets the `jam now` pushes */
    size_t len;
    char line[SEL_REMOTE_LINE_MAX + 1u];
} sel_remote_conn;

typedef struct sel_remote {
    int lh; /* listen handle, -1 when closed */
    unsigned port;
    char token[SEL_REMOTE_TOKEN_MAX + 1u];
    sel_remote_exec exec;
    void* ctx;
    sel_remote_conn conn[SEL_REMOTE_CONN_MAX];
    char reply[SEL_REMOTE_REPLY_MAX]; /* one shared buffer: lines run one at a time */
    unsigned refused;                 /* connections closed for a bad AUTH, a long line or a full table */
    int joined;                       /* I1543b: a follower sent JAM_FOLLOW since the pusher last pushed */
} sel_remote;

/* Listens on *port (0 = ephemeral; receives the bound port). `token` is the capability token (the jam/http token); `exec`
 * and `ctx` must outlive the server. 0, -1 for a token that is not SEL_HTTP_TOKEN_LEN long, or a negative SEL_NET_E_* code. */
int sel_remote_open(sel_remote* s, unsigned* port, const char* token, sel_remote_exec exec, void* ctx);
/* Accepts a waiting connection (up to timeout_ms), reads every connection without waiting, runs each complete line and
 * answers IDLE connections whose events fired. Call on the thread that owns the engine. Returns the lines run. */
int sel_remote_poll(sel_remote* s, unsigned timeout_ms);
/* Report an engine event (sel_evt_id) from the host's event sink, every sink: the dispatcher's forward sink and the
 * shell's own pump. Only marks parked connections; the answer goes out on the next sel_remote_poll. */
void sel_remote_notify(sel_remote* s, uint32_t evt_id);
/* I1543b: sends one unsolicited line (`jam now ...`) to every connection that sent `JAM_FOLLOW` (other remote clients never
 * see it), parked in IDLE or not; the follower tells it from a reply by its first word. `PING` answers `pong <host clock
 * ms>` for the follower's clock offset; `JAM_FOLLOW` marks the connection and sets `joined` so the host pushes at once. */
void sel_remote_push(sel_remote* s, const char* line);
void sel_remote_close(sel_remote* s);

#endif /* SELECTA_SHARED_REMOTE_PROTO_H */
