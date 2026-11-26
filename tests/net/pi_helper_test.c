/* I1530c: the Raspberry Pi helper Find reply parser, the feature list and the session health cache. */
#include "net/pi_helper.h"
#include "net/net.h"

#include <stdio.h>
#include <string.h>

static int g_fail;

#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static int parse(const char* s, sel_pi_info* out) {
    return sel_pi_parse_reply(s, strlen(s), out);
}

static int g_probes;
static int g_probe_ok = 1;

static int fake_probe(const char* addr, unsigned port) {
    (void)addr;
    (void)port;
    g_probes++;
    return g_probe_ok;
}

int main(void) {
    sel_pi_info i;
    memset(&i, 0, sizeof i);
    snprintf(i.addr, sizeof i.addr, "%s", "10.0.0.9");
    CHECK(parse("SELECTA-PI attic 0.1 8731 decode,covers\n", &i));
    CHECK(strcmp(i.name, "attic") == 0 && strcmp(i.version, "0.1") == 0 && i.port == 8731u);
    CHECK(strcmp(i.features, "decode,covers") == 0 && strcmp(i.addr, "10.0.0.9") == 0);
    CHECK(sel_pi_has_feature(i.features, "covers") && sel_pi_has_feature(i.features, "decode"));
    CHECK(!sel_pi_has_feature(i.features, "cover") && !sel_pi_has_feature(i.features, "") && !sel_pi_has_feature(NULL, "decode"));

    CHECK(parse("SELECTA-PI attic 0.1 9000", &i) && i.port == 9000u && i.features[0] == '\0');
    CHECK(!parse("SELECTA-PX attic 0.1 8731 decode", &i));
    CHECK(!parse("SELECTA-PI? ", &i));
    CHECK(!parse("SELECTA-PI attic 0.1 0 decode", &i));
    CHECK(!parse("SELECTA-PI attic 0.1 70000 decode", &i));
    CHECK(!parse("SELECTA-PI attic 0.1 87a1 decode", &i));
    CHECK(!parse("SELECTA-PI attic 0.1", &i));
    CHECK(!parse("SELECTA-PI ", &i));
    CHECK(!sel_pi_parse_reply("SELECTA-PI attic 0.1 8731", 20, &i)); /* cut inside the version */
    CHECK(i.port == 9000u); /* a bad reply leaves out as it was */

    CHECK(sel_net_udp_broadcast_send(-1, SEL_PI_DISCOVERY_PORT, "x", 1) != 0); /* a closed handle never sends */
    {
        int h = sel_net_udp_open(); /* Find sends to 255.255.255.255 plus each interface's directed broadcast */
        CHECK(h >= 0 && sel_net_udp_broadcast(h) == 0);
        if (h >= 0) {
            (void)sel_net_udp_broadcast_send(h, SEL_PI_DISCOVERY_PORT, "SELECTA-PI?", 11); /* no LAN on CI: rc not checked */
            sel_net_close(h);
        }
    }

    sel_pi_health_reset();
    CHECK(sel_pi_available("10.0.0.9", 0, fake_probe) == 1 && g_probes == 1);
    CHECK(sel_pi_available("10.0.0.9", 8731u, fake_probe) == 1 && g_probes == 1); /* port 0 is 8731: cached */
    g_probe_ok = 0;
    CHECK(sel_pi_available("10.0.0.8", 8731u, fake_probe) == 0 && g_probes == 2);
    CHECK(sel_pi_available("10.0.0.8", 8731u, fake_probe) == 0 && g_probes == 2); /* down costs one probe */
    CHECK(sel_pi_available("10.0.0.9", 9000u, fake_probe) == 0 && g_probes == 3);
    CHECK(sel_pi_available("", 8731u, fake_probe) == 0 && sel_pi_available(NULL, 8731u, fake_probe) == 0 && g_probes == 3);
    sel_pi_health_reset();
    CHECK(sel_pi_available("10.0.0.9", 8731u, fake_probe) == 0 && g_probes == 4);
    CHECK(strlen(sel_pi_down_line()) > 0u);

    {
        char u[200];
        CHECK(sel_pi_url(u, sizeof u, "10.0.0.9", 0, "/fetch", "ab12", "url", "https://x.org/a b?c=1"));
        CHECK(strcmp(u, "http://10.0.0.9:8731/fetch?key=ab12&url=https%3A%2F%2Fx.org%2Fa%20b%3Fc%3D1") == 0);
        CHECK(sel_pi_url(u, sizeof u, "10.0.0.9", 9000u, "/record/stop", "k", NULL, NULL) &&
              strcmp(u, "http://10.0.0.9:9000/record/stop?key=k") == 0);
        CHECK(!sel_pi_url(u, 20, "10.0.0.9", 0, "/fetch", "ab12", "url", "https://x.org/")); /* does not fit */
        CHECK(!sel_pi_url(u, sizeof u, "", 0, "/fetch", "k", NULL, NULL) && !sel_pi_url(u, sizeof u, "a", 0, "fetch", "k", NULL, NULL));
    }

    sel_pi_health_reset();
    g_probe_ok = 1;
    CHECK(sel_pi_route_decode(1, 0, "10.0.0.7", 0, fake_probe) == 1);
    CHECK(sel_pi_route_decode(1, 1, "10.0.0.7", 0, fake_probe) == 0); /* a native player always wins */
    CHECK(sel_pi_route_decode(0, 0, "10.0.0.7", 0, fake_probe) == 0); /* Pi decode off: the no-Pi path */
    g_probe_ok = 0;
    CHECK(sel_pi_route_decode(1, 0, "10.0.0.6", 0, fake_probe) == 0); /* Pi down */

    if (g_fail == 0) {
        printf("pi_helper_test: ok\n");
    }
    return g_fail == 0 ? 0 : 1;
}
