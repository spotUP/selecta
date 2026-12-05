/* Remote protocol over TCP (I1543a): see remote_proto.h. C89, no threads, no allocation. */
#include "remote_proto.h"

#include <selecta/protocol.h>
#include <stdio.h>
#include <string.h>

#include "net/http_token.h"
#include "net/net.h"

#define SEND_MS 1000u /* a client that stops reading holds the engine thread at most this long per answer */

typedef char sel_remote_evt_mask_fits[SEL_EVT_COUNT <= 32 ? 1 : -1];

static void say(sel_remote_conn* c, const char* text) {
    (void)sel_net_send(c->h, text, strlen(text), SEND_MS);
}

static void drop(sel_remote_conn* c) {
    sel_net_close(c->h);
    memset(c, 0, sizeof *c);
    c->h = -1;
}

static void refuse(sel_remote* s, sel_remote_conn* c, const char* why) {
    say(c, why);
    drop(c);
    s->refused++;
}

/* IDLE [event...]: 0 parked, -1 answered with an error. */
static int idle_begin(sel_remote* s, sel_remote_conn* c, const char* args) {
    uint32_t want = 0, id;
    char name[64];
    size_t n;

    for (;;) {
        while (*args == ' ') {
            args++;
        }
        if (*args == '\0') {
            break;
        }
        for (n = 0; args[n] != '\0' && args[n] != ' '; n++) {
        }
        memcpy(name, args, n < sizeof name ? n : sizeof name - 1u);
        name[n < sizeof name ? n : sizeof name - 1u] = '\0';
        if (n >= sizeof name || !sel_evt_by_name(name, &id)) {
            snprintf(s->reply, sizeof s->reply, "ERR unknown_event %s\n", name);
            say(c, s->reply);
            return -1;
        }
        want |= (uint32_t)1u << id;
        args += n;
    }
    c->want = want != 0 ? want : 0xFFFFFFFFu;
    c->fired = 0;
    c->idle = 1;
    return 0;
}

static void idle_answer(sel_remote* s, sel_remote_conn* c) {
    uint32_t i;
    size_t len = 0;

    for (i = 0; i < SEL_EVT_COUNT; i++) {
        if (c->fired & ((uint32_t)1u << i)) {
            len += (size_t)snprintf(s->reply + len, sizeof s->reply - len, "changed %s\n", sel_evt_name(i));
        }
    }
    snprintf(s->reply + len, sizeof s->reply - len, "OK\n");
    say(c, s->reply);
    c->idle = 0;
    c->want = c->fired = 0;
}

static void run_line(sel_remote* s, sel_remote_conn* c, const char* line) {
    int rc = 0;

    if (c->idle) { /* a line while parked ends the IDLE (MPD noidle), then runs */
        c->fired = 0;
        idle_answer(s, c);
    }
    if (!c->authed) {
        if (strncmp(line, "AUTH ", 5) == 0 && sel_http_token_equal(line + 5, s->token)) {
            c->authed = 1;
            say(c, "OK\n");
        } else {
            refuse(s, c, "ERR auth\n");
        }
        return;
    }
    if (strncmp(line, "AUTH ", 5) == 0) {
        say(c, "OK\n");
        return;
    }
    if (strcmp(line, "PING") == 0) { /* I1543b: the host clock for the follower's offset (NTP-style) */
        snprintf(s->reply, sizeof s->reply, "pong %lu\nOK\n", sel_net_now_ms());
        say(c, s->reply);
        return;
    }
    if (strcmp(line, "JAM_FOLLOW") == 0) { /* I1543b: this connection follows the jam; push the current song at once */
        c->jam = 1;
        s->joined = 1;
        say(c, "OK\n");
        return;
    }
    if (strcmp(line, "IDLE") == 0 || strncmp(line, "IDLE ", 5) == 0) {
        (void)idle_begin(s, c, line + 4);
        return;
    }
    s->reply[0] = '\0';
    s->exec(s->ctx, line, s->reply, sizeof s->reply - 4u, &rc);
    if (rc != 0) {
        say(c, "ERR ");
        say(c, s->reply);
        say(c, "\n");
        return;
    }
    if (s->reply[0] != '\0') {
        say(c, s->reply);
        say(c, "\n");
    }
    say(c, "OK\n");
}

/* Reads what is waiting and runs each complete line. Returns the lines run. */
static int pump_conn(sel_remote* s, sel_remote_conn* c) {
    char buf[256];
    int n = 0, i, ran = 0;

    while (c->h >= 0 && (n = sel_net_recv(c->h, buf, sizeof buf, 0)) > 0) {
        for (i = 0; i < n && c->h >= 0; i++) {
            if (buf[i] == '\r') {
                continue;
            }
            if (buf[i] != '\n') {
                if (c->len >= SEL_REMOTE_LINE_MAX) {
                    refuse(s, c, "ERR line_too_long\n");
                    return ran;
                }
                c->line[c->len++] = buf[i];
                continue;
            }
            c->line[c->len] = '\0';
            c->len = 0;
            if (c->line[0] != '\0') {
                run_line(s, c, c->line);
                ran++;
            }
        }
    }
    if (c->h >= 0 && n != SEL_NET_E_TIMEOUT) {
        drop(c); /* peer closed or the socket failed */
    }
    return ran;
}

int sel_remote_open(sel_remote* s, unsigned* port, const char* token, sel_remote_exec exec, void* ctx) {
    unsigned i;
    int lh;

    memset(s, 0, sizeof *s);
    s->lh = -1;
    for (i = 0; i < SEL_REMOTE_CONN_MAX; i++) {
        s->conn[i].h = -1;
    }
    if (token == NULL || strlen(token) != SEL_HTTP_TOKEN_LEN || exec == NULL) { /* the shared jam/http token */
        return -1;
    }
    /* shortcut: binds every interface like cast_http and jam_http (a home LAN behind NAT, the token gates each line); add a
     * peer-address check in net.c when a host can sit on a public address (design 11.1 is LAN only). */
    lh = sel_net_listen(port);
    if (lh < 0) {
        return lh;
    }
    s->lh = lh;
    s->port = *port;
    strcpy(s->token, token);
    s->exec = exec;
    s->ctx = ctx;
    return 0;
}

int sel_remote_poll(sel_remote* s, unsigned timeout_ms) {
    unsigned i;
    int h, ran = 0;

    if (s->lh < 0) {
        return 0;
    }
    h = sel_net_accept(s->lh, timeout_ms);
    if (h >= 0) {
        for (i = 0; i < SEL_REMOTE_CONN_MAX && s->conn[i].h >= 0; i++) {
        }
        if (i == SEL_REMOTE_CONN_MAX) {
            sel_remote_conn busy;
            memset(&busy, 0, sizeof busy);
            busy.h = h;
            refuse(s, &busy, "ERR busy\n");
        } else {
            s->conn[i].h = h;
        }
    }
    for (i = 0; i < SEL_REMOTE_CONN_MAX; i++) {
        if (s->conn[i].h >= 0) {
            ran += pump_conn(s, &s->conn[i]);
        }
    }
    for (i = 0; i < SEL_REMOTE_CONN_MAX; i++) { /* after the lines: their own events wake parked peers this turn */
        if (s->conn[i].h >= 0 && s->conn[i].idle && s->conn[i].fired != 0) {
            idle_answer(s, &s->conn[i]);
        }
    }
    return ran;
}

void sel_remote_notify(sel_remote* s, uint32_t evt_id) {
    unsigned i;

    if (evt_id >= SEL_EVT_COUNT) {
        return;
    }
    for (i = 0; i < SEL_REMOTE_CONN_MAX; i++) {
        if (s->conn[i].h >= 0 && s->conn[i].idle && (s->conn[i].want & ((uint32_t)1u << evt_id))) {
            s->conn[i].fired |= (uint32_t)1u << evt_id;
        }
    }
}

void sel_remote_push(sel_remote* s, const char* line) {
    unsigned i;

    for (i = 0; i < SEL_REMOTE_CONN_MAX; i++) {
        if (s->conn[i].h >= 0 && s->conn[i].authed && s->conn[i].jam) {
            say(&s->conn[i], line);
            say(&s->conn[i], "\n");
        }
    }
}

void sel_remote_close(sel_remote* s) {
    unsigned i;

    for (i = 0; i < SEL_REMOTE_CONN_MAX; i++) {
        if (s->conn[i].h >= 0) {
            drop(&s->conn[i]);
        }
    }
    if (s->lh >= 0) {
        sel_net_close(s->lh);
        s->lh = -1;
    }
}
