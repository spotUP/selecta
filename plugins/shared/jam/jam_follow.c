/* Synced Jam host pusher and follower (I1543b). See jam_follow.h. */
#include "jam_follow.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net/net.h"

#define STEP_MS 3000u /* each join step and each re-snapshot page gives up after this */

/* Join steps (f->step). SEL_JAM_STEP_FOLLOW (0) is joined; ST_SNAP also runs after a host queue change. */
enum { ST_CONNECT = 1, ST_AUTH, ST_PING, ST_JAM, ST_SNAP };

/* --- host --- */
void sel_jam_now_line(char* out, size_t cap, const char* key, uint32_t sub, uint32_t pos_ms, unsigned long at, int paused) {
    snprintf(out, cap, "jam now key=%s sub=%lu pos_ms=%lu at=%lu paused=%d", key, (unsigned long)sub,
             (unsigned long)pos_ms, at, paused ? 1 : 0);
}

void sel_jam_pusher_tick(sel_jam_pusher* p, sel_remote* s, const sel_jam_ops* ops, void* ctx) {
    char key[SEL_JAM_KEY_MAX], line[SEL_REMOTE_LINE_MAX];
    uint32_t sub = 0, pos = 0, expect;
    unsigned long now = sel_net_now_ms();
    int due, st, paused;

    key[0] = '\0';
    st = ops->now(ctx, key, sizeof key, &sub, &pos);
    if (!st) {
        key[0] = '\0';
        sub = pos = 0;
    }
    paused = st == 2;
    expect = p->paused ? p->pos : p->pos + (uint32_t)(now - p->at); /* a paused position stands still: no jump */
    due = s->joined || !p->have || strcmp(key, p->key) != 0 || sub != p->sub || paused != p->paused ||
          now - p->beat >= SEL_JAM_BEAT_MS ||
          (key[0] != '\0' && (pos > expect ? pos - expect : expect - pos) > SEL_JAM_JUMP_MS);
    strcpy(p->key, key);
    p->sub = sub;
    p->pos = pos;
    p->at = now;
    p->paused = paused;
    p->have = 1;
    if (!due) {
        return;
    }
    s->joined = 0;
    p->beat = now;
    sel_jam_now_line(line, sizeof line, key, sub, pos, now, paused);
    sel_remote_push(s, line);
}

/* --- follower --- */
static unsigned long local_ms(void) {
    return sel_net_now_ms();
}

uint32_t sel_jam_follow_expected(const sel_jam_follower* f) {
    long e;
    if (f->paused) {
        return f->pos;
    }
    e = (long)f->pos + ((long)local_ms() + f->offset - (long)f->at);
    return e > 0 ? (uint32_t)e : 0u;
}

int sel_jam_link_parse(const char* link, char* ip, size_t ip_cap, unsigned* port, char* token, size_t token_cap) {
    const char* colon;
    const char* slash;
    size_t n;

    if (strncmp(link, "selecta://jam/", 14) == 0) {
        link += 14;
    }
    colon = strrchr(link, ':');
    slash = strchr(link, '/');
    if (colon == NULL || slash == NULL || colon > slash || colon == link) {
        return -1;
    }
    n = (size_t)(colon - link);
    if (n >= ip_cap || strlen(slash + 1) >= token_cap || slash[1] == '\0') {
        return -1;
    }
    memcpy(ip, link, n);
    ip[n] = '\0';
    *port = (unsigned)strtoul(colon + 1, NULL, 10);
    strcpy(token, slash + 1);
    return *port != 0u && *port < 65536u ? 0 : -1;
}

/* Next complete line into f->line within timeout_ms: 1 line, 0 none yet, -1 the connection closed. */
static int read_line(sel_jam_follower* f, unsigned timeout_ms) {
    unsigned long until = local_ms() + timeout_ms;
    int n;

    for (;;) {
        while (f->rb_pos < f->rb_len) {
            char c = f->rb[f->rb_pos++];
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                f->line[f->len] = '\0';
                f->len = 0;
                return 1;
            }
            if (f->len < SEL_REMOTE_LINE_MAX) {
                f->line[f->len++] = c;
            }
        }
        f->rb_pos = f->rb_len = 0;
        n = sel_net_recv(f->h, f->rb, sizeof f->rb, timeout_ms == 0u ? 0u : (unsigned)(until - local_ms()));
        if (n > 0) {
            f->rb_len = (size_t)n;
            continue;
        }
        if (n == SEL_NET_E_TIMEOUT) {
            if (timeout_ms == 0u || local_ms() >= until) {
                return 0;
            }
            continue;
        }
        return -1;
    }
}

/* Never waits: a few bytes always fit the socket buffer; a full one means the host stopped reading (the step fails). */
static int say(sel_jam_follower* f, const char* text) {
    return sel_net_send(f->h, text, strlen(text), 0u) < 0 ? -1 : 0;
}

/* `jam now key=<k> sub=<n> pos_ms=<p> at=<t>`. The key may hold spaces, so the fields are read from the last " sub=". */
static void on_now(sel_jam_follower* f, const char* line) {
    const char* key = strstr(line, "key=");
    const char* tail = NULL;
    const char* p;
    unsigned long sub, pos, at;
    int paused = 0, was = f->paused, fields;
    size_t n;

    if (key == NULL) {
        return;
    }
    key += 4;
    for (p = key; (p = strstr(p, " sub=")) != NULL; p++) {
        tail = p;
    }
    fields = tail == NULL ? 0 : sscanf(tail, " sub=%lu pos_ms=%lu at=%lu paused=%d", &sub, &pos, &at, &paused);
    if (fields < 3) {
        return;
    }
    paused = fields == 4 && paused != 0;
    n = (size_t)(tail - key);
    if (n >= sizeof f->key) {
        return;
    }
    f->pos = (uint32_t)pos;
    f->at = at;
    f->paused = paused;
    f->have = 1;
    if (n == strlen(f->key) && strncmp(key, f->key, n) == 0 && (uint32_t)sub == f->sub) {
        if (paused != was && f->key[0] != '\0' && !f->unavailable) {
            f->ops->pause(f->ctx, paused); /* the drift check re-aligns after a resume */
        }
        return; /* same song: only the anchor moves; the drift check decides about a seek */
    }
    memcpy(f->key, key, n);
    f->key[n] = '\0';
    f->sub = (uint32_t)sub;
    f->unavailable = 0;
    if (f->key[0] == '\0') {
        f->ops->stop(f->ctx); /* host stopped */
    } else if (f->ops->open(f->ctx, f->key, f->sub) != 0) {
        f->unavailable = 1; /* "Not available here": silent until the next song, the Jam goes on */
        f->ops->stop(f->ctx);
    } else {
        f->ops->seek(f->ctx, sel_jam_follow_expected(f));
        if (paused) {
            f->ops->pause(f->ctx, 1);
        }
    }
    f->next_check = local_ms() + 1000u; /* let the open settle before the first drift check */
}

/* A line that is not a reply: a push or an IDLE wake. 1 handled. */
static int on_async(sel_jam_follower* f) {
    if (strncmp(f->line, "jam ", 4) == 0) {
        if (strncmp(f->line, "jam now ", 8) == 0) {
            on_now(f, f->line);
        }
        return 1;
    }
    if (strncmp(f->line, "changed ", 8) == 0) {
        f->changed = 1;
        return 1;
    }
    return 0;
}

typedef void (*row_fn)(sel_jam_follower* f, const char* row);

/* Sends `cmd`; reply() collects its answer over the next turns. 0 sent, -1 failed. */
static int ask(sel_jam_follower* f, const char* cmd, row_fn row) {
    f->row = row;
    f->deadline = local_ms() + STEP_MS;
    return say(f, cmd) != 0 || say(f, "\n") != 0 ? -1 : 0;
}

/* Reads what has arrived of the reply in flight without waiting: 1 OK, 0 not yet, -1 on ERR, past the step deadline or
 * a closed connection. Rows go to f->row, pushes are handled on the way. Never used while IDLE is parked (that would
 * end it with a bare OK). */
static int reply(sel_jam_follower* f) {
    int r;
    while ((r = read_line(f, 0u)) > 0) {
        if (on_async(f)) {
            continue;
        }
        if (strcmp(f->line, "OK") == 0) {
            return 1;
        }
        if (strncmp(f->line, "ERR", 3) == 0) {
            return -1;
        }
        if (f->row != NULL) {
            f->row(f, f->line);
        }
    }
    return r < 0 || local_ms() >= f->deadline ? -1 : 0;
}

static void pong_row(sel_jam_follower* f, const char* row) {
    unsigned long t;
    if (sscanf(row, "pong %lu", &t) == 1) {
        f->pong = t;
    }
}

/* "<id> <path>" rows; "version <v>" is skipped. */
static void snap_row(sel_jam_follower* f, const char* row) {
    const char* sp = strchr(row, ' ');
    size_t n;
    char* grown;

    if (strncmp(row, "version ", 8) == 0 || sp == NULL) {
        return;
    }
    f->snap_rows++;
    n = strlen(sp + 1) + 1u;
    if (f->snap_len + n > f->snap_cap) {
        size_t cap = (f->snap_cap + n) * 2u;
        grown = (char*)realloc(f->snap, cap);
        if (grown == NULL) {
            return; /* the mirror misses this row; the host queue is unchanged */
        }
        f->snap = grown;
        f->snap_cap = cap;
    }
    memcpy(f->snap + f->snap_len, sp + 1, n);
    f->snap_len += n;
    f->snap_n++;
}

static int snap_page(sel_jam_follower* f) {
    char cmd[48];
    f->snap_rows = 0;
    sprintf(cmd, "SNAPSHOT_QUEUE %lu %u", (unsigned long)f->snap_from, SEL_JAM_SNAP_PAGE);
    return ask(f, cmd, snap_row);
}

static int snap_start(sel_jam_follower* f) {
    f->snap_len = 0;
    f->snap_n = 0;
    f->snap_from = 0;
    f->step = ST_SNAP;
    return snap_page(f);
}

static int ping(sel_jam_follower* f) {
    f->pong = 0;
    f->ping_t0 = local_ms();
    return ask(f, "PING", pong_row);
}

/* One join step (or re-snapshot page) without waiting: 0 pending or advanced, -1 failed or timed out. */
static int join_step(sel_jam_follower* f) {
    char cmd[SEL_REMOTE_TOKEN_MAX + 8u];
    unsigned long t1;
    int r;

    switch (f->step) {
    case ST_CONNECT:
        r = sel_net_connected(f->h);
        if (r <= 0) {
            return r < 0 || local_ms() >= f->deadline ? -1 : 0;
        }
        sprintf(cmd, "AUTH %s", f->token);
        f->step = ST_AUTH;
        return ask(f, cmd, NULL);
    case ST_AUTH:
        if ((r = reply(f)) <= 0) {
            return r;
        }
        f->step = ST_PING;
        f->pings = 0;
        f->best = (unsigned long)-1;
        return ping(f);
    case ST_PING: /* NTP-style: keep the sample with the shortest round trip */
        if ((r = reply(f)) <= 0) {
            return r;
        }
        /* shortcut: the pong is read on the turn after it lands, so the round trip includes up to one turn; fine
         * against the 1.5 s drift window, read it in a tighter loop if sync ever needs better than one turn. */
        t1 = local_ms();
        if (t1 - f->ping_t0 < f->best) {
            f->best = t1 - f->ping_t0;
            f->offset = (long)f->pong - (long)(f->ping_t0 + f->best / 2u);
        }
        if (++f->pings < 3) {
            return ping(f);
        }
        f->step = ST_JAM;
        return ask(f, "JAM_FOLLOW", NULL);
    case ST_JAM:
        if ((r = reply(f)) <= 0) {
            return r;
        }
        f->ops->stop(f->ctx); /* the own song never plays on under the host's queue; `jam now` starts the right one */
        return snap_start(f);
    case ST_SNAP:
        if ((r = reply(f)) <= 0) {
            return r;
        }
        f->snap_from += f->snap_rows;
        if (f->snap_rows == SEL_JAM_SNAP_PAGE) {
            return snap_page(f);
        }
        f->ops->mirror(f->ctx, f->snap != NULL ? f->snap : "", f->snap_n);
        f->step = SEL_JAM_STEP_FOLLOW;
        return 0;
    default:
        return 0;
    }
}

static void follower_close(sel_jam_follower* f) {
    if (f->h >= 0) {
        sel_net_close(f->h);
    }
    f->h = -1;
    free(f->snap);
    f->snap = NULL;
    f->snap_len = f->snap_cap = 0;
}

int sel_jam_follow_join(sel_jam_follower* f, const char* link, const sel_jam_ops* ops, void* ctx) {
    char ip[64];
    const char* env = getenv("SELECTA_JAM_NO_RESEEK");
    unsigned port;

    memset(f, 0, sizeof *f);
    f->h = -1;
    f->ops = ops;
    f->ctx = ctx;
    f->no_reseek = env != NULL && env[0] == '1';
    if (link == NULL || sel_jam_link_parse(link, ip, sizeof ip, &port, f->token, sizeof f->token) != 0) {
        return -1;
    }
    sprintf(f->host, "%.40s:%u", ip, port);
    f->h = sel_net_open_nowait(ip, port); /* the link holds an address, so nothing resolves here */
    if (f->h < 0) {
        f->h = -1;
        return -1;
    }
    f->step = ST_CONNECT;
    f->deadline = local_ms() + STEP_MS;
    return 0;
}

int sel_jam_follow_turn(sel_jam_follower* f) {
    char key[SEL_JAM_KEY_MAX];
    uint32_t sub = 0, pos = 0, want;
    int r;

    if (f->h < 0) {
        return -1;
    }
    if (f->step != SEL_JAM_STEP_FOLLOW) {
        if (join_step(f) != 0) {
            follower_close(f);
            return -1;
        }
        if (f->step != SEL_JAM_STEP_FOLLOW) {
            return 0;
        }
    }
    while ((r = read_line(f, 0u)) > 0) {
        if (!on_async(f) && f->idle && strcmp(f->line, "OK") == 0) {
            f->idle = 0;
        }
    }
    if (r < 0) {
        follower_close(f);
        return -1;
    }
    if (!f->idle && f->changed) {
        f->changed = 0;
        if (snap_start(f) != 0) {
            follower_close(f);
            return -1;
        }
        return 0;
    }
    if (!f->idle) {
        f->changed = 0;
        if (say(f, "IDLE QUEUE_CHANGED\n") != 0) {
            follower_close(f);
            return -1;
        }
        f->idle = 1;
    }
    if (!f->have || f->key[0] == '\0' || f->unavailable || f->no_reseek || local_ms() < f->next_check) {
        return 0;
    }
    f->next_check = local_ms() + 1000u; /* at most one re-seek a second */
    key[0] = '\0';
    if (!f->ops->now(f->ctx, key, sizeof key, &sub, &pos) || strcmp(key, f->key) != 0) {
        return 0; /* still opening */
    }
    want = sel_jam_follow_expected(f);
    if ((pos > want ? pos - want : want - pos) > SEL_JAM_DRIFT_MS) {
        f->ops->seek(f->ctx, want);
        f->reseeks++;
    }
    return 0;
}

void sel_jam_follow_leave(sel_jam_follower* f) {
    if (f->h >= 0 && f->ops != NULL) {
        f->ops->stop(f->ctx);
    }
    follower_close(f);
}
