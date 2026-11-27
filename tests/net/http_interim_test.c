/* SYNC-AGAIN-D4F7: the HTTP client skips a 1xx interim head (103 Early Hints, as thecatrave.com sends) and reads the
 * final one; a 503 with Retry-After is retried (uhc.megaburken.net mod_qos). A forked child serves canned replies on
 * a loopback port, one per connection. */
#include "net/backoff.h"
#include "net/http.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int g_fail;

#define CHECK(c)                                            \
    do {                                                    \
        if (!(c)) {                                         \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); \
            g_fail++;                                       \
        }                                                   \
    } while (0)

static const char* const replies[] = {
    ("HTTP/1.1 103 Early Hints\r\nLink: </a.css>; rel=preload\r\n\r\n"
     "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok"),
    "HTTP/1.1 503 Service Unavailable\r\nRetry-After: 1\r\nContent-Length: 4\r\nConnection: close\r\n\r\nbusy",
    "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok",
};

typedef struct buf {
    char d[64];
    size_t n;
} buf;

static int sink(void* ctx, const void* data, size_t len) {
    buf* b = ctx;

    if (b->n + len >= sizeof b->d) {
        return 0;
    }
    memcpy(b->d + b->n, data, len);
    b->n += len;
    return 1;
}

static void rewind_buf(void* ctx) {
    ((buf*)ctx)->n = 0;
}

int main(void) {
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    char url[64], req[2048];
    sel_http_req rq;
    sel_http_res res;
    buf b;
    pid_t kid;
    size_t i;

    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (srv < 0 || bind(srv, (struct sockaddr*)&a, sizeof a) != 0 || listen(srv, 4) != 0 ||
        getsockname(srv, (struct sockaddr*)&a, &al) != 0) {
        fprintf(stderr, "FAIL: no loopback socket\n");
        return 1;
    }
    kid = fork();
    if (kid == 0) {
        for (i = 0; i < sizeof replies / sizeof replies[0]; i++) {
            int c = accept(srv, NULL, NULL);

            if (c < 0) {
                _exit(1);
            }
            (void)recv(c, req, sizeof req, 0);
            (void)send(c, replies[i], strlen(replies[i]), 0);
            close(c);
        }
        _exit(0);
    }
    close(srv);
    snprintf(url, sizeof url, "http://127.0.0.1:%u/x", (unsigned)ntohs(a.sin_port));
    memset(&rq, 0, sizeof rq);
    rq.url = url;

    /* 103 then 200 on one connection: the final status and its body. */
    memset(&b, 0, sizeof b);
    CHECK(sel_http_request(&rq, sink, &b, &res) == SEL_HTTP_OK);
    CHECK(res.status == 200);
    CHECK(b.n == 2 && memcmp(b.d, "ok", 2) == 0);

    /* 503 Retry-After: 1, then 200: one retry, the refused body dropped. */
    memset(&b, 0, sizeof b);
    CHECK(sel_http_request_retry(&rq, sink, &b, &res, 3u, rewind_buf, NULL) == SEL_HTTP_OK);
    CHECK(res.status == 200);
    CHECK(b.n == 2 && memcmp(b.d, "ok", 2) == 0);

    kill(kid, SIGTERM);
    waitpid(kid, NULL, 0);
    if (g_fail == 0) {
        printf("http_interim_ok\n");
    }
    return g_fail != 0;
}
