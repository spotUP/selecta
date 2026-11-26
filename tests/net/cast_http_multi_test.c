/* I1390d2: cast_http entries mode over loopback: playlist and segment by name, unknown name and path traversal 404,
 * wrong token 404, HEAD, a byte range on a segment, query ignored, one request per connection. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cast/cast_http.h"
#include "hls/hls_live.h"
#include "net/net.h"

static int fails;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            fails++;                                    \
        }                                               \
    } while (0)

/* Sends one request, lets the server answer it, reads until the server closes. */
static int fetch(sel_cast_http* s, const char* req, char* out, size_t cap) {
    int h = sel_net_open("127.0.0.1", s->port, 2000u), n;
    size_t used = 0;

    if (h < 0 || sel_net_send(h, req, strlen(req), 2000u) != 0) {
        return -1;
    }
    if (sel_cast_http_poll(s, 2000u) != 1) {
        sel_net_close(h);
        return -1;
    }
    while (used + 1 < cap && (n = sel_net_recv(h, out + used, cap - 1 - used, 2000u)) > 0) {
        used += (size_t)n;
    }
    out[used] = '\0';
    sel_net_close(h);
    return (int)used;
}

int main(void) {
    sel_cast_http s;
    sel_hls_live h;
    char req[256], resp[2048];
    static const char seg[] = "0123456789";

    sel_hls_live_init(&h, 0, -1);
    sel_hls_live_set_init(&h, "INIT", 4);
    sel_hls_live_add(&h, seg, 10, 1.0);
    CHECK(sel_cast_http_open_entries(&s, sel_hls_live_get, &h) == 0);

    snprintf(req, sizeof req, "GET /%s/live.m3u8?_HLS_msn=3 HTTP/1.1\r\nHost: x\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strncmp(resp, "HTTP/1.1 200 OK", 15) == 0 &&
          strstr(resp, "Content-Type: application/vnd.apple.mpegurl") != NULL &&
          strstr(resp, "Connection: close") != NULL && strstr(resp, "\r\n\r\n#EXTM3U\n") != NULL &&
          strstr(resp, "s0.m4s") != NULL);

    snprintf(req, sizeof req, "GET /%s/s0.m4s HTTP/1.1\r\nRange: bytes=2-4\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strncmp(resp, "HTTP/1.1 206", 12) == 0 &&
          strstr(resp, "Content-Range: bytes 2-4/10") != NULL && strstr(resp, "\r\n\r\n234") != NULL);

    snprintf(req, sizeof req, "HEAD /%s/init.mp4 HTTP/1.1\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strstr(resp, "Content-Length: 4") != NULL &&
          strstr(resp, "INIT") == NULL);

    snprintf(req, sizeof req, "GET /%s/s9.m4s HTTP/1.1\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strncmp(resp, "HTTP/1.1 404", 12) == 0);
    snprintf(req, sizeof req, "GET /%s/../live.m3u8 HTTP/1.1\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strncmp(resp, "HTTP/1.1 404", 12) == 0);
    snprintf(req, sizeof req, "GET /%s/a/b HTTP/1.1\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strncmp(resp, "HTTP/1.1 404", 12) == 0);
    CHECK(fetch(&s, "GET /00000000000000000000000000000000/live.m3u8 HTTP/1.1\r\n\r\n", resp, sizeof resp) > 0 &&
          strncmp(resp, "HTTP/1.1 404", 12) == 0);
    snprintf(req, sizeof req, "GET /%s HTTP/1.1\r\n\r\n", s.token);
    CHECK(fetch(&s, req, resp, sizeof resp) > 0 && strncmp(resp, "HTTP/1.1 404", 12) == 0);

    sel_cast_http_close(&s);
    sel_hls_live_free(&h);
    if (fails == 0) {
        printf("cast_http_multi_ok\n");
    }
    return fails != 0;
}
