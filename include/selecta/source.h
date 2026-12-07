/* Source descriptor (design doc 9.1, I517 D1). Every place music comes from is a sel_source; a source plugin
 * (kind 7) returns one from its entry. Registry, song keys and the format table stay in src/library/source.h. */
#ifndef SELECTA_SOURCE_H
#define SELECTA_SOURCE_H

#include <selecta/host.h>
#include <selecta/tags.h>
#include <stdlib.h>
#include <string.h>

SEL_EXTERN_C_BEGIN

#define SEL_SOURCE_ID_MAX 16u   /* longest source id incl. NUL */
#define SEL_SOURCE_MAX 32u      /* most sources the registry holds; every per-source array (engine SOURCES rows, sync queue, Sources page) is sized by it (I738) */

/* Progress of a long listing; `cancel` is polled by the source. */
typedef struct sel_progress {
    void* ctx;
    void (*report)(void* ctx, uint32_t done, uint32_t total);
    int (*cancel)(void* ctx);
} sel_progress;

/* A way to fetch a file: ordered list of base URLs (mirrors) and the scheme. Filled by network sources. */
typedef struct sel_transport {
    const char* const* bases;
    uint32_t count;
    uint32_t kind; /* SEL_TRANSPORT_* */
} sel_transport;
enum { SEL_TRANSPORT_FILE = 0, SEL_TRANSPORT_FTP = 1, SEL_TRANSPORT_HTTP = 2, SEL_TRANSPORT_MIRRORS = 3 };

typedef struct sel_list_sink {
    void* ctx;
    int (*list)(void* ctx, const char* id, const char* name);
} sel_list_sink;

typedef struct sel_source_playlist {
    const char* name;
    const char* const* paths;
    uint32_t count;
} sel_source_playlist;

/* Receiver of search hits (I406). `row` returns 0 to stop the search early. */
typedef struct sel_search_sink {
    void* ctx;
    int (*row)(void* ctx, const char* path, const char* title, const char* artist, const char* format);
    /* I285j2: optional richer row (album, duration in seconds, 0 = unknown); NULL when the host does not take it, so a source
     * calls it only when set and falls back to `row`. */
    int (*row_ext)(void* ctx, const char* path, const char* title, const char* artist, const char* format, const char* album,
                   uint32_t duration);
    /* I285p-P4 (yt-dlp sites design 4): optional cover image URL (http/https) of the row just sent; NULL when the host does not
     * store it. The host keeps it as the song's cover_url (the art path fetches it on display); the return value is ignored. */
    int (*row_art)(void* ctx, const char* path, const char* cover_url);
} sel_search_sink;

/* I285o3: the chapters a source hands the engine; same caps as SEL_CHAPTERS_MAX in engine.h. */
#define SEL_EXTRAS_CHAPTERS_MAX 64u
#define SEL_EXTRAS_TITLE_MAX 64u
#define SEL_EXTRAS_TEXT_MAX 160u
#define SEL_EXTRAS_URL_MAX 512u
typedef struct sel_song_extras {
    uint32_t chapter_count;
    struct {
        uint32_t start_ms;
        char title[SEL_EXTRAS_TITLE_MAX];
    } chapters[SEL_EXTRAS_CHAPTERS_MAX];
    /* I285-finish-2: the song's own title, artist (uploader) and length, for sources whose stream carries no tags (yt-dlp pipe) */
    char title[SEL_EXTRAS_TEXT_MAX];
    char artist[SEL_EXTRAS_TEXT_MAX];
    uint32_t duration_ms;
    char cover_url[SEL_EXTRAS_URL_MAX]; /* I285p-P4: the info JSON's `thumbnail` (paste and first play), "" = none */
} sel_song_extras;

typedef struct sel_source {
    const char* id; /* "modland", "hvsc", "asma", "aminet", "sndh", "zxart", "keygenmusic", "local", "hippo", "radio" */
    const char* name;
    const char* home;
    const char* about;
    const sel_tag* tags; /* SEL_SRC_HAS_LISTS, SEL_SRC_HOSTED_BY, SEL_SRC_HAS_MD5, SEL_SRC_TRANSPORTS */
    /* Format / artist / name from a path: fills out[0..4] (SRC_FORMAT, SRC_ARTIST, SRC_NAME, optional SRC_ALBUM, END); the
     * strings are copied into `scratch` (n bytes). 0 when the path has no such structure. */
    int (*parse)(const char* path, char* scratch, size_t n, sel_tag* out);
    const sel_transport* (*transport)(void* st);
    int (*url)(const char* path, char* out, size_t n);       /* canonical public URL */
    int (*path_in)(const char* url, char* path, size_t n);   /* inverse of url */
    int (*published_lists)(void* st, sel_list_sink* out);
    int (*read_list)(void* st, const char* id, sel_source_playlist* out);
    /* Fetch or refresh this source's catalogue. `arg` is a URL or a local mirror path; the source decides which
     * (the engine no longer calls sel_modland_is_url). Stats go out as tags (SEL_SYNC_*), so the engine needs no
     * per-source field. `stats` has room for `stats_cap` entries including the SEL_TAG_END. 1 on success. */
    int (*sync)(const sel_host* host, const char* arg, int64_t now, sel_tag* stats, uint32_t stats_cap);
    uint32_t flags;           /* SEL_SOURCE_REMOTE, SEL_SOURCE_SYNCS, SEL_SOURCE_NEW_THIS_WEEK */
    const char* sync_default; /* default URL for the Sources page Sync button; NULL when none */
    /* SEL_SOURCE_STREAMS only (I725c): the live stream URL a song of this source plays through the one stream path
     * (sel_live, ICY title), written to `out`. May tell the service the station was played (radio-browser click
     * count). 1 resolved, 0 when it cannot be played. NULL for every other source. */
    int (*play_url)(const sel_host* host, const char* path, char* out, size_t n);
    /* SOURCE_SEARCH (D-OS-3, I406): search the live service for `query`. Each hit goes to out->row(ctx, path, title,
     * artist, format) (path is the key part after "<id>:"). Returns the number of hits, or -1 when the service
     * cannot be reached. NULL for a source without a search. */
    int (*search)(const sel_host* host, const char* query, sel_search_sink* out);
    /* I1037: NULL (always ready) or 1 when the search can run now, 0 when the source is not configured for it (no credentials). The
     * All-sources fan-out leaves a source that answers 0 out (no bucket, no request, no section); a search naming that source still
     * runs and reports its own failure. */
    int (*search_ready)(const sel_host* host);
    /* I285k step 2: NULL or the rows of a search hit that stands for a list of songs (a YouTube playlist, format "<Source> playlist").
     * `path` is the hit's key part; rows go to `out` like a search. Returns the rows delivered, -1 on failure. May block: worker only. */
    int (*expand)(const sel_host* host, const char* path, sel_search_sink* out);
    /* I285g-2: NULL or the URL of a video track for the song (Mac desktop video next to the audio), written to `out`. `quality` is the
     * wanted picture height (a ladder 360/480/720/1080; the source snaps it). 1 resolved, 0 when none (a pref off, no video). May block: the engine
     * video thread only, never the audio open (I285g-5). A NULL `path` is the cancel, from any thread: it ends the running lookup (kills its
     * helper) or the one about to start; the hook returns 0 at once. */
    int (*video_url)(const sel_host* host, const char* path, uint32_t quality, char* out, size_t n);
    /* I285o3: NULL or the side data of a playing song (chapters). Returns 1 once `out` is filled, 0 while the data is not there
     * yet (the play pipe writes it before the first audio byte). The engine asks about once a second for 30 s. Must not block. */
    int (*extras)(const sel_host* host, const char* path, sel_song_extras* out);
} sel_source;
enum {
    SEL_SOURCE_REMOTE = 1u,        /* songs live off the machine: fetched through the cache */
    SEL_SOURCE_SYNCS = 2u,         /* has a sync */
    SEL_SOURCE_NEW_THIS_WEEK = 4u, /* the sync reports SEL_SYNC_NEW_THIS_WEEK; the engine persists it */
    SEL_SOURCE_STREAMS = 8u,       /* songs are live streams: never cached, played from play_url (I725c) */
    SEL_SOURCE_ZIPPED = 16u,       /* each song file is a zip around one module; the engine unpacks it after the fetch (I406) */
    SEL_SOURCE_PLAYLISTS_ONLY = 64u, /* I1058: shown as a read-only group of the Playlists tree, never as a row of Sources; the engine syncs it when the Playlists view opens */
    /* I1231: `search` is the synced-catalogue search (sel_catalogue_search, perhaps with a live fallback): the engine's
     * fan-out searches every such source in ONE grouped library query (sel_catalogue.search_many). */
    SEL_SOURCE_CATALOGUE_SEARCH = 128u,
    SEL_SOURCE_SHOWS = 256u,       /* I1381, with STREAMS: the page lists the artist groups (podcast shows), not every song */
    SEL_SOURCE_SLOW_SEARCH = 512u, /* I285d: the search takes 11-15 s (yt-dlp); the All-sources fan-out gives it the long cap, other sources keep 12 s */
    SEL_SOURCE_PIPE_SEEK = 1024u,
    SEL_SOURCE_SYNC_PRUNES = 2048u, /* RADIO-DBLCLICK-8C4F: a committed sync is the complete listing; rows missing from it are deleted (likes and playlist entries stay) */  /* I285l, with STREAMS: play_url takes "<path>@<seconds>" and starts the pipe there, so a seek restarts the stream at the time */
    SEL_SOURCE_SEEKABLE = 32u      /* with STREAMS: the play_url answers HTTP Range, so a seek re-requests from the byte (I725f) */
};

/* Sync on launch (I527): 1 when a source last synced at `synced` (unix time, 0 never) is due for the sync offer at `now`.
 * `days` 0 turns the offer off. `notice_at` is when the user last said Not now (0 never); the later of it and `synced`
 * starts the clock, so a dismissed offer returns after `days` days. */
static inline int sel_source_sync_due(int64_t synced, int64_t notice_at, int64_t now, uint32_t days) {
    int64_t from = synced > notice_at ? synced : notice_at;
    if (days == 0u) return 0;
    if (from <= 0) return 1;
    return now - from >= (int64_t)days * 86400;
}

/* MAC-CATALOG-COUNTS-LIVE: sel_source_sync_due, plus one offer when the source's catalogue changed at `since` (SEL_SRC_CATALOGUE_AT,
 * 0 none) after both the last sync and the last Not now: an upgrade that fixes a sync is offered at once, not after the stale days. */
static inline int sel_source_sync_due_since(int64_t synced, int64_t notice_at, int64_t now, uint32_t days, int64_t since) {
    if (days != 0u && since > 0 && synced < since && notice_at < since) return 1;
    return sel_source_sync_due(synced, notice_at, now, days);
}

/* I582: the snooze time (unix seconds, whole days) the `library.sync_snoozed` list "id:days,id:days" holds for `id`; 0 none. */
static inline int64_t sel_source_snooze_at(const char* csv, const char* id) {
    size_t n;
    const char* p;
    if (csv == NULL || id == NULL || id[0] == '\0') return 0;
    n = strlen(id);
    for (p = csv; *p != '\0';) {
        const char* end = strchr(p, ',');
        size_t len = end != NULL ? (size_t)(end - p) : strlen(p);
        if (len > n && p[n] == ':' && strncmp(p, id, n) == 0) return (int64_t)strtoll(p + n + 1, NULL, 10) * 86400;
        p += len;
        if (*p == ',') p++;
    }
    return 0;
}

SEL_EXTERN_C_END

#endif /* SELECTA_SOURCE_H */
