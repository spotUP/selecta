/* The `amp` source descriptor (row I1407): AMP, Amiga Music Preservation, https://amp.dascene.net/. A search source
 * (SOURCE_SEARCH): one GET of the UHC index HippoPlayer uses (shared client plugins/shared/source/uhc.c, searchtype
 * `ampsearch`); the song key is `<index>/<name>` and the module is fetched one at a time, unpacked, from the hippoplayer.se
 * proxy (amp_row.c). SELECTA_AMP_UHC replaces the UHC base (tests). */
#include <selecta/host.h>
#include <selecta/plugin.h>
#include <selecta/source.h>
#include "source/descriptor.h"
#include "source/uhc.h"
#include "source/uhc_sync.h"
#include "amp_row.h"

#define SITE_HOME "https://amp.dascene.net/"

static const sel_tag g_tags[] = {
    {SEL_TAG_END, 0},
};

static int search(const sel_host* host, const char* query, sel_search_sink* out) {
    if (query == NULL || query[0] == '\0') {
        return -1;
    }
    return sel_uhc_search(host, "amp", "SELECTA_AMP_UHC", "ampsearch", query, sel_amp_row, out);
}

/* I1521b: the whole AMP index (searchtype ampsearch, ~94.7k rows) into the catalogue, at most daily. */
static int sync(const sel_host* host, const char* arg, int64_t now, sel_tag* stats, uint32_t cap) {
    sel_uhc_sync_stats st;
    int ok = sel_uhc_sync(host, "amp", "SELECTA_AMP_UHC", "ampsearch", sel_amp_row, now, &st);
    (void)arg; /* the site home, not the index (SYNC-AGAIN-D4F7) */

    sel_uhc_sync_report(stats, cap, &st);
    return ok;
}

static int play_url(const sel_host* host, const char* path, char* out, size_t n) {
    (void)host;
    return sel_amp_url(path, out, n);
}

static const sel_source g_src = {
    "amp", "AMP", SITE_HOME,
    "Amiga Music Preservation: Amiga modules by author; the index syncs daily, files are fetched one at a time.",
    g_tags, sel_amp_parse, NULL, sel_amp_url, NULL, NULL, NULL, sync, SEL_SOURCE_REMOTE | SEL_SOURCE_SYNCS,
    "https://uhc.megaburken.net", play_url,
    search,
    NULL, /* search_ready (I1037) */
    NULL, /* expand (I285k) */
    NULL, /* video_url (I285g-2) */
    NULL, /* extras (I285o3) */
};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    (void)host_api;
    return sel_source_plugin_descriptor("amp", &g_src);
}
