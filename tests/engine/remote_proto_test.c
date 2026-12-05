/* I1543a: the remote protocol over loopback (plugins/shared/remote/remote_proto.c, design 2026-12-05-i1543-jam-party.md
 * sections 6, 8). A real engine behind the shared line dispatcher (apps/common/ctlexec.c): a first line that is not AUTH and a
 * wrong token both answer "ERR auth" and close; AUTH with the token answers OK; STATUS is answered; IDLE QUEUE_CHANGED stays
 * parked until another connection adds a song, then answers "changed QUEUE_CHANGED"; an unknown event name and an over-long
 * line are refused. Single threaded like the host: the test polls the server between client sends and reads. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/machine.h>
#include <selecta/protocol.h>
#include <selecta/registry.h>
#include <selecta/tags.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ctlexec.h"
#include "db/db.h"
#include "net/net.h"
#include "remote/remote_proto.h"

#define TOKEN "0123456789abcdef0123456789abcdef"

static int g_fail;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static sel_engine* g_e;
static sel_remote g_s;

static void fwd(void* ctx, const sel_message* m) {
    (void)ctx;
    sel_remote_notify(&g_s, m->id);
}

static int exec(void* ctx, const char* line, char* reply, size_t cap, int* rc) {
    (void)ctx;
    return sel_ctl_exec_fwd(g_e, line, reply, cap, rc, fwd, NULL);
}

/* Polls the server and reads the client until the answer ends ("OK" or "ERR ..." line), the peer closes, or ~2 s pass. */
static void answer(int c, char* out, size_t cap) {
    size_t len = 0;
    int i, n;

    out[0] = '\0';
    for (i = 0; i < 200; i++) {
        sel_remote_poll(&g_s, 5u);
        n = sel_net_recv(c, out + len, cap - 1u - len, 5u);
        if (n > 0) {
            len += (size_t)n;
            out[len] = '\0';
        } else if (n != SEL_NET_E_TIMEOUT) {
            return;
        }
        /* the server sends an ERR line in pieces ("ERR ", reason, "\n"): stop only on a whole last line */
        if (len > 0u && out[len - 1u] == '\n' &&
            (strstr(out, "ERR ") != NULL || (len >= 3u && strcmp(out + len - 3u, "OK\n") == 0))) {
            return;
        }
    }
}

static int ask(int c, const char* line, char* out, size_t cap) {
    if (sel_net_send(c, line, strlen(line), 1000u) != 0) {
        return -1;
    }
    answer(c, out, cap);
    return 0;
}

static int client(void) {
    int c = sel_net_open("127.0.0.1", g_s.port, 1000u);
    sel_remote_poll(&g_s, 50u); /* accept it */
    return c;
}

static int closed(int c) {
    char b[8];
    int n, i;
    for (i = 0; i < 50; i++) {
        sel_remote_poll(&g_s, 5u);
        n = sel_net_recv(c, b, sizeof b, 5u);
        if (n != SEL_NET_E_TIMEOUT) {
            return n < 0;
        }
    }
    return 0;
}

int main(void) {
    const sel_host* host = sel_host_default();
    char dir[] = "/tmp/selecta_remote_XXXXXX";
    char db[256], out[SEL_REMOTE_REPLY_MAX], big[SEL_REMOTE_LINE_MAX + 3u];
    sel_engine_config cfg;
    sel_library* lib;
    sel_tag machine[2];
    unsigned port = 0;
    int a, b, c;

    if (mkdtemp(dir) == NULL) return 2;
    snprintf(db, sizeof db, "%s/lib.db", dir);
    CHECK(sel_registry_init(host) > 0);
    lib = sel_library_open(host, sel_machine_probe(host), 0, db);
    CHECK(lib != NULL);
    machine[0].tag = SEL_MACHINE_FAST_RAM;
    machine[0].value = 64u * 1024u * 1024u;
    machine[1].tag = SEL_TAG_END;
    machine[1].value = 0;
    memset(&cfg, 0, sizeof cfg);
    cfg.library = lib;
    cfg.machine = machine;
    cfg.registry_count = sel_registry_count;
    cfg.registry_get = sel_registry_get;
    g_e = sel_engine_create(host, &cfg);
    CHECK(g_e != NULL);
    if (g_e == NULL) return 1;

    CHECK(sel_remote_open(&g_s, &port, "", exec, NULL) == -1); /* no token, no server */
    CHECK(sel_remote_open(&g_s, &port, TOKEN, exec, NULL) == 0);
    CHECK(port != 0 && g_s.port == port);

    /* A first line that is not AUTH, then a wrong token (red proof: the right token with its last byte changed). */
    a = client();
    CHECK(a >= 0 && ask(a, "STATUS\n", out, sizeof out) == 0 && strcmp(out, "ERR auth\n") == 0);
    CHECK(closed(a));
    sel_net_close(a);
    a = client();
    CHECK(a >= 0 && ask(a, "AUTH 0123456789abcdef0123456789abcdee\n", out, sizeof out) == 0 && strcmp(out, "ERR auth\n") == 0);
    CHECK(closed(a));
    sel_net_close(a);
    a = client();
    CHECK(a >= 0 && ask(a, "AUTH " TOKEN "0\n", out, sizeof out) == 0 && strcmp(out, "ERR auth\n") == 0); /* longer */
    sel_net_close(a);
    CHECK(g_s.refused == 3u);

    /* AUTH ok, a command answered through the shared dispatcher, an unknown verb and an unknown IDLE event refused. */
    a = client();
    CHECK(a >= 0 && ask(a, "AUTH " TOKEN "\r\n", out, sizeof out) == 0 && strcmp(out, "OK\n") == 0);
    CHECK(ask(a, "STATUS\n", out, sizeof out) == 0 && strstr(out, "state=") != NULL && strstr(out, "\nOK\n") != NULL);
    CHECK(ask(a, "NO_SUCH_VERB\n", out, sizeof out) == 0 && strncmp(out, "ERR ", 4) == 0);
    CHECK(ask(a, "IDLE NO_SUCH_EVENT\n", out, sizeof out) == 0 && strcmp(out, "ERR unknown_event NO_SUCH_EVENT\n") == 0);

    /* IDLE QUEUE_CHANGED parks; a QUEUE_ADD from a second connection wakes it. */
    CHECK(sel_net_send(a, "IDLE QUEUE_CHANGED\n", 19u, 1000u) == 0);
    answer(a, out, sizeof out);
    CHECK(out[0] == '\0'); /* still parked */
    b = client();
    CHECK(b >= 0 && ask(b, "AUTH " TOKEN "\n", out, sizeof out) == 0 && strcmp(out, "OK\n") == 0);
    CHECK(ask(b, "QUEUE_ADD \"/nowhere/remote/test.mod\"\n", out, sizeof out) == 0 && strcmp(out, "OK\n") == 0);
    answer(a, out, sizeof out);
    CHECK(strcmp(out, "changed QUEUE_CHANGED\nOK\n") == 0);
    CHECK(sel_engine_state(g_e)->queue_count == 1u);

    /* A line sent while parked ends the IDLE with a bare OK, then runs. */
    CHECK(sel_net_send(a, "IDLE PREFS_CHANGED\n", 19u, 1000u) == 0);
    answer(a, out, sizeof out);
    CHECK(out[0] == '\0');
    CHECK(ask(a, "AUTH " TOKEN "\n", out, sizeof out) == 0);
    if (strcmp(out, "OK\n") == 0) { /* the two answers may arrive in one read or two */
        answer(a, out + 3, sizeof out - 3u);
    }
    CHECK(strcmp(out, "OK\nOK\n") == 0);

    /* Over-long line (one byte past the cap, then the newline, so no unread byte turns the close into a reset): refused
     * and closed. */
    memset(big, 'A', SEL_REMOTE_LINE_MAX + 1u);
    big[SEL_REMOTE_LINE_MAX + 1u] = '\n';
    big[SEL_REMOTE_LINE_MAX + 2u] = '\0';
    c = client();
    CHECK(c >= 0 && ask(c, "AUTH " TOKEN "\n", out, sizeof out) == 0);
    CHECK(ask(c, big, out, sizeof out) == 0 && strcmp(out, "ERR line_too_long\n") == 0);
    CHECK(closed(c));
    sel_net_close(c);

    sel_net_close(a);
    sel_net_close(b);
    sel_remote_close(&g_s);
    sel_engine_destroy(g_e);
    sel_library_close(lib);
    if (g_fail == 0) {
        printf("remote_proto_ok\n");
    }
    return g_fail != 0;
}
