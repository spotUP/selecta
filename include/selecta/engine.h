/* The engine: one state machine behind two single-producer single-consumer
 * queues (design doc section 2). Commands go in with sel_engine_send,
 * sel_engine_pump dispatches them and hands the resulting events to a
 * sink. All memory is taken in sel_engine_create; send, pump and render
 * never allocate. */
#ifndef SELECTA_ENGINE_H
#define SELECTA_ENGINE_H

#include <selecta/host.h>
#include <selecta/protocol.h>
#include <selecta/replayer.h>
#include <selecta/tags.h>
#include <selecta/viz.h>
#include <selecta/voices.h>

struct sel_uim_si_input; /* include/selecta/uimodel/siinfo.h */

SEL_EXTERN_C_BEGIN

typedef enum sel_play_state { SEL_STOPPED = 0, SEL_PLAYING, SEL_PAUSED } sel_play_state;

/* Option names from design section 3, in table order. */
#define SEL_OPTIONS(X)                                                                        \
    X(CONSUME, "consume")                                                                     \
    X(SINGLE, "single")                                                                       \
    X(RANDOM, "random")                                                                       \
    X(REPEAT, "repeat")                                                                       \
    X(CROSSFADE, "crossfade")                                                                 \
    X(STOP_AFTER_CURRENT, "stop-after-current")                                               \
    X(STOP_AFTER_QUEUE, "stop-after-queue")                                                   \
    X(FOLLOW, "follow")                                                                       \
    X(HOOK_COMMAND, "hook_command")                                                           \
    X(SCOPE, "scope")                                                                         \
    X(LOOPS, "loops")                                                                         \
    X(FADE_MS, "fade_ms")                                                                     \
    X(MAX_SONG_MS, "max_song_ms")                                                             \
    X(SILENCE_MS, "silence_ms")                                                               \
    X(RECORD_TO, "record_to")

typedef enum sel_option_id {
#define SEL_OPTION_ENUM(id, name) SEL_OPT_##id,
    SEL_OPTIONS(SEL_OPTION_ENUM)
#undef SEL_OPTION_ENUM
        SEL_OPTION_COUNT
} sel_option_id;

#define SEL_OPTION_VALUE_MAX 256
#define SEL_OUTPUT_NAME_MAX 32

/* One play-queue entry. The path is `queue_text + path_offset` of the snapshot. */
typedef struct sel_queue_entry {
    uint32_t id;
    uint32_t subsong_plus1; /* 0: the replayer's default subsong */
    uint32_t path_offset;   /* into the text arena */
    uint32_t flags;         /* SEL_QUEUE_FLAG_* */
} sel_queue_entry;
/* A divider row shows its name (the path text) and is never played. A hidden
 * row plays but the regular style does not show it (Hippo stealth). */
#define SEL_QUEUE_FLAG_DIVIDER 1u
#define SEL_QUEUE_FLAG_HIDDEN 2u
/* A row of the play context (PLAY_CONTEXT, I994): the list the user clicked a row of continues after the hand-added rows. */
#define SEL_QUEUE_FLAG_CONTEXT 4u
/* PLAY_CONTEXT start argument: the engine picks a random row (shuffle button, I994c). */
#define SEL_CONTEXT_START_RANDOM 0xFFFFFFFFu
#define SEL_CTX_NAME_MAX 128

/* The view model (design doc section 9b), regular style: one flat list over
 * the queue or the browse listing, a cursor and the visible window. */
typedef enum sel_view_source { SEL_VIEW_QUEUE = 0, SEL_VIEW_BROWSE = 1, SEL_VIEW_QUERY = 2, SEL_VIEW_FOLDERS = 3, SEL_VIEW_HOME = 4, SEL_VIEW_SEARCH = 5 } sel_view_source;
/* SEL_ROW_HEADING and SEL_ROW_HOME are the section headings and entries of the home source (I191).
 * SEL_ROW_FOLDER and SEL_ROW_PLAYLIST are the rows of the folders source (I179): id is the database id,
 * depth the nesting level, text the name. */
typedef enum sel_row_kind { SEL_ROW_DIR = 0, SEL_ROW_FILE, SEL_ROW_QUEUE, SEL_ROW_NODE, SEL_ROW_FOLDER, SEL_ROW_PLAYLIST,
               SEL_ROW_HEADING, SEL_ROW_HOME } sel_row_kind;
/* Styles over the queue: regular (flat), tree (group nodes that expand to
 * their songs) and drilldown (columns: pick a value per level, the next
 * column lists what matches). Grid, cover flow and compact (DUI-P4-4) list the same flat rows as regular and
 * fill sel_view_row.art_id; how they are drawn is up to the UI, and a UI offers only the styles its
 * SEL_UI_VIEW_STYLES mask names (sel_engine_set_ui_view_styles). The browse source is always regular. */
typedef enum sel_view_style {
    SEL_VIEW_STYLE_REGULAR = 0,
    SEL_VIEW_STYLE_TREE,
    SEL_VIEW_STYLE_DRILLDOWN,
    SEL_VIEW_STYLE_GRID,
    SEL_VIEW_STYLE_COVERFLOW,
    SEL_VIEW_STYLE_COMPACT,
    SEL_VIEW_STYLE_COUNT
} sel_view_style;
/* Bit of a style in a SEL_UI_VIEW_STYLES mask. The classic mask is what a UI without the tag offers. */
#define SEL_VIEW_STYLE_BIT(s) (1u << (s))
#define SEL_VIEW_STYLES_CLASSIC \
    (SEL_VIEW_STYLE_BIT(SEL_VIEW_STYLE_REGULAR) | SEL_VIEW_STYLE_BIT(SEL_VIEW_STYLE_TREE) | SEL_VIEW_STYLE_BIT(SEL_VIEW_STYLE_DRILLDOWN))
#define SEL_VIEW_STYLES_ALL ((1u << SEL_VIEW_STYLE_COUNT) - 1u)

typedef struct sel_view_row {
    uint32_t kind;  /* sel_row_kind */
    uint32_t id;    /* queue entry id (SEL_ROW_QUEUE), node id (SEL_ROW_NODE: 1.. in order of first
                       appearance, stable while the group has songs), else the index in the listing */
    uint32_t depth; /* 0 in the regular style; songs under a tree node are 1 */
    const char* text;
    uint32_t count;    /* SEL_ROW_NODE: songs the node holds */
    uint32_t expanded; /* SEL_ROW_NODE: 1 when its songs are listed below it */
    const char* key;   /* SEL_ROW_HOME: the song key to play or, when album is 1, the album name to open; NULL else (I191a) */
    uint32_t album;    /* SEL_ROW_HOME: 1 when key names an album, 0 when it names a song */
    uint32_t quick;    /* I478: SEL_ROW_HEADING: 1 for the Quick picks heading; the Home rows after it are the quick-pick grid, not a shelf */
    uint32_t item_kind; /* I678j: SEL_ROW_HOME: 1 + SEL_LIB_ITEM_* when the tile is a library item (key = the item key); activating it opens its page; 0 else */
    uint32_t composer; /* I479: SEL_ROW_HOME: 1 when key is a composer canon (the Your composers shelf); activating it opens that composer's songs */
    const char* art_ref; /* SEL_ROW_HOME: what the artwork provider resolves: key, or "<album>\x1f<artist>" for an album with a known artist (I471); NULL else */
    const char* artist; /* I476: the album artist the tile draws under its title (Home album tiles, grid and cover flow rows); NULL when unknown */
    const char* format; /* I691c: SEL_ROW_HOME album and composer tiles: the majority format of their songs (representative extension, resolve with sel_platform_of_name); NULL else */
    uint32_t art_id;   /* grid, cover flow and compact queue rows: albums.id of the song's album (the artwork id), 0 none; a Home album tile: albums.id of that album (I678h2) */
    uint32_t stars;    /* I1388L: queue rows and song rows of a text listing (search, Home): the song's rating 1..5, 0 unrated or not read yet */
} sel_view_row;

/* The largest view window (VIEW_WINDOW n, 1..SEL_VIEW_WINDOW_MAX); also the most rows a home or search text holds, so a
 * page that draws a whole grouped result (the Search page) asks for this window and gets every row (I1030). */
#define SEL_VIEW_WINDOW_MAX 256u
/* I1388L: queue entries sel_state.queue_stars covers (the Songs table lists at most this many). */
#define SEL_QUEUE_STARS_MAX 512u

/* rows[0..row_n) are the visible window: listing indices window_start and up.
 * Row and path pointers are valid until the next pump. */
typedef struct sel_view_state {
    uint32_t source;       /* sel_view_source */
    uint32_t style;        /* sel_view_style */
    uint32_t row_count;    /* rows in the whole list */
    uint32_t cursor;       /* index into the whole list */
    uint32_t cursor_id;    /* id of the cursor row (see sel_view_row.id); tree and
                              drilldown keep the song's id while its node row shows */
    uint32_t window_start; /* index of rows[0] */
    uint32_t window_rows;  /* requested window height */
    uint32_t row_n;        /* rows[] entries filled */
    const sel_view_row* rows;
    const char* browse_path; /* directory the browse listing shows */
    const char* browse_leaf; /* last component of browse_path, split on "/" and AmigaDOS ":";
                                empty at a root ("/", "Work:") */
    const char* group;       /* grouping key: "folder" or "format" */
    uint32_t drill_n;        /* drilldown: values picked so far */
    const char* drill[2];    /* the picked values, column order */
    uint32_t version;        /* moves whenever the listing's rows change identity or order (relist, sort, filter, search, drill,
                                queue edit): the SONGS_* verbs refuse a selection made against another version (I632b) */
} sel_view_state;

/* I285o: one chapter of the open song (a YouTube video's chapters); the title is cut to 63 bytes. */
#define SEL_CHAPTERS_MAX 64u
typedef struct sel_chapter {
    uint32_t start_ms;
    const char* title;
} sel_chapter;

typedef struct sel_song_state {
    uint32_t queue_id; /* 0 = opened outside the queue */
    uint32_t subsong, subsong_count;
    uint32_t duration_ms; /* 0 = unknown */
    uint32_t position_ms;
    uint32_t seekable;           /* 0 when the replayer reports the song not seekable (RP_SEEKABLE, I434e); the bar greys */
    sel_rp_position pattern_pos; /* zeros when not reported */
    const sel_tag* meta;         /* SEL_META_* list, valid until next pump */
    const char* path;            /* NULL when no song is open; valid until next pump */
    const char* video_url;       /* I285g-2: URL of the song's video track (YouTube, pref sources.youtube_video), NULL when none; valid until next pump */
    uint32_t bank_missing;       /* I1127c: 1 when a companion bank of the open remote song was on no mirror; the panels show "Sample bank not found" */
    uint32_t sysfile_state;      /* I710ga4: SEL_SYSF_ST_*; not NONE while the requested song waits for a required system file */
    const char* sysfile_label;   /* the waiting file's declared LABEL (registry-owned), NULL when sysfile_state is NONE */
    const char* sysfile_name;    /* I710ga6: the waiting file's store name (the SYSFILE_INSTALL / SYSFILE_RETRY argument), NULL when sysfile_state is NONE */
    uint32_t chapter_count;      /* I285o: chapters of the open song, 0: none (at most SEL_CHAPTERS_MAX) */
    const sel_chapter* chapters; /* start order, valid until next pump; NULL when chapter_count is 0 */
    int32_t chapter_index;       /* the chapter at position_ms, -1: none */
    uint32_t sid_feed;           /* 8c4f: 1 when the replayer answers the SID register feed (RP_VIZ_SID): a SID tune plays; sel_viz_offered */
} sel_song_state;
#define SEL_SYSF_ST_NONE 0u     /* no song waits for a system file */
#define SEL_SYSF_ST_FETCHING 1u /* the file is being downloaded in the background */
#define SEL_SYSF_ST_FAILED 2u   /* every URL failed or none matched: the user may SYSFILE_INSTALL or SYSFILE_RETRY */

/* Pattern window of the playing tracker song (plan M1.3 I101). A front end asks
 * with sel_engine_pattern_request; the audio thread, which owns the replayer,
 * fills it between render calls and the next pump publishes it in
 * sel_state.pattern. */
#define SEL_PATTERN_ROWS 48u     /* rows a window holds */
#define SEL_PATTERN_CHANNELS 16u /* channels a window holds */
typedef struct sel_pattern_view {
    uint32_t seq;      /* the request this answers; 0: none answered yet */
    uint32_t valid;    /* 1: the song has pattern data and the window below is filled */
    uint32_t order, row_lo, row_n; /* the window: rows row_lo .. row_lo + row_n - 1 of the pattern at `order` */
    uint32_t channels; /* columns filled (the song's channels, at most SEL_PATTERN_CHANNELS) */
    sel_rp_tracker_info info; /* the pattern's geometry: orders, patterns, rows, channels */
    sel_rp_cell cell[SEL_PATTERN_ROWS][SEL_PATTERN_CHANNELS]; /* [row - row_lo][channel] */
} sel_pattern_view;

/* The snapshot front ends render. Fields are only appended. Everything below
 * `options` is refreshed at the end of every sel_engine_pump. */
/* sel_state.lyric_source (F19): precedence is a .lrc next to the song, then the tracker's song message, then DEViLBOX. */
enum { SEL_LYRIC_NONE = 0, SEL_LYRIC_LRC = 1, SEL_LYRIC_MESSAGE = 2, SEL_LYRIC_DEVILBOX = 3 };

/* I678f: one row of a collection shelf: an album (id, name, artist, year, songs) or a composer spelling (name, songs). */
typedef struct sel_engine_collection_row {
    uint32_t id; /* albums.id of the cover, 0 none */
    char name[96];
    char artist[96];
    uint32_t year;
    uint32_t songs;
    char format[16]; /* I691c: majority format of the album's songs (shelf album rows), "" none */
} sel_engine_collection_row;

enum { SEL_COLLECTION_SHELVES = 4, SEL_COLLECTION_SHELF_MAX = 24 };

/* I678f (design doc 2026-10-29-desktop-library-architecture.md section 7/8): the page COLLECTION_OPEN built for an album, artist,
 * composer, source, Liked Songs, Recently Played or Local Files (I678g), published in sel_state.collection. The UI only reads it. `serial` counts builds; `rows` is "key\0plays\0" per song in page
 * order (an album in scan order, an artist most played first, a composer in library order with plays 0), then "\0". Shelves, index =
 * SEL_COLL_* - 1: Albums, Appears On, More by, Spellings; shelf_total counts the whole shelf, shelf the first SEL_COLLECTION_SHELF_MAX. */
/* I790 (design doc 2026-10-22-architecture-design.md section 9b "Source page drill"): a source page is a drill, never the whole song list.
 * COLLECTION_OPEN of a SOURCE takes key = source [US kind [US a [US b]]] [RS skip] (US 0x1f, RS 0x1e): kind is formats, format a,
 * format a artist b, artists, artist a, platforms, platform a (family id), new; no kind is the first level. */
enum {
    SEL_DRILL_PAGE_NONE = 0, /* not a drill page */
    SEL_DRILL_PAGE_ROOT,     /* the first level: rows name, count, size (Formats, Platforms, Artists, New) */
    SEL_DRILL_PAGE_GROUPS,   /* rows name, count, size triples (formats, artists, platforms, days) */
    SEL_DRILL_PAGE_SONGS,    /* the usual key, plays rows */
    SEL_DRILL_WINDOW = 200   /* the most rows one drill page holds */
};

/* I994d1: the sort keys of a collection page order (design doc 2026-11-02-I994-play-context-design.md section 11); each has an ascending and a descending direction */
enum {
    SEL_COLL_SORT_CUSTOM = 0, /* stored order ("Custom Order") */
    SEL_COLL_SORT_TITLE,
    SEL_COLL_SORT_ARTIST,
    SEL_COLL_SORT_ALBUM,
    SEL_COLL_SORT_ADDED, /* Date Added */
    SEL_COLL_SORT_DURATION,
    SEL_COLL_SORT_RATING, /* I1388L: stars 0..5 (unrated sorts as 0) */
    SEL_COLL_SORT_COUNT
};

typedef struct sel_collection_page {
    uint32_t serial;
    uint32_t drill;       /* SEL_DRILL_PAGE_* */
    uint32_t drill_rows;  /* rows the drill queries emitted for this page (the I790 sentinel; never above SEL_DRILL_WINDOW per level) */
    char drill_path[160]; /* the drill part of the key, "" for the first level */
    uint32_t kind; /* SEL_LIB_ITEM_* */
    char key[128];
    char title[96];  /* album name, artist name, composer display name */
    char sub[96];    /* album: its artist */
    uint32_t year;   /* album release year, 0 none */
    uint32_t songs;  /* songs in rows */
    const char* rows;
    uint32_t shelf_n[SEL_COLLECTION_SHELVES], shelf_total[SEL_COLLECTION_SHELVES];
    sel_engine_collection_row shelf[SEL_COLLECTION_SHELVES][SEL_COLLECTION_SHELF_MAX];
    const uint32_t* order;     /* I994d: shown position -> stored row index; NULL means identity (drill group pages) */
    const uint8_t* stars;      /* I1388L: per stored row its rating 0..5 (0 unrated), read with the order; NULL when no order was built */
    uint32_t shown;            /* rows in order (<= songs): the filtered count */
    uint32_t sort, descending; /* SEL_COLL_SORT_*, 0/1 */
    char filter[64];           /* the view this order was built for */
    char tag[64];              /* I1440n2: the DeepSID tag filter of that view, "" for none */
    char tags[1024];           /* I1440n2: the distinct DeepSID tags of this page's songs (cached ones), "name\0name\0", an extra NUL ends; the Tag chip's choices */
    char genre[64];            /* I1392h: the genre filter of that view, "" for none */
    char genres[1024];         /* I1392h: the distinct genres of this page's songs, "name\0name\0", an extra NUL ends; the Genre chip's choices */
    char about[2048];          /* I1440j: a composer page's DeepSID header as label NUL value NUL pairs, an empty label ends; empty block when none is cached yet */
} sel_collection_page;

typedef struct sel_state {
    sel_play_state play;
    int32_t volume; /* 0..100 */
    char output[SEL_OUTPUT_NAME_MAX];
    char options[SEL_OPTION_COUNT][SEL_OPTION_VALUE_MAX];
    sel_song_state song;
    const sel_queue_entry* queue;
    const char* queue_text; /* path arena the entries' path_offset points into */
    uint32_t queue_count, queue_playing, queue_version; /* queue_playing: id, 0 = none */
    /* I1388L: the rating 0..5 of queue entries 0..queue_stars_n (at most SEL_QUEUE_STARS_MAX), 0 also while not read yet;
     * the Songs table draws and sorts by it. Valid until the next pump. */
    const uint8_t* queue_stars;
    uint32_t queue_stars_n;
    const char* ctx_name; /* label of the play context (PLAY_CONTEXT name), "" none; engine-owned, valid until the next pump */
    const sel_view_state* view; /* the view model, valid until the next pump */
    const sel_viz_frame* viz;   /* newest visualisation frame (seq 0: none yet), valid until the next pump */
    int32_t pitch_cents;        /* PITCH: -1200..1200 */
    int32_t tempo_percent;      /* TEMPO: -50..100 */
    uint32_t pitch_q16;         /* 2^(pitch_cents / 1200), Q16 */
    uint32_t mute_mask;         /* bit k set: voice k + 1 is muted (MUTE, SOLO) */
    uint32_t mixed_path;        /* 1: the engine mixes (DSP, crossfade); 0: the output plays voices itself */
    const sel_pattern_view* pattern; /* newest answered pattern window, valid until the next pump */
    uint32_t led_on;            /* FILTER_LED: 1 when the LED filter stage is on */
    uint32_t stereo_width;      /* MIX_STEREO_WIDTH: 0 (mono) to 100 (unchanged) */
    const char* panel;          /* I185: catalogue rows of the open song, "label\0value\0" pairs (library data: STIL note,
                                 * composer, release, year, genre, rating, play count; absent data has no row), NULL: none */
    uint32_t panel_rows;        /* rows in `panel` */
    const struct sel_uim_si_input* songinfo; /* I774n R10: the UADE bake rows of the open song (credits, other sources, provenance; render with sel_uim_si_lines), NULL: key not in the bake. Read with `panel`, so it changes when panel_serial does */
    uint32_t panel_serial;      /* I288: counts panel loads; a change means `panel` was read again (a rating or sticker write) */
    uint32_t search_serial;     /* I994b: the SOURCE_SEARCH hit list's version (list=hits); a change means the hits the UI shows are gone */
    uint32_t library_serial;    /* I348: counts library changes (a scan, sync or fetch finished); a change means library listings are stale */
    uint32_t sources_serial;    /* I1077c: counts SOURCES republishes; the engine re-sends the SOURCES rows after a library change once a client has asked for them */
    uint32_t library_pins;      /* I1038: of the library_serial changes, those that only pinned played online hits (I406b); a result list showing those hits is not stale */
    uint32_t library_playlists; /* I906e: saved playlists, counted with library_songs on the same posted read */
    uint32_t support_have, support_total; /* I1223f: support files of the last SUPPORT_GET (get or count) present / listed; total 0 before the first answer */
    uint32_t support_result;    /* the first failure of that run as a sel_support_result number, 0 ok */
    uint32_t support_serial;    /* counts SUPPORT_GET answers */
    char pi_status[96];         /* I1530c: the one status line of the last PI_FIND, empty before the first */
    uint32_t pi_serial;         /* counts PI_FIND answers */
    uint32_t library_songs;     /* DUI-P4-18: songs in the catalogue, re-counted when library_serial changes (the Clear Library dialog names it) */
    const char* stats;          /* I192: the stats screen is open: "label\0value\0" pairs read from the stats SQL views, then "\0"; NULL: closed */
    const char* composers;      /* DUI-P4-3: the Library page is open: "canon\0display\0songs\0" per composer (decimal count), then "\0"; NULL: closed */
    const char* top_composers;  /* I1522-SHELVES: the composers with the most songs, never waiting on a page: "canon\0display\0songs\0" per row, at most
                                 * SEL_TOP_COMPOSERS, then "\0"; read at the start and after a scan, NULL before the first read and on inline hosts (Amiga) */
    const char* top_parties;    /* I1522-PARTY: the demo parties with the most songs (stickers "party"/"party.year", design 5.4.1): "party\0year\0songs\0" per row
                                 * (year "" unknown), at most SEL_TOP_PARTIES, then "\0"; read with top_composers, NULL like it */
    const char* formats;        /* I615c: the song formats of the catalogue after FORMATS_SHOW: "format\0songs\0" per format (decimal count, most songs first), then "\0"; NULL before the first FORMATS_SHOW */
    const char* composer_page;  /* the composer drilled into: "canon\0display\0songs\0", then "key\0name\0" per song, then "\0"; NULL: none */
    const sel_collection_page* collection; /* I678f: the page the last COLLECTION_OPEN of an album, artist or composer built; NULL before the first */
    uint32_t lyric_source;      /* I193: SEL_LYRIC_*: where the lyrics of the open song come from */
    const char* lyric_text;     /* plain lyrics (song message, or unsynced text), NULL: none or synced */
    uint32_t lyric_lines;       /* timed lines of synced lyrics (LRC), 0: none */
    int32_t lyric_line;         /* index of the line at the play position, -1: before the first line or no synced lyrics */
    const char* lyric_current;  /* text of that line, NULL when lyric_line is -1 */
    const char* lyric_prev;     /* DUI-P4-7: text of the line before the current one, NULL when there is none */
    const char* lyric_next;     /* DUI-P4-7: text of the line after the current one (the first line while lyric_line is -1), NULL when none */
    const char* players_off;    /* I1313c: "line\0...\0", why each plugin the machine filter hid is off (the registry's own
                                 * lines, sel_registry_hidden_text); "\0" or NULL: none */
    uint32_t queue_text_bytes;  /* I1082d: bytes of `queue_text` in use (the published snapshot copies that much) */
    const sel_viz_frame* tv_viz; /* I1390b2: the TV screen's frame, delayed by audio minus video latency; equals `viz`
                                  * when the TV delay is not shorter than the main one */
} sel_state;

struct sel_library;
/* Counters of the last LIBRARY_SCAN (test sentinels; probed > 0 proves the scan code ran). */
typedef struct sel_scan_info {
    uint32_t scanned_files, skipped_files, scan_batches, probed, dirs;
    uint32_t archives;        /* archive files opened */
    uint32_t archive_members; /* members written as songs */
    uint32_t archive_lzx;     /* LZX archives opened */
    uint32_t depack_pp;       /* PowerPacker files depacked and scanned */
    uint32_t bytes_read;      /* bytes read from song files; a streamed MP3 or Ogg reads less than its size (I184d) */
    uint32_t scan_meta_cheap; /* rows filled by a manifest SEL_RP_SCAN_META without loading the module (I1314) */
} sel_scan_info;

typedef struct sel_engine_config {
    uint32_t cmd_queue_depth; /* 0: default 64 */
    uint32_t evt_queue_depth; /* 0: default 256 */
    /* Plugin enumeration (sel_registry_count / sel_registry_get). The engine
     * core does not link the registry; the front end hands these in. NULL:
     * OPEN answers ERROR no_replayer. */
    uint32_t (*registry_count)(void);
    const sel_tag* (*registry_get)(uint32_t index);
    /* I1313c: sel_registry_hidden_text, the lines saying why each hidden plugin is off; NULL: none shown. */
    const char* (*registry_hidden_text)(void);
    /* I1352b: sel_registry_last_reject, the player file and reason of the last refused load; NULL: no detail. */
    const char* (*registry_last_reject)(void);
    /* Queue sizes, allocated once in sel_engine_create. 0: scaled from the
     * SEL_MACHINE_FAST_RAM tag of `machine` (the list sel_machine_probe
     * returns; the front end probes, the engine does not), or the smallest
     * defaults when `machine` is NULL. */
    uint32_t queue_capacity;
    uint32_t queue_text_bytes;
    /* Browse buffer (LIBRARY_BROWSE), allocated once; 0: same as the queue. */
    uint32_t browse_entries;
    uint32_t browse_text_bytes;
    const sel_tag* machine;
    /* Directory of prefs.conf (see sel_config_dir). NULL: prefs are not read
     * or written, they stay at their defaults for this run. */
    const char* config_dir;
    /* Library database (src/library/db); the front end opens and closes it. NULL:
     * LIBRARY_SEARCH, LIBRARY_SCAN, LIBRARY_FETCH, PLAY_QUERY, QUEUE_ADD_QUERY and VIEW_SAVE answer ERROR no_library. */
    struct sel_library* library;
} sel_engine_config;

typedef struct sel_engine sel_engine;

void sel_engine_scan_info(const sel_engine* e, sel_scan_info* out);

/* I315: live progress of a LIBRARY_SCAN, readable from any thread while the scan runs. `file` is the path being
 * scanned, `done` the files started so far, `total` the files the folder holds (counted first). `active` is 1 while
 * a scan runs; the last values stay after it ends. */
#define SEL_SCAN_FILE_MAX 160u

/* I1522-SHELVES: rows kept in sel_state.top_composers. */
#define SEL_TOP_COMPOSERS 20u
/* I1522-PARTY: rows kept in sel_state.top_parties. */
#define SEL_TOP_PARTIES 20u

/* I488: longest composer name or canonical key a library row carries, NUL included. Public so a UI plugin sizes a
 * COMPOSERS_SHOW request from it; src/library/composer.h includes this header and adds no second value. */
#define SEL_COMPOSER_MAX 160u
typedef struct sel_scan_progress {
    uint32_t active, done, total;
    char file[SEL_SCAN_FILE_MAX];
} sel_scan_progress;
void sel_engine_scan_progress(const sel_engine* e, sel_scan_progress* out);

/* I782: the running LIBRARY_SYNC for the UI's sync indicator. `active` is 1 while a sync runs; `rows` counts songs stored so
 * far (0 while the source still fetches: phase "Fetching", then "Importing"); `queued` counts syncs waiting behind it.
 * Cancel asks the running sync to stop at its next batch and returns at once (the sync then reports sync_failed). */
typedef struct sel_sync_progress {
    uint32_t active, rows, queued;
    uint32_t done, total; /* I1026: the source's fetch progress, `done` of `total`; total 0 = the source gave none (indeterminate) */
    char source[40];
} sel_sync_progress;
void sel_engine_sync_progress(const sel_engine* e, sel_sync_progress* out);

/* I1415: the song being opened (OPEN until SONG_OPENED), for the now-playing bar and the clicked row. Polled like the sync
 * progress, no event. active 0 = no open in progress. done/total are bytes of the current file (total 0 = unknown: an
 * indeterminate bar); file/files count the song and its companions (files 0 = unknown). elapsed_ms runs since the OPEN: the
 * UIs show nothing below their own show threshold. path is the path of the OPEN, the row the user clicked. CANCEL_OPEN ends
 * it and the song playing before keeps playing. */
#define SEL_OPEN_PATH_MAX 1024u
typedef enum sel_open_phase {
    SEL_OPEN_IDLE = 0,
    SEL_OPEN_CONNECTING,
    SEL_OPEN_DOWNLOADING,
    SEL_OPEN_UNPACKING,
    SEL_OPEN_STARTING,
    SEL_OPEN_BUFFERING /* I285z2b: a pipe stream (YouTube) waits for its helper's first byte */
} sel_open_phase;
typedef struct sel_open_progress {
    uint32_t active, phase;
    uint32_t done, total;
    uint32_t file, files;
    uint32_t elapsed_ms;
    char path[SEL_OPEN_PATH_MAX];
} sel_open_progress;
void sel_engine_open_progress(const sel_engine* e, sel_open_progress* out);
void sel_engine_sync_cancel(sel_engine* e);

/* Counters of the last LIBRARY_SYNC (I161; test sentinels: listing_rows > 0 proves the sync code ran). */
typedef struct sel_sync_info {
    uint32_t listing_rows, skipped_rows, changelogs;
    uint32_t cl_added, cl_removed, cl_moved, cl_updated;
    uint32_t new_this_week;
    uint32_t songlengths, stil_entries, subtunes; /* hvsc sync (I162) */
    uint32_t hippo_lists, prg_files, prg_entries, prg_dividers, prg_stealth, prg_subsongs; /* hippo sync (I163) */
    uint32_t net_zip_bytes, net_listing_bytes, net_changelogs_fetched, net_changelogs_missing, net_requests,
        net_unpack_peak_heap; /* modland URL sync (I161a, I161c) */
    uint32_t net_songlengths_bytes, net_stil_bytes, net_listing_derived; /* hvsc URL sync (I162a); net_requests too */
    /* The source's own stats list (SEL_SYNC_* tags, END-terminated), what its `sync` reported (I517). The named
     * fields above are filled from it for the readers that predate the list. */
    sel_tag stats[SEL_SYNC_STATS_MAX];
} sel_sync_info;
void sel_engine_sync_info(const sel_engine* e, sel_sync_info* out);

/* The config directory: $XDG_CONFIG_HOME/selecta, else ~/.config/selecta;
 * ENVARC:Selecta on the Amiga. Writes the path to `out`; 0 when it cannot be
 * determined or does not fit. The directory is not created. */
int sel_config_dir(char* out, size_t cap);
/* The app plugin folder beside the running executable (Contents/PlugIns in a macOS bundle, else <exe dir>/plugins);
 * 0 when unknown or it does not fit (always on the Amiga). The module loader and the About view read this one folder. */
int sel_app_plugin_dir(char* out, size_t cap);
/* I1137: the directory of the running executable (src/library/db/appdir.c); 0 when unknown (always on the Amiga). */
int sel_app_exe_dir(char* out, size_t cap);
/* I1137: where the app ships its data files: Contents/Resources in a macOS bundle, else the executable's directory (src/library/db/db.c). */
int sel_app_data_dir(char* out, size_t cap);

/* The default library DB: PROGDIR:library.db on the Amiga, else library.db in the config directory (created when
 * missing). NULL when no location is known. The shell and selecta-cli library scan share it. */
const char* sel_default_db_path(char* out, size_t cap);

/* Creates `dir` and missing parents (src/core/<os>/config_mkdir.c). 1 when it exists afterwards. */
int sel_config_mkdir(const char* dir);

/* Called by sel_engine_pump once per delivered event. */
typedef void (*sel_event_sink)(void* ctx, const sel_message* evt);
/* I336: LIBRARY_SCAN runs on the library job thread and answers on a later pump. A caller with no loop of its own (the
 * CLI, --exec) pumps through this until the running scan has answered; 0 when no scan runs. */
int sel_engine_scan_busy(const sel_engine* e);
/* I1459: 1 while the cover of song `ref` (the playing song's path) is being fetched over the network (library scraper); the desktop cover
 * spinner shows from fetch start to decode end. NP-SPINNER-8C4F: a fetch for any other song or album (the album pass) is 0; the
 * album pass fetching this song's own album is 1 (8C4F-REGRESS-12). UI/pump thread only (it fills the art id cache). */
int sel_engine_cover_fetching(sel_engine* e, const char* ref);
/* I1469: account log in / create account on a worker (the UI never waits on the network). post: 0 while one runs.
 * take: 1 once the result is in (ok, and the server's error text). user: the logged-in name, 0 when logged out.
 * wanted: 1 when no one is logged in: every vote needs a login, local songs too (8c4f). */
int sel_engine_account_post(sel_engine* e, int signup, const char* user, const char* password);
int sel_engine_account_take(sel_engine* e, int* ok, char* error, size_t cap);
int sel_engine_account_user(sel_engine* e, char* out, size_t cap);
void sel_engine_account_logout(sel_engine* e);
int sel_engine_account_wanted(sel_engine* e, const char* key);
/* I1400b: how long a network search source may stay silent before its section lands as failed (tests shorten it). */
void sel_engine_set_search_timeout_ms(sel_engine* e, uint32_t ms);
void sel_engine_set_search_one_timeout_ms(sel_engine* e, uint32_t ms); /* I285d: the cap of a search naming one source or a SEL_SOURCE_SLOW_SEARCH source */
void sel_engine_scan_wait(sel_engine* e, sel_event_sink sink, void* ctx);

sel_engine* sel_engine_create(const sel_host* host, const sel_engine_config* cfg);
/* I1325: the step the last sel_engine_create stopped at (a static string); read it after a NULL return to say why. */
const char* sel_engine_create_failure(void);
void sel_engine_destroy(sel_engine* e);
/* I1019c sentinel: search buckets still queued when sel_engine_destroy cleared the queue (the last destroy in this process). */
uint32_t sel_engine_quit_queue_dropped(void);

/* Enqueues a command. String and tag arguments are not copied: they must
 * stay valid until the next sel_engine_pump. Returns 0 when the queue is full. */
int sel_engine_send(sel_engine* e, const sel_message* cmd);

/* Enqueues an ERROR event on behalf of the protocol layer (for a line the
 * codec could not decode). `detail` is copied. */
void sel_engine_report_error(sel_engine* e, const char* code, const char* detail);

/* The shared protocol line parser (src/protocol/parse.c): decodes one command
 * line into `pool` (the strings stay in it, so it must live until the next
 * sel_engine_pump) and sends it, or raises the ERROR event. Returns
 * SEL_CODEC_OK or the codec error. */
int sel_engine_send_line(sel_engine* e, const char* line, char* pool, size_t poolcap);

/* Drains the command queue, dispatches, delivers events. Returns the
 * number of events delivered. */
uint32_t sel_engine_pump(sel_engine* e, sel_event_sink sink, void* ctx);

/* I829: 1 while a posted library read (home, search, folders) or a retried SOURCES reply is still in flight. */
int sel_engine_reads_pending(const sel_engine* e);
/* I889: 1 while the last SOURCES answer went out without some per-source counts (the library was busy) and its counted resend
 * is still to come. A front end that read the rows of that answer has not yet read the final ones. */
int sel_engine_sources_pending(const sel_engine* e);
/* I829: pumps until every posted library read has landed and been applied (or timeout_ms passes), returning the events delivered.
 * For synchronous front ends (CLI, text UI, test drivers) that need the answer of a command now; the desktop pump never calls it. */
uint32_t sel_engine_pump_reads(sel_engine* e, sel_event_sink sink, void* ctx, unsigned timeout_ms);

const sel_state* sel_engine_state(const sel_engine* e);
/* I1082d (design doc 2026-11-05-I1082-engine-thread section 2.1): the published snapshot. mode 1: every pump ends with a deep
 * copy of sel_state into a triple buffer and sel_engine_state returns the copy the UI thread last acquired (call
 * sel_engine_ui_acquire at the start of each UI turn); mode 2: publish and count only, sel_engine_state stays live (measuring);
 * mode 0 (the default, single-thread shells): nothing is published. Call before the engine thread starts. 0 on no memory. */
int sel_engine_publish_enable(sel_engine* e, unsigned mode);
/* UI thread: takes the newest published snapshot (no-op when none is newer, or when publishing is off). Returns 1 when it moved. */
int sel_engine_ui_acquire(sel_engine* e);
/* Snapshot cost: publishes done, the largest copy in bytes and the longest copy in microseconds (sentinels pub_bytes_max=, pub_us_max=). */
void sel_engine_publish_stats(const sel_engine* e, uint32_t* publishes, uint32_t* bytes_max, uint32_t* us_max);
/* The host to hand to plugins outside playback (integrations, I177b): a copy of the engine's host whose
 * config_get answers a non-empty engine pref (include/selecta/prefs.def) first, then the real host. Valid until
 * sel_engine_destroy. */
const sel_host* sel_engine_plugin_host(const sel_engine* e);
/* I906a: a UI declares that the calling thread is about to block on something the library worker feeds (a thread join, a wait). In
 * debug builds a thread marked as the UI thread (the shell marks it with the library watch) prints `library_ui_wait: <what>` with a
 * backtrace and is counted, like a synchronous library request (SELECTA_LIB_UI_GUARD=log|abort). Release builds: no effect. */
void sel_ui_wait_note(const char* what);
const char* sel_play_state_name(sel_play_state s);
const char* sel_option_name(sel_option_id id);

/* Sample rate and resampler (a SEL_MIX_RESAMPLE_* value) used by the next
 * OPEN. Rate 0 keeps 44100. Defaults: 44100 Hz, linear. */
void sel_engine_set_mix(sel_engine* e, uint32_t rate, uint32_t resampler);

/* Tells the engine what the chosen output is (its hook list): an output with
 * SEL_OUT_VOICES plays voices itself, so no DSP chain runs; SEL_OUT_HEADPHONES
 * turns the crossfeed on unless the pref dsp.crossfeed is "off". Call after
 * sel_engine_set_mix and the registry hook-up, before the song starts. */
void sel_engine_set_output(sel_engine* e, const sel_tag* out_hooks);
/* The shell calls this after every successful open of that output (also a reopen on another device): the engine asks
 * SEL_OUT_LATENCY_QUERY for the real latency and delays the scope / visual frames by it (I1042). */
void sel_engine_output_opened(sel_engine* e, void* out);
/* I1390d: hands one TV screen frame (BGRA, `stride` bytes per row) to the output's SEL_OUT_VIDEO_FRAME hook. Returns 1
 * when a live video stream took it. While frames go to a stream the TV frames are not delayed (the stream stamps them
 * at its audio frontier). NULL bgra ends that: the delay comes back and the hook is not called. Any thread. */
int sel_engine_tv_frame(sel_engine* e, const void* bgra, uint32_t w, uint32_t h, uint32_t stride);
/* I1390d: the output's live video stream URL (SEL_OUT_STREAM_URL); 1 when live, else 0 and out = "". */
int sel_engine_tv_stream_url(sel_engine* e, char* out, size_t cap);
/* An output that plays voices itself (SEL_OUT_VOICE_BACKEND) hands its backend here before the song starts;
 * the replayer's voice calls then reach it instead of the mixer. NULL restores the mixer. */
void sel_engine_set_voice_sink(sel_engine* e, const sel_voices* sink);

/* Routing table (I121). The sink is used only when the replayer is VOICE kind (voice_count > 0) and
 * voice_count <= the output's SEL_OUT_VOICE_MAX (0: no limit; the Paula outputs say 4); else the mixer. */
/* HW kind (I219) gets SEL_ROUTE_HANDOVER: the replayer owns the sound hardware, the output is handed over to it. */
enum { SEL_ROUTE_MIXER = 0, SEL_ROUTE_DIRECT = 1, SEL_ROUTE_HANDOVER = 2 };
uint32_t sel_engine_route(uint32_t kind, uint32_t voice_count, int has_sink, uint32_t voice_max);
/* sel_engine_route for a VOICE or RENDER replayer (kind from voice_count). */
uint32_t sel_engine_voice_route(uint32_t voice_count, int has_sink, uint32_t voice_max);
/* Output handover (I219). Before a HW-kind song starts the engine calls fn(ctx, 1): the app closes its output so
 * the replayer can take the hardware. Before the next non-HW song starts it calls fn(ctx, 0): the app reopens the
 * output and sets its source again; fn returns 1 on success. While the output is handed over, sel_engine_pump
 * runs sel_engine_render itself by the wall clock, so position, pause and end of song keep working. */
typedef int (*sel_engine_handover_fn)(void* ctx, uint32_t release);
void sel_engine_set_handover(sel_engine* e, sel_engine_handover_fn fn, void* ctx);
/* Output flush (I1039). After a user song change (open, seek, subsong, previous, restart) has started, the engine calls
 * fn(ctx) on the pump thread: the app passes it to the open output's OUT_FLUSH, so audio queued ahead of the device is
 * dropped and the change is heard at once. Gapless song ends do not flush. */
typedef void (*sel_engine_flush_fn)(void* ctx);
void sel_engine_set_flush(sel_engine* e, sel_engine_flush_fn fn, void* ctx);
/* Output swap (I532, design section 5). A song routed to the mixer needs a PCM sink; when the open output only
 * plays voices (SEL_OUT_VOICES, Paula) it would discard the PCM. Before such a song starts the engine picks a PCM
 * output (ahi when the machine lists it, else paula14) and calls fn(ctx, id): the app closes its output, opens `id`
 * at that output's rate (sel_engine_set_mix), sets the source, and returns 1. A song routed to the voice sink
 * directly swaps back to the original output the same way. Never called without a callback. */
typedef int (*sel_engine_output_switch_fn)(void* ctx, const char* id);
void sel_engine_set_output_switch(sel_engine* e, sel_engine_output_switch_fn fn, void* ctx);
/* 1 while the output is handed over to a HW-kind replayer. */
uint32_t sel_engine_handed_over(const sel_engine* e);
/* A clockless run (null or wav output, scripted time) has no wall time: its shell calls sel_engine_set_hw_stepped(e, 1) once, then
 * sel_engine_hw_step(e, frames) each turn with the frames an output would have pulled, so a handed-over song advances with the
 * script's time like a normal one. While stepped, sel_engine_pump no longer renders by the wall clock. */
void sel_engine_set_hw_stepped(sel_engine* e, int stepped);
void sel_engine_hw_step(sel_engine* e, uint32_t frames);
/* Where the song started last went: 1 = the output's voice sink, 0 = the mixer. */
uint32_t sel_engine_routed_direct(const sel_engine* e);

/* LED filter on/off and stereo width percent (0 mono, 100 unchanged), applied
 * to the mixed output before the DSP chain (I127, I128). Call before the
 * audio thread renders. Both stages are bypassed while the output is real
 * Paula: the Paula output calls sel_engine_set_paula_output(e, 1). */
void sel_engine_set_stage(sel_engine* e, uint32_t led_on, uint32_t width_percent);
void sel_engine_set_paula_output(sel_engine* e, uint32_t on);

/* Per-song replayer options, "plugin.key=value,..." (D-M2-8): beats the global pref rp.config. They live in
 * the library DB (sticker rp.config of the song key, sel_library_song_config_set) and are read at OPEN (I170). */

/* Why the last PLAYLIST_IMPORT / PLAYLIST_ADD_FOLDER failed (sel_engine_stats.pl_fail_reason, I652e). */
enum { SEL_PLFAIL_NONE = 0, SEL_PLFAIL_UNREADABLE = 1, SEL_PLFAIL_BUSY = 2, SEL_PLFAIL_OTHER = 3 };

#define SEL_STATS_SEARCH_SRC 16u /* sources whose search time sel_engine_stats lists (I1044) */

typedef struct sel_engine_stats {
    uint32_t ticks;        /* replayer ticks run */
    uint32_t voice_ops;    /* calls through the voices API */
    uint32_t mixed_frames; /* frames mixed */
    const char* replayer;            /* name of the open song's replayer, NULL: none */
    uint32_t render_kind;            /* 1: the replayer renders itself (no ticks, no voices) */
    uint32_t replayer_render_calls;  /* RP_RENDER calls (RENDER kind) */
    uint32_t rendered_frames;        /* frames RP_RENDER produced (RENDER kind) */
    uint32_t seek_path;           /* last SEEK: 0 none, 1 native (RP_SEEK), 2 restart-and-skip */
    uint32_t seek_skipped_frames; /* frames the last restart-and-skip ran through */
    uint32_t songs_opened;        /* songs started by OPEN or the queue (T19) */
    uint32_t dup_redirects;       /* OPENs that played another source of the same md5 than the one asked for (I184 sentinel) */
    const char* dup_played;       /* key of the file the last redirected OPEN read, "" when none (I184) */
    uint32_t archive_unpacks;     /* OPENs that played the module inside an archive (I405 sentinel) */
    uint32_t source_searches;    /* SOURCE_SEARCH runs started (STAT_SOURCE_SEARCHES, I406a) */
    uint32_t source_pins;        /* I406b: search hits handed to the library by play, queue, playlist add or SOURCE_PIN */
    uint32_t pin_rows;           /* I406b: rows the library job thread wrote for those pins */
    uint32_t search_worker_runs; /* of those, runs that executed off the command thread (I782) */
    uint32_t search_peak;        /* I1044: most source searches in flight at once (the fan-out runs in parallel when > 1) */
    uint32_t search_wall_ms;     /* I1044: first launch to last landing of the latest fan-out */
    uint32_t search_src_n;       /* I1044: sources of the current query that answered or failed, with their own wall time */
    const char* search_src_id[SEL_STATS_SEARCH_SRC];
    uint32_t search_src_ms[SEL_STATS_SEARCH_SRC];
    uint32_t search_src_at_ms[SEL_STATS_SEARCH_SRC]; /* I1231: fan-out start to that section's hits on screen (first hit = done) */
    uint32_t search_src_hits[SEL_STATS_SEARCH_SRC];  /* I1231: hits of that section */
    uint32_t search_catalogue_groups; /* I1231: grouped catalogue searches (one library request for every synced section) */
    uint32_t search_cache_hits;       /* I1231b: live search sections shown from the result cache before the network answered */
    const char* archive_member;   /* name of the member the last such OPEN played, "" when none */
    uint32_t hash_files;          /* local files the idle md5 pass finished (I184b, sel_hash_stats) */
    uint32_t hash_chunks;         /* file reads of the pass: without threads one chunk per idle tick */
    uint32_t hash_tick_max;       /* most bytes one idle tick read (without threads <= SEL_HASH_CHUNK) */
    uint32_t scrobble_due;        /* SCROBBLE_DUE events the engine emitted (T95 sentinel) */
    uint32_t sample_plays;        /* SAMPLE_PLAY commands taken (DUI-P4-12 sentinel) */
    uint32_t sample_frames;       /* frames of audition samples the audio thread mixed (DUI-P4-12) */
    uint32_t history_writes;      /* history rows the engine wrote on song end or skip (T78 sentinel) */
    uint32_t meta_fills;          /* I1314a: song rows whose empty title/author/length were filled from the player at play time */
    uint32_t skip_excluded;       /* skip-flagged rows the random order left out (T78 flags sentinel) */
    uint32_t analyse_jobs;        /* ANALYSE jobs that stored a gain (I187 sentinel, T89) */
    uint32_t analyse_speed;       /* last ANALYSE job: audio seconds rendered per CPU second (x real time) */
    int32_t analyse_lufs_cdb;     /* last ANALYSE job: integrated loudness in centi-LUFS (the RMS fallback when ungated) */
    int32_t analyse_gain_cdb;     /* last ANALYSE job: gain stored in the library, centi-dB */
    int32_t analyse_peak_cdb;     /* last ANALYSE job: sample peak in centi-dBFS */
    uint32_t analyse_gated;       /* last ANALYSE job: 1 = R128 gated result, 0 = RMS+peak fallback */
    uint32_t cue_sets;            /* CUE_SET rows stored (I175 sentinel) */
    uint32_t cue_gotos;           /* CUE_GOTO seeks made (I175 sentinel) */
    uint32_t home_item_shelves;   /* I678j sentinel: Home item shelves (quick access, recents, albums, playlists) the engine sent */
    uint32_t home_rows;           /* entries the home view source built: plays + albums to resume + new this week (I191 sentinel) */
    uint32_t folder_view_rows;    /* rows the folders view source built from the library tree (I179 sentinel) */
    uint32_t hidden_read_drops;   /* I1091: Home/Folders answers that landed while another source was shown and were not written (sentinel) */
    uint32_t lists_syncs;         /* I1234: PLAYLISTS_ONLY source syncs the Playlists view queued, due by time or by a missing group folder (sentinel) */
    uint32_t lib_reads_applied;   /* I829: posted library reads (home, search, folders) whose answer the pump applied */
    uint32_t lib_writes_done;     /* I906f: queued library writes whose done callback the pump ran (sentinel that the write queue ran) */
    uint32_t stats_queries;       /* STATS_SHOW queries run against the stats views (I192 sentinel) */
    uint32_t panel_loads;         /* module info panel lookups made in the library (I185 sentinel) */
    uint32_t panel_clears;        /* I1388 sentinel: shown panel rows blanked, once per opened song */
    uint32_t panel_reads;         /* panel reads that landed and were published (I906d sentinel) */
    uint32_t vote_reads;          /* view vote count reads that landed (I906g sentinel) */
    uint32_t play_meta_reads;     /* song-start reads (best source, config, loudness) that landed (I906g sentinel) */
    uint32_t open_unpack_reads;   /* I1415: song-start reads that unpacked a folder archive (the pump only starts the replayer) */
    uint32_t open_fetch_reads;    /* I1225: remote song files the song-start read fetched into the cache off the pump (sentinel) */
    uint32_t open_fetch_ms_max;   /* I1225: longest remote-file fetch run on the pump thread inside an open, ms (0 after the fix on a cold cache) */
    uint32_t open_rp_ms_max;      /* I1225: longest replayer open (RP_OPEN) on the pump thread, ms */
    uint32_t open_prepare_ms_max; /* I1225: longest whole slot prepare (read, probe, open, start) on the pump thread, ms */
    uint32_t art_reads;           /* view artwork id batches that landed (I906d sentinel) */
    uint32_t group_reads;         /* queue group reads that landed (I906e sentinel) */
    uint32_t text_reads;          /* song text batches (title, group, metadata) read off the pump that landed (I906e sentinel) */
    uint32_t playlist_reloads;    /* I1082e sentinel: folder reloads the pump posted for a playlist_keys_take made on the UI thread */
    uint32_t total_reads;         /* catalogue song counts read off the pump that landed (I936 sentinel) */
    uint32_t lyric_fetches;       /* DEViLBOX lyrics requests queued, none for a song with a .lrc or a message (I193 sentinel) */
    uint32_t folder_ops;          /* FOLDER_ADD/MOVE/DEL and PLAYLIST_MOVE run against the library (I178 sentinel) */
    uint32_t import_runs;         /* PLAYLIST_IMPORT files parsed and appended (I652c sentinel) */
    uint32_t import_added;        /* songs the last PLAYLIST_IMPORT appended */
    uint32_t expand_runs;         /* I285v: playlist search hits turned into a playlist (sentinel) */
    uint32_t expand_id;           /* I285v: database id of the playlist the last one made */
    uint32_t addf_runs;           /* PLAYLIST_ADD_FOLDER scans finished and appended (I652d sentinel) */
    uint32_t lib_publishes;       /* I1077c sentinel: library_serial publishes made from the store write generation */
    uint32_t lib_models_followed; /* I1077c sentinel: times the engine models were read again after a publish */
    uint32_t addf_added;          /* songs the last PLAYLIST_ADD_FOLDER appended */
    uint32_t stream_adds;         /* STREAM_ADD URLs saved to the Streams playlist (I725a sentinel) */
    uint32_t pl_fail_runs;        /* PLAYLIST_IMPORT / PLAYLIST_ADD_FOLDER runs that failed (I652e) */
    uint32_t pl_fail_reason;      /* SEL_PLFAIL_* of the last failed run */
    uint32_t songs_runs;          /* SONGS_* bulk verbs that ran (I632b sentinel) */
    uint32_t songs_done;          /* songs the last SONGS_* verb handled (the count the toast shows) */
    uint32_t songs_skipped;       /* rows the last SONGS_* verb skipped because they name no song (group, folder, heading, divider)
                                   * (I632b2) */
    uint32_t songs_stale;         /* SONGS_* verbs refused because the list version moved */
    uint32_t context_plays;       /* PLAY_CONTEXT verbs that started a song (I994a sentinel) */
    uint32_t songs_collection_opens; /* I994b: SONGS_* / PLAY_CONTEXT verbs that bound list=collection */
    uint32_t songs_hits_opens;    /* I994b: ... that bound list=hits */
    uint32_t context_random_starts; /* PLAY_CONTEXT calls whose start row the engine picked (I994c sentinel) */
    uint32_t context_rows;        /* context rows PLAY_CONTEXT inserted, summed over all runs */
    uint32_t import_missing;      /* entries of the last PLAYLIST_IMPORT whose file does not exist */
    uint32_t sticker_ops;         /* STICKER_* commands run against the library (I176 sentinel) */
    uint32_t links_parsed;        /* share links OPEN parsed (I180 sentinel) */
    uint32_t links_made;          /* share links SHARE wrote (I180 sentinel) */
    uint32_t sources_listed;      /* SOURCES rows the engine queued for the UI (I546 sentinel) */
    uint32_t sources_rows;        /* rows of the last SOURCES reply; sources_listed sums every republish (I1077c) */
    uint32_t lib_touch_calls;   /* LIBRARY_TOUCH commands applied (I678c sentinel: Recents order has a written opened time) */
    uint32_t collection_opens;  /* COLLECTION_OPEN commands applied (I678e sentinel: a collection page was opened through the engine) */
    uint32_t drill_rows;        /* I790 sentinel: source drill rows emitted by the library over all pages built */
    uint32_t collection_queries; /* I678f sentinel: collection page lists (songs or shelf) that reached the library */
    uint32_t collection_views;   /* I994d2 sentinel: COLLECTION_VIEW commands applied */
    uint32_t collection_orders;  /* I994d1 sentinel: collection page orders built (one per song list page build) */
    uint32_t lib_deferred;        /* I782 sentinel: library requests refused because the library was busy and the caller asked not to wait */
    uint32_t library_items_calls; /* sel_engine_library_items calls that reached the library (I678a sentinel) */
    uint32_t evt_dropped;         /* events dropped because the event queue was full (I546 sentinel) */
    uint32_t radio_appends;       /* songs RADIO appended to the queue (I186 sentinel) */
    uint32_t radio_min_ahead;     /* fewest songs queued after the playing one after a radio top-up, 0xFFFFFFFF before RADIO (I186) */
    uint32_t net_cancels;         /* URL fetches abandoned because a newer STOP or OPEN arrived (I195a sentinel) */
    uint32_t net_cancel_lost;     /* cancels lost to the send/pump race; must be 0 (I195c sentinel) */
    uint32_t rating_pushes;       /* ratings DEViLBOX accepted (PUT or DELETE) since the process started (I173 sentinel) */
    uint32_t rating_batches;      /* rating batch read requests sent (I173 sentinel) */
    uint32_t vote_posts;          /* votes the HippoPlayer service accepted since the process started (I174, T80 sentinel) */
    uint32_t rating_pending;      /* ratings in the library not yet on DEViLBOX (I173) */
    uint32_t library_searches;    /* queries sent to the library worker (T64) */
    uint32_t library_fts_queries; /* of those, queries the FTS5 index served (T64) */
    uint32_t result_count;         /* keys held by the last query result (T64, T65) */
    uint32_t rp_mute_calls;       /* RP_MUTE calls the engine made for the open song (MPS-2 sentinel) */
    uint32_t rp_cfg_applied;      /* starts of the open song that applied the replayer's configuration (RP_CFG_APPLIED, MPS-1) */
    uint32_t rp_config_applied;   /* replayer option values answered by the rp.config pref or the song override (T61) */
    uint32_t undo_depth, redo_depth; /* queue edits that UNDO / REDO can step over (T28) */
    uint32_t dsp_blocks;             /* render blocks that ran at least one DSP plugin (T47) */
    uint32_t xfade_frames;           /* frames mixed with two songs at once (T44) */
    uint32_t slots_mixed;            /* most songs mixed at once so far */
    uint32_t out_latency_ms;         /* the open output's real latency (SEL_OUT_LATENCY_QUERY), 0 without one (I1042) */
    uint32_t viz_delay_blocks;       /* blocks the visual frames are held back: out_latency_ms / 20 ms (I1042 sentinel) */
    uint32_t mixed_path;             /* 1: the engine mixes, 0: the output owns voices */
    uint32_t mutes;                  /* mute mask changes (MUTE, SOLO) (T39) */
    uint32_t fades;                  /* end fades started (loop count, max length) (T39) */
    uint32_t crossfeed_on;           /* 1: the crossfeed DSP is in the chain (T39) */
    uint32_t sleep_armed;            /* 1: a sleep timer is counting down (T39) */
    uint32_t led_on, led_frames, led_cutoff_hz;       /* LED filter state, frames filtered, designed -3 dB point (T53) */
    uint32_t width_percent, width_frames, width_mono; /* stereo width, frames processed, 1: width 0 (T53) */
    const char* loudness_source;  /* "off", "none" (no gain known) or "stored" or "provisional" (library gain applied), "leveler" (auto mode, adaptive) (T90, I189, I190) */
    uint32_t loudness_gain_q16;   /* the 16.16 gain in force; 65536 when none */
    uint32_t limiter_hits;        /* frames the -1 dBFS limiter reduced */
    uint32_t loudness_frames;     /* frames that ran through the gain stage (sentinel) */
    uint32_t leveler_frames;      /* frames the adaptive leveler measured and scaled (sentinel of I190) */
    uint32_t leveler_writes;      /* provisional gains the leveler wrote back to the library (I190) */
    uint32_t hw_handovers;        /* times the output was handed over to a HW-kind replayer (I219) */
    uint32_t hw_starts;           /* HW-kind RP_START calls that succeeded (sentinel of I219) */
    uint32_t sysfile_missing_reports; /* I710ga4: system_file_missing errors reported (RP_OPEN not called) */
    uint32_t sysfile_fetches;     /* background downloads requested (one per name per session) */
    uint32_t sysfile_installed;   /* files that landed (download or SYSFILE_INSTALL) */
    uint32_t sysfile_reopens;     /* waiting songs re-opened after their file landed */
    uint32_t sysfile_state;       /* SEL_SYSF_ST_* of the waiting song */
    uint32_t yt_chapters;         /* I285o3: chapters the source handed over for the last song that had any (sentinel) */
    uint32_t tv_delay_blocks;     /* I1390b2: the TV reader's delay in 20 ms blocks (at most viz_delay_blocks) */
} sel_engine_stats;
void sel_engine_stats_get(const sel_engine* e, sel_engine_stats* out);
/* Key `i` of the last LIBRARY_SEARCH, PLAY_QUERY or QUEUE_ADD_QUERY result (byte order of the key), NULL past the end. */
const char* sel_engine_result_key(const sel_engine* e, uint32_t i);

/* The name of a sel_view_style value ("regular", "tree", "drilldown", "grid", "coverflow", "compact"); "unknown" otherwise. */
const char* sel_view_style_label(uint32_t style);
/* "queue", "browse" or "query" for a sel_view_source value; "unknown" otherwise. */
const char* sel_view_source_label(uint32_t source);
/* Key of the song under the cursor in the queue or query list, or the path of the file row under the cursor in
 * the browse listing (joined with the platform's path rules); NULL on a directory or node row or an empty list.
 * The browse path stays valid until the next call. */
const char* sel_engine_view_cursor_key(sel_engine* e);
/* Path of the song on visible view row `row` (index into view.rows) written to out; 0 on a non-song row or a path that does not fit. */
int sel_engine_view_row_path(sel_engine* e, uint32_t row, char* out, size_t cap);
/* I608: the sidebar Your Library list. One saved playlist: its id and display name. */
typedef struct sel_engine_library_item {
    uint32_t id;
    char name[96];
    uint32_t added; /* I611: creation order (ids grow with each new playlist), larger is newer */
    char creator[96]; /* I611: who made it, per kind (I678c): playlist the owner, album its artist, artist/composer/source the name */
    /* I678a: the fields of the mixed Your Library list (sel_engine_library_items); the playlist-only call leaves them zero. */
    uint32_t kind;        /* SEL_LIB_ITEM_* (include/selecta/library_item.h) */
    char key[96];         /* stable id a click routes on: playlist id, album id, artist name, composer canon, source id, pinned key */
    char sub[96];         /* raw subtitle data (the album artist); the text is built by sel_uim_library_item_subtitle */
    uint32_t songs;       /* songs inside */
    uint32_t last_played; /* epoch seconds of the newest play of anything inside, 0 never */
    uint32_t opened;      /* I678c: epoch seconds the item page was last opened, 0 never; Recents orders by the newer of this and last_played */
    uint32_t art_id;      /* albums.id of the cover, 0 none */
    int pinned;           /* 1: Liked Songs, Recently Played, Local Files */
    char format[16];      /* I691c: majority format of the songs inside (representative extension), "" none */
} sel_engine_library_item;
/* I678a: the whole Your Library list of the kinds in `kind_mask` (SEL_LIB_ITEM_BIT): pinned rows, playlists, albums, artists,
 * composers, sources. Fills out[0..max) from row `offset`, returns the rows written (0 without a library); *total (when not NULL)
 * is the row count of the whole list for paging. Source rows carry the registry display name. */
uint32_t sel_engine_library_items(sel_engine* e, uint32_t kind_mask, uint32_t offset, sel_engine_library_item* out, uint32_t max,
                                  uint32_t* total);
/* I787: the same list read off the calling thread. _post starts one read of `kind_mask` (rows from 0, at most `max`) and returns 1,
 * or 0 when a read is already in flight or there is no library. _busy: 1 from a post until its result is taken. _take: when the
 * result is ready, copies at most `max` rows to out, writes the mask it answered, the row count and the whole-list total, frees
 * the job and returns 1; else returns 0 at once. A read the library failed (busy, out of memory) frees the job, logs
 * `library_items_read_failed rc <code>` and returns -1 with n 0: the caller keeps the list it shows (MAC-SIDEBAR-FLASH). out NULL discards the result. Without a thread (Amiga) _post answers in its own call. The draw path never
 * waits: it posts, keeps the old list, and takes the result on a later frame. */
int sel_engine_library_items_post(sel_engine* e, uint32_t kind_mask, uint32_t max);
/* I1551: the same read kept to the rows whose name holds `match` (ASCII case-insensitive, NULL or "" = every row; up to 63 bytes),
 * matched in the library query so a filter reaches rows past the first `max` of a big kind. */
int sel_engine_library_items_post_match(sel_engine* e, uint32_t kind_mask, uint32_t max, const char* match);
/* B39-REGRESSION-8C4F: ends the posted read early; it then answers as a failed read (take returns -1). Posting thread only. */
void sel_engine_library_items_cancel(sel_engine* e);
int sel_engine_library_items_busy(sel_engine* e);
int sel_engine_library_items_ready(sel_engine* e); /* 1: the posted read has answered and the next take returns it */
int sel_engine_library_items_take(sel_engine* e, uint32_t* kind_mask, sel_engine_library_item* out, uint32_t max, uint32_t* n,
                                  uint32_t* total);
/* I633: the song keys of saved playlist `id` in position order into out as "key\0key\0...\0\0"; returns how many. */
/* I961c: the song keys of playlist `id` as a posted read. _post starts it (0: slot busy, no library or no memory), _busy says a read is in
 * flight or waiting to be taken, _take collects it once ready (returns 0 while running): *id the playlist it was read for, `out` the keys
 * (NUL separated, then NUL), *n their count, *ok 0 on a library error. The UI thread never waits on the library for it. */
int sel_engine_playlist_keys_post(sel_engine* e, uint32_t id, size_t cap);
int sel_engine_playlist_keys_busy(sel_engine* e);
int sel_engine_playlist_keys_take(sel_engine* e, uint32_t* id, char* out, size_t cap, uint32_t* n, int* ok);
/* DUI-P4-18: the catalogue title of the song at `ref` (path or key) into out; 1 when it has one, else 0 (callers fall back to the file name). */
/* I906e: cached song text for the desktop UI, never a library call on the caller. 1: text in out; 0: the song has none; -1: pending (the
 * read is queued; sel_engine_song_text_generation moves when it lands). Kinds: title, metadata (NUL separated). */
enum { SEL_SONG_TEXT_TITLE = 0, SEL_SONG_TEXT_META = 1, SEL_SONG_TEXT_GROUP = 2, SEL_SONG_TEXT_KINDS = 3 }; /* I1416e: GROUP = the song_group text (album, else source) */
/* I906e: the Queue page album groups of the whole queue in one posted read keyed by `key` (the UI's queue hash). 1: ready, *pool holds the
 * NUL separated names and (*name)[i] is the offset+1 of entry i's name, 0 for none; -1: pending (sel_engine_song_text_generation moves when it
 * lands); 0: no library. The arrays belong to the engine until the next call. */
int sel_engine_queue_groups(sel_engine* e, uint32_t key, const char** pool, const uint32_t** name);
int sel_engine_song_text(sel_engine* e, uint32_t kind, const char* ref, char* out, size_t cap);
uint32_t sel_engine_song_text_generation(const sel_engine* e);
/* I1522-YTNAME2: the name a queued song shows, for every UI's Up Next and queue rows: the cached catalogue title of a source key (youtube:<id>,
 * any path not starting with '/'), else the name after the last '/' or ':' (extension kept, not tidied). 1: the title; 0: the file name;
 * -1: the file name while the title read is pending (sel_engine_song_text_generation moves when it lands). e NULL: the file name. */
int sel_engine_queue_name(sel_engine* e, const char* path, char* out, size_t cap);
int sel_engine_song_title(sel_engine* e, const char* ref, char* out, size_t cap);
/* I258: the Queue page group of the song at `ref`: its album, else its source, into out; 1 when the song is catalogued, else 0 and out empty. */
int sel_engine_song_group(sel_engine* e, const char* ref, char* out, size_t cap);
/* I678h3: the artist, album, album id (decimal) and first composer canon of the song at `ref` into out as four NUL terminated strings (empty when absent); 1 when catalogued. A track row links to those pages with them. */
int sel_engine_song_meta(sel_engine* e, const char* ref, char* out, size_t cap);
/* I782: title, artist, album and album id of many songs in ONE library request. keys = song keys, each NUL terminated, then "\0"; out gets,
 * per key, "title\0artist\0album\0album id\0year\0group\0" (empty strings when absent; year "" when unknown, group = the publisher,
 * I1521a-DRILLCOL: a drill or collection song row's Year and Group columns); *done = songs written. 0 when the library is busy (see
 * sel_engine_lib_nowait) or the request failed: the caller keeps what it has and asks again. */
int sel_engine_song_briefs(sel_engine* e, const char* keys, char* out, size_t cap, uint32_t* done);
/* I948a: song_briefs as a posted read, one in flight at a time (the items-slot pattern). Post copies the keys (NUL separated rows,
 * keys_len bytes without the final NUL); take copies the answer when it is ready (1) and tells whether the read ran (*ok) and how many
 * songs it filled (*done). busy is 1 from post until take. */
int sel_engine_song_briefs_post(sel_engine* e, const char* keys, size_t keys_len, size_t cap);
int sel_engine_song_briefs_busy(sel_engine* e);
int sel_engine_song_briefs_take(sel_engine* e, char* out, size_t cap, uint32_t* done, int* ok);
/* I782: library requests of the calling thread fail at once instead of waiting behind a sync or another job (the draw path reads cached
 * models and asks again next frame). Returns the previous setting. sel_engine_lib_deferred counts the requests refused this way. */
int sel_engine_lib_nowait(int on);
/* I961: names the call site of the next library requests for the watched-wait attribution (see sel_library_site); returns the previous tag. */
const char* sel_engine_lib_site(const char* tag);
uint32_t sel_engine_lib_deferred(void);

/* Fills `frames` stereo frames: the open song's mix while PLAYING, else
 * silence. Counts calls. Never allocates. */
/* Marks the calling thread as the audio thread (call it from the output's
 * pull callback on its first run). Debug builds then assert that
 * sel_engine_render runs only there and send/pump/destroy never do. */
void sel_engine_mark_audio_thread(sel_engine* e);
/* Clears the mark: the output now renders from the pump on the calling thread (the CoreAudio AirPlay route
 * path, I1039), so no output thread exists until a pull thread marks itself again. */
void sel_engine_unmark_audio_thread(sel_engine* e);
uint32_t sel_engine_render(sel_engine* e, int16_t* stereo, uint32_t frames);
uint32_t sel_engine_render_calls(const sel_engine* e);
/* The running end fade of the playing song: 1 and its position and length in frames, else 0. */
int sel_engine_fade(const sel_engine* e, uint32_t* pos, uint32_t* total);

/* Tracker pattern data of the open song (RP_TRACKER_INFO / RP_TRACKER_CELLS).
 * Return 0 when no song is open or the replayer has no pattern data. They
 * call the replayer directly: use them only from the thread that owns it
 * (the script driver); there is no audio-thread request path yet. */
int sel_engine_tracker_info(const sel_engine* e, uint32_t order, sel_rp_tracker_info* out);
uint32_t sel_engine_tracker_cells(const sel_engine* e, uint32_t order, uint32_t channel, uint32_t row_lo,
                                  uint32_t row_hi, sel_rp_cell* out, uint32_t cap);

/* Asks for a pattern window: rows row_lo .. row_lo + rows - 1 (at most
 * SEL_PATTERN_ROWS) of the pattern at `order`. Pump thread only. The audio
 * thread answers after its next render call and the following pump publishes
 * the answer in sel_state.pattern (same `seq` as the return value). Returns the
 * request number, or 0 when the previous request is still unanswered (ask
 * again after the next pump). */
/* Sample slot n (1-based) of the open song, for a front end that lists samples (DUI-P4-12). Pump thread only, like
 * the SAMPLE_LIST command. Returns 1 and fills `out`, or 0 when the song has no sample table or the slot is empty;
 * out->count is the number of slots when the song has a table. */
int sel_engine_sample_get(const sel_engine* e, uint32_t n, sel_rp_sample* out);

uint32_t sel_engine_pattern_request(sel_engine* e, uint32_t order, uint32_t row_lo, uint32_t rows);

/* 1 when the engine answers this verb with real behaviour, 0 when it
 * replies ERROR not_implemented. The ratchet (T8) counts the zeros. */
int sel_engine_cmd_implemented(uint32_t cmd_id);

/* The id a UI_SWITCH command asked for (UI or socket line): copied to id and cleared; 0 when none is pending. The
 * engine owns no UI, so the shell takes the request after a pump and switches (apps/selecta ui_switch). */
/* The view styles the active UI offers (its SEL_UI_VIEW_STYLES mask); VIEW_STYLE names outside it are refused with
 * ERROR unsupported_style. Default SEL_VIEW_STYLES_CLASSIC; the shell sets it when a UI opens or replaces the primary. */
void sel_engine_set_ui_view_styles(sel_engine* e, uint32_t mask);
int sel_engine_take_ui_switch(sel_engine* e, char* id, size_t cap);
/* 1 once after a QUIT command (inside BEGIN: after END); the shell then ends its run as if the primary UI returned -1. */
int sel_engine_take_quit(sel_engine* e);
/* 1 while a BEGIN is open (the ARexx port ends it at close, plan M4-AX section 5). */
int sel_engine_in_batch(const sel_engine* e);

/* I1544b: jam party guest server hooks (design thoughts/shared/designs/2026-12-05-i1543-jam-party.md section 3) for the host that owns
 * sel_jam_http and pumps sel_jam_http_poll on the engine thread between pumps (the way the cast hosts pump cast_http). The live play
 * queue with room for one more song, and *from = the first waiting position (playing index + 1, 0 when nothing plays). */
struct sel_queue* sel_engine_jam_queue(sel_engine* e, uint32_t* from);
/* After a guest add or a host kick changed the queue: QUEUE_CHANGED, like every other queue edit. */
void sel_engine_jam_changed(sel_engine* e);
/* I1544d: the engine-owned jam session (JAM_START/JAM_END/JAM_KICK change it). NULL never; read jam->active. */
struct sel_jam* sel_engine_jam(sel_engine* e);
/* Join URL the shell glue set while the guest server listens; "" when none (no session, no LAN address, port busy). */
const char* sel_engine_jam_url(const sel_engine* e);
void sel_engine_jam_set_url(sel_engine* e, const char* url);
/* I1543b Jam follower (design 2026-12-05-i1543-jam-party.md section 6). A UI asks to join with the host's link
 * (selecta://jam/<ip>:<port>/<token>, or "<ip>:<port>/<token>") or to leave with NULL/""; the shell glue
 * (plugins/shared/jam/jam_host.c) takes the request on its turn and publishes the state the UIs read. */
#define SEL_JAM_FOLLOW_OFF 0         /* not following */
#define SEL_JAM_FOLLOW_ON 1          /* following: playing the host's song in sync */
#define SEL_JAM_FOLLOW_UNAVAILABLE 2 /* following, but this song is "Not available here" (local file, no player): silent */
#define SEL_JAM_FOLLOW_FAILED 3      /* join failed or the host went away; own queue is back */
void sel_engine_jam_follow(sel_engine* e, const char* link);
int sel_engine_jam_follow_state(const sel_engine* e, const char** host); /* SEL_JAM_FOLLOW_*, host = "ip:port" */
const char* sel_engine_jam_link(const sel_engine* e);                    /* host: the follower link, "" none */
/* Glue side. */
int sel_engine_jam_follow_take(sel_engine* e, char* link, size_t cap);
void sel_engine_jam_follow_set_state(sel_engine* e, int state, const char* host);
void sel_engine_jam_set_link(sel_engine* e, const char* link);
void sel_engine_jam_follow_open(sel_engine* e, const char* key);
void sel_engine_jam_follow_seek(sel_engine* e, uint32_t pos_ms);
void sel_engine_jam_follow_subsong(sel_engine* e, uint32_t sub);
void sel_engine_jam_follow_stop(sel_engine* e);
void sel_engine_jam_follow_pause(sel_engine* e, int on); /* I1543c: the host paused (1) or resumed (0) */
int sel_engine_jam_queue_replace(sel_engine* e, const char* paths, uint32_t n);
/* 1 when jam guests may search and add from source `source_id`: a remote source with a search hook that is enabled and
 * configured; never local files. */
int sel_engine_jam_allowed(sel_engine* e, const char* source_id);
/* Runs that source's search into `sink` on the calling thread (blocking). Hits delivered, or -1 when not allowed. */
struct sel_search_sink;
int sel_engine_jam_search(sel_engine* e, const char* source_id, const char* query, struct sel_search_sink* sink);

SEL_EXTERN_C_END

#endif /* SELECTA_ENGINE_H */
