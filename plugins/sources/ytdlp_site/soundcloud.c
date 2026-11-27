/* The `soundcloud` source (row I285p-P2, design 2026-11-24-i285p-ytdlp-sites): search `scsearch25:<query>` and play through the
 * user's yt-dlp. Song key `soundcloud:soundcloud.com/<user>/<track>`. A pasted soundcloud.com link plays (track) or imports (set, user). */
#include <string.h>

#define SITE_ID "soundcloud"
#define SITE_NAME "SoundCloud"
#define SITE_HOST "soundcloud.com"
#define SITE_HOME "https://soundcloud.com/"
#define SITE_ABOUT "Search and play SoundCloud tracks through your own yt-dlp (not bundled; install it first)."
#define SITE_SEARCH "scsearch25:"

#ifndef __amigaos__ /* host only: the Amiga goes through the relay */
/* 1 when the path (host/seg[/seg[/seg]]) names a list of tracks: a user page, a set, or a user's tracks/likes/albums/reposts tab. */
static int site_is_collection(const char* path) {
    static const char* const tabs[] = {"sets", "likes", "tracks", "albums", "reposts", "popular-tracks"};
    const char* a = strchr(path, '/');
    const char* b = a != NULL ? strchr(a + 1, '/') : NULL;
    size_t i;

    if (b == NULL) {
        return 1;
    }
    for (i = 0; i < sizeof tabs / sizeof tabs[0]; i++) {
        if (strcmp(b + 1, tabs[i]) == 0) {
            return 1;
        }
    }
    return strncmp(b + 1, "sets/", 5) == 0;
}
#endif

#include "ytdlp_site.inc"
