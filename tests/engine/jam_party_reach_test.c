/* I1544b: Jam guest server over loopback (design 2026-12-05-i1543-jam-party.md sections 3, 8, 9). A guest with a name
 * cookie gets the page, joins on the first API call (jam_gid cookie), reads status, adds a song key that lands in the
 * queue with "Added by", and is refused for: a verb off the whitelist, a wrong token, a bare path, a disallowed source,
 * a forged guest cookie, the rate limit (2 adds per 10 s) and the waiting cap (3). */
#include <selecta/host.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jam/jam_http.h"
#include "net/net.h"

static int fails;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            fails++;                                    \
        }                                               \
    } while (0)

typedef struct host_ctx {
    sel_queue q;
    uint32_t from;
    unsigned changed;
    time_t now;
} host_ctx;

static sel_queue* h_queue(void* ctx, uint32_t* from) {
    host_ctx* h = (host_ctx*)ctx;

    *from = h->from;
    return &h->q;
}
static void h_changed(void* ctx) {
    ((host_ctx*)ctx)->changed++;
}
static int h_allowed(void* ctx, const char* src) {
    (void)ctx;
    return strcmp(src, "modland") == 0;
}
static int h_status(void* ctx, char* out, size_t cap) {
    (void)ctx;
    snprintf(out, cap, "{\"title\":\"Now\",\"artist\":\"Host\",\"position\":3,\"duration\":200}");
    return 0;
}
static time_t h_now(void* ctx) {
    return ((host_ctx*)ctx)->now;
}

/* Sends one GET, lets the server answer, reads until the server closes. */
static int fetch(sel_jam_http* s, const char* target, const char* cookie, char* out, size_t cap) {
    char req[1024];
    int h = sel_net_open("127.0.0.1", s->port, 2000u), n;
    size_t used = 0;

    snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: x\r\n%s%s%s\r\n", target, cookie ? "Cookie: " : "",
             cookie ? cookie : "", cookie ? "\r\n" : "");
    if (h < 0 || sel_net_send(h, req, strlen(req), 2000u) != 0) return -1;
    if (sel_jam_http_poll(s, 2000u) != 1) {
        sel_net_close(h);
        return -1;
    }
    while (used + 1 < cap && (n = sel_net_recv(h, out + used, cap - 1 - used, 2000u)) > 0) used += (size_t)n;
    out[used] = '\0';
    sel_net_close(h);
    return (int)used;
}

int main(void) {
    static sel_jam j;
    static sel_jam_http s;
    static host_ctx hc;
    static const sel_jam_http_ops ops = {h_queue, h_changed, h_allowed, h_status, NULL, NULL, NULL, h_now};
    char base[128], url[512], resp[8192], cookie[256], gid[128];
    const char* p;
    uint32_t id;

    CHECK(sel_queue_init(&hc.q, sel_host_default(), 64, 4096));
    CHECK(sel_queue_insert(&hc.q, SEL_QUEUE_NONE, "modland:now.mod", &id));
    hc.from = 1; /* index 0 plays */
    hc.now = 1000;
    CHECK(sel_jam_start(&j) == 0);
    CHECK(sel_jam_http_open(&s, &j, &ops, &hc) == 0);
    snprintf(base, sizeof base, "/j/%s", j.token);

    /* Page at the join URL. */
    CHECK(fetch(&s, base, NULL, resp, sizeof resp) > 0 && strstr(resp, "200 OK") && strstr(resp, "text/html"));

    /* Wrong token (one byte changed): 404, also for the API. */
    snprintf(url, sizeof url, "%s/api/status", base);
    url[3] = url[3] == 'a' ? 'b' : 'a';
    CHECK(fetch(&s, url, NULL, resp, sizeof resp) > 0 && strstr(resp, "404 Not Found"));

    /* First API call with a name: status answers and the guest joins (jam_gid cookie). */
    snprintf(url, sizeof url, "%s/api/status", base);
    CHECK(fetch(&s, url, "jam_name=Anna%20B", resp, sizeof resp) > 0 && strstr(resp, "\"title\":\"Now\""));
    p = strstr(resp, "Set-Cookie: jam_gid=");
    CHECK(p != NULL);
    if (p == NULL) return 1;
    sscanf(p + 12, "%127[^;]", gid);
    snprintf(cookie, sizeof cookie, "jam_name=Anna%%20B; %s", gid);
    CHECK(j.guest_count == 1 && strcmp(j.guests[0].name, "Anna B") == 0);

    /* Off the whitelist: refused, nothing forwarded. */
    snprintf(url, sizeof url, "%s/api/play?key=modland:x.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "404") && strstr(resp, "\"error\":\"verb\""));
    snprintf(url, sizeof url, "%s/api/../api/add", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "404"));

    /* Keys: a bare path, a local source and ".." are refused; the queue is untouched. */
    snprintf(url, sizeof url, "%s/api/add?key=%%2Fetc%%2Fpasswd", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"key\""));
    snprintf(url, sizeof url, "%s/api/add?key=local:%%2FUsers%%2Fx.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"key\""));
    snprintf(url, sizeof url, "%s/api/add?key=modland:a%%2F..%%2Fb.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"key\""));
    CHECK(hc.q.count == 1 && hc.changed == 0);

    /* Forged guest cookie (right id, wrong secret) is not that guest: it joins as a new one, never adds as Anna. */
    CHECK(strlen(gid) > SEL_HTTP_TOKEN_LEN);
    {
        char forged[256];

        snprintf(forged, sizeof forged, "%s", gid);
        forged[strlen(forged) - 1] = forged[strlen(forged) - 1] == 'a' ? 'b' : 'a';
        snprintf(url, sizeof url, "%s/api/status", base);
        CHECK(fetch(&s, url, forged, resp, sizeof resp) > 0 && strstr(resp, "Set-Cookie") == NULL);
    }

    /* Add: lands in the queue with Added by. */
    snprintf(url, sizeof url, "%s/api/add?key=modland:pub%%2Fa1.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\r\n\r\n{}"));
    CHECK(hc.q.count == 2 && hc.changed == 1);
    snprintf(url, sizeof url, "%s/api/queue?since=0", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"title\":\"a1.mod\"") &&
          strstr(resp, "\"by\":\"Anna B\"") && strstr(resp, "now.mod") == NULL);
    snprintf(url, sizeof url, "%s/api/queue?since=%lu", base, (unsigned long)hc.q.version);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "{\"changed\":false}"));

    /* Duplicate waiting key. */
    snprintf(url, sizeof url, "%s/api/add?key=modland:pub%%2Fa1.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"queued\""));

    /* Rate: second add in the window passes, third answers limit. */
    snprintf(url, sizeof url, "%s/api/add?key=modland:pub%%2Fa2.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\r\n\r\n{}"));
    snprintf(url, sizeof url, "%s/api/add?key=modland:pub%%2Fa3.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"limit\""));

    /* After 10 s the third add passes; the fourth waiting song hits the cap of 3. */
    hc.now += SEL_JAM_HTTP_RATE_SECS;
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\r\n\r\n{}"));
    hc.now += SEL_JAM_HTTP_RATE_SECS;
    snprintf(url, sizeof url, "%s/api/add?key=modland:pub%%2Fa4.mod", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"limit\""));
    CHECK(hc.q.count == 4);

    /* No search hook here: unavailable, not a crash; a disallowed source is refused first. */
    snprintf(url, sizeof url, "%s/api/search?src=local&q=x", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"source\""));

    /* Kick: waiting songs go, the cookie answers kicked. */
    CHECK(sel_jam_http_kick(&s, j.guests[0].id) == 3);
    snprintf(url, sizeof url, "%s/api/status", base);
    CHECK(fetch(&s, url, cookie, resp, sizeof resp) > 0 && strstr(resp, "\"error\":\"kicked\""));

    sel_jam_http_close(&s);
    sel_jam_end(&j);
    sel_queue_free(&hc.q, sel_host_default());
    if (fails == 0) printf("jam_party_reach_ok\n");
    return fails != 0;
}
