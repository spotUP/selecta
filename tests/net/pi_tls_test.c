/* I1530e (plan 2026-11-25-pi-offload.md B-T4): the https route through the Raspberry Pi helper. Off, on with a healthy
 * helper, on with a down helper (the direct path is the fallback) and a non-https URL, through both the probing call
 * and the stored setting sel_http_request uses. */
#include "net/pi_helper.h"

#include <stdio.h>
#include <string.h>

static int g_fail;
static int g_probe_ok;

#define CHECK(c)                                            \
    do {                                                    \
        if (!(c)) {                                         \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); \
            g_fail++;                                       \
        }                                                   \
    } while (0)

static int fake_probe(const char* addr, unsigned port) {
    (void)addr;
    (void)port;
    return g_probe_ok;
}

int main(void) {
    static const char https[] = "https://aminet.net/INDEX";
    static const char via[] = "http://10.0.0.5:8731/fetch?key=k1&url=https%3A%2F%2Faminet.net%2FINDEX";
    char u[256];

    /* Off: direct, no rewrite. */
    sel_pi_health_reset();
    g_probe_ok = 1;
    CHECK(sel_pi_tls_url(u, sizeof u, https, 0, "10.0.0.5", 0, "k1", fake_probe) == 0 && strcmp(u, https) == 0);
    sel_pi_tls_set(0, "10.0.0.5", 0, "k1", fake_probe);
    CHECK(!sel_pi_tls_usable());
    CHECK(sel_pi_tls_route(u, sizeof u, "GET", https) == 0 && strcmp(u, https) == 0);

    /* On and healthy: the /fetch route. */
    CHECK(sel_pi_tls_url(u, sizeof u, https, 1, "10.0.0.5", 0, "k1", fake_probe) == 1 && strcmp(u, via) == 0);
    CHECK(sel_pi_tls_url(u, sizeof u, "HTTPS://aminet.net/INDEX", 1, "10.0.0.5", 0, "k1", fake_probe) == 1);
    sel_pi_tls_set(1, "10.0.0.5", 0, "k1", fake_probe);
    CHECK(sel_pi_tls_usable());
    CHECK(sel_pi_tls_route(u, sizeof u, "GET", https) == 1 && strcmp(u, via) == 0);
    /* /fetch is GET only: HEAD and writes stay direct. */
    CHECK(sel_pi_tls_route(u, sizeof u, "HEAD", https) == 0 && strcmp(u, https) == 0);
    CHECK(sel_pi_tls_route(u, sizeof u, "POST", https) == 0 && strcmp(u, https) == 0);
    CHECK(sel_pi_tls_route(u, sizeof u, NULL, https) == 0 && strcmp(u, https) == 0);

    /* Non-https stays untouched even while the route is on. */
    CHECK(sel_pi_tls_route(u, sizeof u, "GET", "http://ftp.amigascne.org/x.mod") == 0 && strcmp(u, "http://ftp.amigascne.org/x.mod") == 0);
    CHECK(sel_pi_tls_url(u, sizeof u, "ftp://ftp.modland.com/a", 1, "10.0.0.5", 0, "k1", fake_probe) == 0 &&
          strcmp(u, "ftp://ftp.modland.com/a") == 0);
    /* A URL too long for the helper form falls back to direct; one too long for out leaves out empty. */
    CHECK(sel_pi_tls_route(u, 40, "GET", "https://a.b/c") == 0 && strcmp(u, "https://a.b/c") == 0);
    CHECK(sel_pi_tls_route(u, 8, "GET", https) == 0 && u[0] == '\0');

    /* On but the helper is down: the direct path. */
    sel_pi_health_reset();
    g_probe_ok = 0;
    CHECK(sel_pi_tls_url(u, sizeof u, https, 1, "10.0.0.6", 0, "k1", fake_probe) == 0 && strcmp(u, https) == 0);
    sel_pi_tls_set(1, "10.0.0.6", 0, "k1", fake_probe);
    CHECK(!sel_pi_tls_usable());
    CHECK(sel_pi_tls_route(u, sizeof u, "GET", https) == 0 && strcmp(u, https) == 0);
    /* A host name longer than 15 chars is stored whole (the old 16-byte slot dropped it and stayed direct). */
    g_probe_ok = 1;
    sel_pi_tls_set(1, "raspberrypi.local", 0, "k1", fake_probe);
    CHECK(sel_pi_tls_usable());
    CHECK(sel_pi_tls_route(u, sizeof u, "GET", https) == 1 &&
          strncmp(u, "http://raspberrypi.local:8731/fetch?", 36) == 0);
    g_probe_ok = 0;
    /* No address: the direct path, no probe. */
    sel_pi_tls_set(1, "", 0, "k1", fake_probe);
    CHECK(!sel_pi_tls_usable());

    if (g_fail == 0) {
        printf("pi_tls_test: ok\n");
    }
    return g_fail == 0 ? 0 : 1;
}
