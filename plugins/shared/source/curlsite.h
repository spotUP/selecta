/* Shared curl scraper of the yt-dlp sites whose search yt-dlp cannot do (Bandcamp, Mixcloud; I285p-P3, design
 * 2026-11-24-i285p-ytdlp-sites sections 2.3 and 3.1): one GET through the user's curl, a percent encoder and the two text
 * decoders the page and API scans need. Same shape as the YouTube Music call (plugins/sources/youtube/youtube.c music_search).
 * Desktop only: on the Amiga popen is stubbed out (no child), so curlsite_get answers NULL there. */
#ifndef SELECTA_SHARED_CURLSITE_H
#define SELECTA_SHARED_CURLSITE_H
#include <stddef.h>

/* GET `url` (the caller passes a URL built from curlsite_pct, never raw user text) under curl's 20 s limit. Returns the body as a
 * malloc'd NUL-terminated string (at most `cap` bytes; free it), NULL when curl is absent or fails (HTTP error, timeout). */
char* curlsite_get(const char* url, size_t cap);
/* Percent-encodes `s` into out (unreserved characters kept, a space becomes %20); 0 when it does not fit. */
int curlsite_pct(const char* s, char* out, size_t n);
/* JSON string at s (after the opening quote) into dst; decodes \uXXXX (BMP) to UTF-8, \/ and \" . Returns the pointer past the closing quote. */
const char* curlsite_json_text(const char* s, char* dst, size_t n);
/* In place: drops whitespace outside JSON strings, so strstr scans for `"key":"` match pretty-printed answers too. */
void curlsite_json_compact(char* s);
/* In place: HTML entities (&amp; &lt; &gt; &quot; &#39; &#NN; &#xNN;) decoded to UTF-8, control characters to spaces, ends trimmed. */
void curlsite_html_text(char* s);
#endif
