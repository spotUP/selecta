/* The `rko` source descriptor (row I1407): Remix.Kwed.org, https://remix.kwed.org/. A search source (SOURCE_SEARCH): one GET
 * of the UHC index HippoPlayer uses (shared client plugins/shared/source/uhc.c, searchtype `rkosearch`); the song key is
 * `listen/<id>/<file>.mp3` and the mp3 streams from https://uhc.remix.kwed.org/<key> (shared helper source/uhc_remix.c).
 * SELECTA_RKO_UHC replaces the UHC base (tests). */
#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/descriptor.h"
#include "source/uhc.h"
#include "source/uhc_sync.h"
#include "source/uhc_remix.h"

#define SITE_HOME "https://remix.kwed.org/"
#define PLAY_BASE "https://uhc.remix.kwed.org/"
#define FORMAT_LABEL "Remix.Kwed.org"

static const sel_tag g_tags[] = {
    {SEL_SRC_CATALOGUE_AT, 1795994839}, /* MAC-CATALOG-COUNTS-LIVE: sync fixed (full listing); offer one resync */
    {SEL_TAG_END, 0},
};

static int search(const sel_host* host, const char* query, sel_search_sink* out) {
    if (query == NULL || query[0] == '\0') {
        return -1;
    }
    return sel_uhc_search(host, "rko", "SELECTA_RKO_UHC", "rkosearch", query, sel_uhc_remix_row, out);
}

/* MAC-AMIGAREMIX-FEW: the whole UHC index (rkosearch, empty searchwords) into the catalogue, at most daily (the amp pattern); a
 * search-only source held just the songs earlier searches left in the library. */
static int sync(const sel_host* host, const char* arg, int64_t now, sel_tag* stats, uint32_t cap) {
    sel_uhc_sync_stats st;
    int ok = sel_uhc_sync(host, "rko", "SELECTA_RKO_UHC", "rkosearch", sel_uhc_remix_row, now, &st);

    (void)arg;
    sel_uhc_sync_report(stats, cap, &st);
    return ok;
}

static int parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    return sel_uhc_remix_parse(FORMAT_LABEL, path, scratch, n, out);
}

static int url_of(const char* path, char* out, size_t n) {
    return sel_uhc_remix_url(PLAY_BASE, path, out, n);
}

static int play_url(const sel_host* host, const char* path, char* out, size_t n) {
    (void)host;
    return url_of(path, out, n);
}

static const sel_source g_src = {
    "rko", "Remix.Kwed.org", SITE_HOME,
    "Remixes of C64 and Amiga music from Remix.Kwed.org; the index syncs daily, songs stream as mp3 and can be seeked.",
    g_tags, parse, NULL, url_of, NULL, NULL, NULL, sync, SEL_SOURCE_REMOTE | SEL_SOURCE_SYNCS | SEL_SOURCE_STREAMS | SEL_SOURCE_SEEKABLE,
    "https://uhc.megaburken.net", play_url,
    search,
    NULL, /* search_ready (I1037) */
    NULL, /* expand (I285k) */
    NULL, /* video_url (I285g-2) */
    NULL, /* extras (I285o3) */
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor("rko", &g_src);
}
