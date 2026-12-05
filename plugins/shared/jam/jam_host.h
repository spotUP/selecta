/* Jam party host glue (I1544d, design thoughts/shared/designs/2026-12-05-i1543-jam-party.md sections 3, 4, 7).
 * Shared by every UI: the shell calls sel_jam_host_turn once per turn on the engine thread. While the engine's jam
 * session is active the glue keeps the guest server (sel_jam_http) open, publishes the join URL to the engine
 * (sel_engine_jam_url) and answers one guest request per turn. The UIs only read the engine: jam state, URL, guests.
 * C89, no threads (the Amiga host runs it too). */
#ifndef SEL_JAM_HOST_H
#define SEL_JAM_HOST_H

#include "jam_follow.h"
#include "jam_http.h"

struct sel_engine;

typedef struct sel_jam_host {
    sel_jam_http http;
    struct sel_engine* engine;
    int open;                             /* 1 while the guest server listens */
    int failed;                           /* 1 when opening failed for this session: no retry every turn */
    char token[SEL_HTTP_TOKEN_LEN + 1];   /* session the server was opened for; a new token reopens it */
    /* I1543b Synced Jam: the follower link (remote protocol) beside the guest server, and this app as a follower. */
    sel_remote remote;
    int remote_open;      /* 1 open, -1 failed for this session */
    sel_remote_exec exec; /* the shell's dispatcher wrapper; NULL: no follower link */
    void* exec_ctx;
    uint32_t qversion;    /* queue version last reported to parked followers */
    sel_jam_pusher pusher;
    sel_jam_follower follower;
    int following;
    char* own_queue;      /* the follower's own queue while it follows: "p\0p\0..." */
    uint32_t own_n;
} sel_jam_host;

void sel_jam_host_init(sel_jam_host* h, struct sel_engine* e);
/* I1543b: the line executor the follower link runs host commands through (SNAPSHOT_QUEUE ...). Without it no link opens. */
void sel_jam_host_set_exec(sel_jam_host* h, sel_remote_exec exec, void* ctx);
/* I1543b: the engine binding of the sync rule (ctx = the sel_engine). Exposed for tests. */
const sel_jam_ops* sel_jam_host_follow_ops(void);
/* Opens, reopens or closes the guest server to follow the engine's session, then answers at most one request. */
void sel_jam_host_turn(sel_jam_host* h);
void sel_jam_host_close(sel_jam_host* h);
/* The hooks over the engine (ctx = the sel_engine). Exposed for the host test. */
const sel_jam_http_ops* sel_jam_host_ops(void);

/* QR code of `text` for the join panel (nayuki qrcodegen, third_party/qrcodegen, MIT). qr must hold
 * SEL_JAM_QR_BUFFER bytes. Returns the side in modules, 0 when the text does not fit. */
#define SEL_JAM_QR_BUFFER 3918 /* qrcodegen_BUFFER_LEN_MAX */
int sel_jam_qr(const char* text, unsigned char* qr);
/* 1 when module (x, y) is dark. */
int sel_jam_qr_dark(const unsigned char* qr, int x, int y);

#endif
