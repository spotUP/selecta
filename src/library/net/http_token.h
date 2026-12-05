/* LAN HTTP capability token (I1544a, moved out of cast_http): 128 random bits as 32 lowercase hex characters, and a
 * constant-time compare. Shared by the cast file server and the Jam session so both use one generator. */
#ifndef SELECTA_LIBRARY_NET_HTTP_TOKEN_H
#define SELECTA_LIBRARY_NET_HTTP_TOKEN_H

#define SEL_HTTP_TOKEN_LEN 32

/* Fills out[SEL_HTTP_TOKEN_LEN + 1] from the shared entropy pool (/dev/urandom on desktop, the timing pool on the
 * Amiga). The token keeps other LAN hosts from guessing the URL, so there is no fallback: -1 when the pool is not
 * ready and the caller must not serve (I899a). */
int sel_http_token_make(char* out);

/* 1 when `got` equals `token` (both SEL_HTTP_TOKEN_LEN long); no early exit on the first differing byte. */
int sel_http_token_equal(const char* got, const char* token);

#endif /* SELECTA_LIBRARY_NET_HTTP_TOKEN_H */
