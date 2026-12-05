/* LAN HTTP capability token; see http_token.h. */
#include "net/http_token.h"

#include <string.h>

#include "entropy.h"

int sel_http_token_make(char* out) {
    static const char hex[] = "0123456789abcdef";
    unsigned char raw[SEL_HTTP_TOKEN_LEN / 2];
    unsigned i;

    if (sel_entropy_bytes(raw, sizeof raw) != 0) {
        return -1;
    }
    for (i = 0; i < sizeof raw; i++) {
        out[2 * i] = hex[raw[i] >> 4];
        out[2 * i + 1] = hex[raw[i] & 15];
    }
    out[SEL_HTTP_TOKEN_LEN] = '\0';
    return 0;
}

int sel_http_token_equal(const char* got, const char* token) {
    unsigned char diff = 0;
    unsigned i;

    if (strlen(got) != SEL_HTTP_TOKEN_LEN) { /* the length is public */
        return 0;
    }
    for (i = 0; i < SEL_HTTP_TOKEN_LEN; i++) {
        diff |= (unsigned char)(got[i] ^ token[i]);
    }
    return diff == 0;
}
