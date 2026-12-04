/* BOINGCAST-AMIGA: reply parsing, output gate and title follower of the BoingCast client (host stubs, no port). */
#include "boingcast.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            fails++;                                    \
        }                                               \
    } while (0)

int main(void) {
    bc_receivers r;
    bc_status s;
    bc_follow f;
    CHECK(bc_parse_list("Living Room HomePod\r\n\n  Kitchen Chromecast \nBedroom\n", &r) == 1);
    CHECK(r.n == 3 && strcmp(r.name[0], "Living Room HomePod") == 0 && strcmp(r.name[1], "Kitchen Chromecast") == 0 &&
          strcmp(r.name[2], "Bedroom") == 0);
    CHECK(bc_parse_list("", &r) == 0 && r.n == 0);
    CHECK(bc_parse_list("a\nb\nc\nd\ne\nf\ng\nh\n", &r) == 1 && r.n == BC_MAX_RECEIVERS);
    CHECK(bc_parse_status("STREAMING: Kitchen Chromecast\n", &s) == 1 && s.state == BC_STREAMING &&
          strcmp(s.receiver, "Kitchen Chromecast") == 0);
    CHECK(bc_parse_status("idle", &s) == 1 && s.state == BC_IDLE && s.receiver[0] == '\0');
    CHECK(bc_parse_status("Connecting \"Bedroom\"", &s) == 1 && s.state == BC_CONNECTING && strcmp(s.receiver, "Bedroom") == 0);
    CHECK(bc_parse_status("garbage", &s) == 0 && s.state == BC_UNKNOWN);
    CHECK(bc_parse_status(NULL, &s) == 0);
    CHECK(bc_output_ok("ahi") && !bc_output_ok("paula14") && !bc_output_ok("paula") && !bc_output_ok(NULL));
    CHECK(!bc_present() && bc_cmd("STOP", NULL, 0) == -1 && !bc_stop() && !bc_connect("a\"b"));
    memset(&f, 0, sizeof f);
    CHECK(bc_title_follow(&f, 0, "A", "B") == 0 && f.last[0] == '\0'); /* not streaming: nothing remembered */
    CHECK(bc_title_follow(&f, 1, "A", "B") == 0 && strcmp(f.last, "A - B") == 0); /* sent (stub fails) and remembered */
    CHECK(bc_title_follow(&f, 1, "", "Solo") == 0 && strcmp(f.last, "Solo") == 0);
    if (fails == 0) printf("boingcast_test OK\n");
    return fails != 0;
}
