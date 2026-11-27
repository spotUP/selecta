/* The `vimeo` source (row I285p-P2, design 2026-11-24-i285p-ytdlp-sites): no search (yt-dlp has none for Vimeo): a pasted
 * vimeo.com link plays (video) or imports (channel, showcase, user). Song key `vimeo:vimeo.com/<id>[/<hash>]`. */
#include <string.h>

#define SITE_ID "vimeo"
#define SITE_NAME "Vimeo"
#define SITE_HOST "vimeo.com"
#define SITE_HOME "https://vimeo.com/"
#define SITE_ABOUT "Play Vimeo videos as audio through your own yt-dlp (not bundled; paste a vimeo.com link)."
#define SITE_SEARCH NULL

#ifndef __amigaos__ /* host only: the Amiga goes through the relay */
/* 1 unless the path is vimeo.com/<digits>[/<unlisted hash>]: a channel, showcase, album or user page is a list. */
static int site_is_collection(const char* path) {
    const char* a = strchr(path, '/') + 1;
    size_t n = strspn(a, "0123456789");

    return n == 0u || (a[n] != '\0' && a[n] != '/');
}
#endif

#include "ytdlp_site.inc"
