/* Engine shell (M0a): transport state, volume, output name, options,
 * batches. Every verb in commands.def reaches dispatch; the ones outside
 * SEL_CMD_IMPLEMENTED answer ERROR not_implemented and are counted by the
 * ratchet test.
 *
 * Songs live in two replayer slots (design doc section 3). The pump thread
 * prepares the idle slot (file read, RP_OPEN, RP_START, every allocation),
 * publishes its index through the swap ring, and the audio thread switches
 * to it at the start of its next render call and hands the old slot back
 * through the return ring; the pump thread then calls RP_CLOSE and frees.
 * The audio thread therefore never opens, closes or allocates a song. The
 * rings are sel_spsc instances of their own: the command ring has the pump
 * thread as its consumer, these two have the audio thread on one end. */
#include <selecta/catalogue.h>
#include <selecta/uimodel/browse.h>
#include <selecta/uimodel/siinfo.h>
#include <selecta/uimodel/viewcmds.h>
#include <selecta/uimodel.h> /* I1481: the SEL_UIM_SEARCH_ACT_* row keys */
#include <selecta/engine.h>
#include <selecta/format_label.h>
#include <selecta/output.h>
#include <selecta/platform.h>
#include <selecta/machine.h>

#include <selecta/plugin.h>
#include <selecta/registry.h>
#include <selecta/ranges.h>
#include <selecta/replayer.h>
#include <selecta/tags.h>
#include <selecta/ui.h>

#include "mixer.h"
#include "claims.h"
#include "seg_guard.h"
#include "collorder.h"
#include "stage.h"
#include "loudness_gain.h"
#include "dsp_chain.h"
#include "timer.h"
#include "pitch_table.h"
#include "xfade_table.h"
#include "history.h"
#include "queue.h"
#include "jam.h"
#include "playlist/playlist.h"
#include "shuffle.h"
#include "local.h"
#include "song_key.h"
#include "sid_chips.h"
#include "songlen.h"
#include "export/export.h"
#include "sources/hippo_net.h"
#include "prefs.h"
#include "view.h"
#include "starcache.h"
#include "../core/pal.h"
#include "../core/count.h"

/* I1082b: bytes of string arguments one queued command may carry; sel_engine_send copies them into its slot. */
#define SEL_CMD_ARENA_BYTES 1024u
#if !defined(__amigaos__) && !defined(AMIGA)
#include <pthread.h>
#include <sched.h>
#define SEL_LI_THREAD 1
#else
#include <proto/dos.h> /* I1223e: GetVar for BBMP_BEEPOLA_DATA, the seg has no usable getenv */
#endif
#include "db.h"
#include "sysfile.h"
#include "cache.h"
#include "support.h"
#include "sysfile_fetch.h"
#include "composer.h"
#include "meta_utf8.h"
#include "xxh32.h"
#include "uadedb.h"
#include "lyrics.h"
#include "devilbox_lyrics.h"
#include "cache.h"
#include "share.h"
#include "stream_open.h"
#include "net/net.h"
#include "archive/archive.h"
#if !defined(SEL_NO_ANALYSE)
#include "loudness.h"
#endif
#include "sources/local_source.h"
#include "sources/hippo_publish.h"
#include "sources/hippo_sync.h"
#include "sources/modland_net.h"
#include "sources/sync_host.h"
#include "source.h"
#include "net/devilbox.h"
#include "net/pi_helper.h"
#include "sources/modland_sync.h"
#include "scheduler.h"
#include "snapshot.h"
#include "spsc.h"
#include "thread.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <ctype.h>
#include <string.h>
#include <time.h>

/* The verbs with real behaviour in M0a. Adding a row here is how a later
 * plan lowers tests/ratchet/unimplemented.txt. */
#define SEL_CMD_IMPLEMENTED(X)                                                                \
    X(STATUS)                                                                                 \
    X(QUIT)                                                                                   \
    X(UI_SWITCH)                                                                              \
    X(PREF_GET)                                                                               \
    X(PREF_SET)                                                                               \
    X(FILTER_LED)                                                                             \
    X(MIX_STEREO_WIDTH)                                                                       \
    X(DSP)                                                                                    \
    X(PLAY)                                                                                   \
    X(PAUSE)                                                                                  \
    X(PAUSE_PLAYBACK)                                                                         \
    X(STOP)                                                                                   \
    X(CANCEL_OPEN)                                                                            \
    X(VOLUME)                                                                                 \
    X(MUTE)                                                                                   \
    X(PITCH)                                                                                  \
    X(TEMPO)                                                                                  \
    X(SOLO)                                                                                   \
    X(OUTPUT)                                                                                 \
    X(SLEEP_TIMER)                                                                            \
    X(ALARM)                                                                                  \
    X(REPEAT)                                                                                 \
    X(OPTION)                                                                                 \
    X(COMMANDS)                                                                               \
    X(EVENTS)                                                                                 \
    X(AUTH) X(IDLE)                                                                           \
    X(TAGTYPES)                                                                               \
    X(BEGIN)                                                                                  \
    X(END)                                                                                    \
    X(OPEN)                                                                                   \
    X(SUBSONG)                                                                                \
    X(NEXT)                                                                                   \
    X(PREV)                                                                                   \
    X(SEEK)                                                                                   \
    X(CHAPTER_NEXT)                                                                           \
    X(CHAPTER_PREV)                                                                           \
    X(QUEUE_ADD)                                                                              \
    X(QUEUE_REMOVE)                                                                           \
    X(JAM_START) X(JAM_END) X(JAM_KICK)                                                       \
    X(SNAPSHOT_QUEUE) X(QUEUE_CHANGES)                                                        \
    X(QUEUE_CLEAR)                                                                            \
    X(QUEUE_MOVE)                                                                             \
    X(QUEUE_SWAP)                                                                             \
    X(UNDO)                                                                                   \
    X(REDO)                                                                                   \
    X(QUEUE_SHUFFLE)                                                                          \
    X(RESHUFFLE)                                                                              \
    X(SHUFFLE)                                                                                \
    X(SCOPE)                                                                                  \
    X(NEXT_ALBUM)                                                                             \
    X(PREV_ALBUM)                                                                             \
    X(PLAYLIST_LOAD)                                                                          \
    X(PLAYLIST_SAVE)                                                                          \
    X(PLAYLIST_PUBLISH)                                                                       \
    X(SAMPLE_LIST)                                                                            \
    X(SAMPLE_EXPORT)                                                                          \
    X(SAMPLE_PLAY)                                                                            \
    X(QUEUE_PLAY_NEXT)                                                                        \
    X(LIBRARY_BROWSE)                                                                         \
    X(LIBRARY_SEARCH)                                                                         \
    X(PLAY_QUERY)                                                                             \
    X(QUEUE_ADD_QUERY)                                                                        \
    X(VIEW_SAVE)                                                                              \
    X(VIEW_SOURCE)                                                                            \
    X(LIBRARY_FETCH)                                                                          \
    X(LIBRARY_SCAN)                                                                           \
    X(LIBRARY_SYNC)                                                                           \
    X(SOURCE_PIN)                                                                             \
    X(SOURCE_SAVE)                                                                            \
    X(SOURCE_LINK)                                                                            \
    X(SOURCE_UNLINK)                                                                          \
    X(SYSFILE_INSTALL)                                                                        \
    X(SYSFILE_RETRY)                                                                          \
    X(SUPPORT_GET)                                                                            \
    X(PI_FIND)                                                                                \
    X(SOURCE_SEARCH)                                                                          \
    X(SOURCES)                                                                                \
    X(LIKE)                                                                                   \
    X(FLAG)                                                                                   \
    X(NOTE)                                                                                   \
    X(RATE) X(VOTE) X(ANALYSE) X(CUE_SET) X(CUE_GOTO) X(SHARE) X(RADIO) X(STICKER_SET) X(STICKER_GET) X(STICKER_DEL) X(STICKER_LIST) \
    X(FOLDER_ADD) X(FOLDER_MOVE) X(FOLDER_DEL) X(PLAYLIST_MOVE) X(PLAYLIST_CREATE) X(STREAM_ADD) X(PLAYLIST_ADD_SONG) X(PLAYLIST_IMPORT) X(PLAYLIST_ADD_FOLDER) X(PLAYLIST_REMOVE_SONG) X(PLAYLIST_PLAY) X(DRILL_RADIO) X(PLAYLIST_RENAME) X(PLAYLIST_DEL) X(LIBRARY_TOUCH) X(COLLECTION_OPEN) X(LIBRARY_REMOVE) X(LIBRARY_CLEAR) \
    X(SONGS_RANGES) X(SONGS_PLAY) X(SONGS_PLAY_NEXT) X(SONGS_QUEUE_ADD) X(PLAY_CONTEXT) X(SONGS_PLAYLIST_ADD) X(SONGS_REMOVE) \
    X(STATS_SHOW) X(STATS_HIDE) X(COMPOSERS_SHOW) X(FORMATS_SHOW) X(COMPOSERS_HIDE) X(COMPOSERS_VIEW) X(COLLECTION_VIEW) X(COLLECTION_TAG) X(COLLECTION_GENRE) \
    X(KEEP)                                                                                   \
    X(VIEW_SHOW)                                                                              \
    X(VIEW_CURSOR)                                                                            \
    X(VIEW_ACTIVATE)                                                                          \
    X(VIEW_WINDOW)                                                                            \
    X(VIEW_STYLE)                                                                             \
    X(VIEW_GROUP)                                                                             \
    X(VIEW_EXPAND)                                                                            \
    X(VIEW_COLLAPSE)                                                                          \
    X(VIEW_DRILL)

#define SEL_SLOT_COUNT 2u
#define SEL_SLOT_NONE 0xFFFFFFFFu
#define SEL_SUBSONG_DEFAULT 0xFFFFFFFFu
/* kinds of song change, shared by begin_song and the deferred request */
#define SEL_BEGIN_OPEN 1u    /* new song: SONG_OPENED */
#define SEL_BEGIN_SUBSONG 2u /* other subsong of the open file: no event */
#define SEL_BEGIN_RESTART 3u /* same song from the start: SEEKED 0 */
#define SEL_BEGIN_SEEK 4u    /* same song, restart-and-skip to a frame: SEEKED frame */
/* PREV inside the first three seconds goes to the previous entry, later restarts */
#define SEL_PREV_RESTART_MS 3000u
#define SEL_SWAP_RING_DEPTH 4u
#define SEL_SILENCE_LEVEL 16 /* |sample| below this counts as silent */
#define SEL_SEEK_PATH_NATIVE 1u
#define SEL_SEEK_PATH_SKIP 2u
/* ids of the internal ring messages (not commands, not in commands.def) */
#define SEL_RING_SWAP 1u
#define SEL_RING_RETURN 2u
#define SEL_DEFERRED_PATH_MAX SEL_OPEN_PATH_MAX
/* I1274: the catalogue rows of the song panel. A STIL entry alone is up to 2048 bytes in the importer (STIL_POOL), so the old 1024 dropped
 * a long STIL note whole (panel_put adds no row that does not fit). */
#define SEL_PANEL_BYTES 4096u
#define SEL_ARCHIVE_MEMBER_NAME_MAX 128u
#define SEL_ERROR_DETAIL_MAX 64
#define SEL_LOG_LINE_MAX 96
/* RESULT lines (COMMANDS, EVENTS, TAGTYPES, STATUS) are copied into a per-engine arena that lives until the event queue
 * is drained at the end of a pump. One line holds at most SEL_RESULT_LINE_MAX bytes. */
#define SEL_RESULT_ARENA_MAX 24576u
#define SEL_RESULT_LINE_MAX 255u
#define SEL_SYNC_QUEUE SEL_SOURCE_MAX /* LIBRARY_SYNCs waiting behind the running sync or scan (I527): one per source,
                                       * so the sync-all banner never loses a source to sync_busy */
#define SEL_SEARCH_HITS_PER_SOURCE 40 /* I1019a: one source's hit cap (today's single-source cap 120 shrinks; a site returns its best first) */
#define SEL_SEARCH_KEY_MAX 256
#define SEL_SEARCH_QUERY_MAX 256
#define SEL_SEARCH_TEXT_MAX 160
#define SEL_SEARCH_ARTIST_MAX 96
#define SEL_SEARCH_FORMAT_MAX SEL_FORMAT_LABEL_MAX /* I1043: the longest label the format table produces; a hit keeps its whole format name */

typedef struct sel_search_hit { /* one SOURCE_SEARCH hit; tags point into the same struct */
    char key[SEL_SEARCH_KEY_MAX];
    char title[SEL_SEARCH_TEXT_MAX];
    char artist[SEL_SEARCH_ARTIST_MAX];
    char format[SEL_SEARCH_FORMAT_MAX];
    char album[SEL_SEARCH_ARTIST_MAX]; /* I285j2: album and duration (seconds, 0 = unknown) of a hit whose source knows them */
    uint32_t duration;
    uint8_t playlist; /* I285k step 2: the hit is a list of songs (format "<Source> playlist"); a pick imports it instead of pinning a song */
    sel_tag tags[10];
} sel_search_hit;
#define SEARCH_ONE_TIMEOUT_MS 70000u /* I285c: a search of ONE named source holds nothing else open; yt-dlp takes 11-15 s and its own helper alarm is 60 s */
#define SEARCH_TIMEOUT_MS 12000u /* safety net: online sources answer in 0.5-2.9 s (I1400), but modules.pl answered after 10-11 s when it worked (I816) */

enum { SEARCH_NONE = 0, SEARCH_QUEUED, SEARCH_RUNNING, SEARCH_DONE, SEARCH_FAILED, SEARCH_NOT_SYNCED }; /* bucket states; NOT_SYNCED (I1053b): a catalogue source with no synced rows */
struct sel_engine;
static int search_queued(const struct sel_engine* e);
#define SEL_SCAN_QUEUE 8u /* LIBRARY_SCAN roots waiting behind the running scan (I506) */

/* Events coalesced inside a batch: the latest value wins, emitted at END. */
#define PENDING_STATE (1u << 0)
#define PENDING_VOLUME (1u << 1)
#define PENDING_OUTPUT (1u << 2)
#define PENDING_OPTION_BASE (1u << 3) /* one bit per option above this */

/* Why a song ended (the SONG_ENDED reason argument). */
typedef enum sel_end_reason { SEL_END_NONE = 0, SEL_END_END, SEL_END_LOOP, SEL_END_MAX_LENGTH, SEL_END_SILENCE } sel_end_reason;
static const char* const k_end_reason_names[] = {"", "end", "loop", "max_length", "silence"};

/* Playback policy state of one song (design section 3, loop detect and fade); audio side. */
typedef struct sel_playpol {
    uint32_t loops_seen;  /* LOOPED ticks seen */
    uint32_t fade_on;     /* a fade is running */
    uint32_t fade_pos;    /* frames faded so far */
    uint32_t fade_total;  /* fade length in frames */
    uint32_t fade_reason; /* sel_end_reason the fade ends with */
    uint32_t reason;      /* sel_end_reason, set with ended */
    uint32_t silent;      /* consecutive silent frames */
} sel_playpol;

typedef struct sel_slot {
    uint32_t busy; /* pump side: the slot holds a song until RP_CLOSE ran */
    void* rp_state;
    const sel_tag* rp_hooks; /* resolved hooks held while rp_state is open, so a scan end keeps the module (I1314b) */
    sel_rp_close_fn rp_close;
    sel_rp_start_fn rp_start;
    sel_rp_tick_fn rp_tick;
    sel_rp_metadata_fn rp_metadata;
    sel_tag meta_out[SEL_META_UTF8_TAGS]; /* I444: SONG_OPENED tags with Latin-1 text converted (slot_meta) */
    char meta_text[SEL_META_UTF8_TEXT];
    sel_rp_seek_fn rp_seek;         /* optional: native seek, else restart-and-skip */
    sel_rp_position_fn rp_position; /* optional: order/row/pattern */
    sel_rp_tracker_info_fn rp_tracker_info;   /* optional: pattern geometry */
    sel_rp_tracker_cells_fn rp_tracker_cells; /* optional: pattern cells */
    sel_rp_sample_get_fn rp_sample_get;       /* optional: sample table (I97) */
    sel_rp_mute_fn rp_mute;                   /* optional, RENDER kind: channel mute */
    sel_rp_set_speed_fn rp_set_speed;         /* optional, RENDER kind: pitch and tempo factors */
    uint32_t applied_pitch, applied_tempo;    /* audio side: factors last handed to rp_set_speed */
    uint32_t rp_mute_calls;                   /* RP_MUTE calls made for this slot (MPS-2 sentinel) */
    uint32_t applied_mute;                    /* audio side: mask last handed to rp_mute */
    uint32_t hw;                              /* 1: HW kind, the replayer drives the sound hardware (I219) */
    sel_rp_hw_pause_fn rp_hw_pause;           /* optional, HW kind */
    sel_rp_hw_release_fn rp_hw_release;       /* optional, HW kind */
    sel_rp_cfg_applied_fn rp_cfg_applied;     /* optional: starts that applied the configuration (MPS-1 sentinel) */
    uint32_t bank_missing;                    /* I1127c: a companion bank of this remote song was on no mirror */
    sel_rp_seekable_fn rp_seekable;           /* optional: 0 = the song cannot be seeked (I434e) */
    sel_rp_hw_poll_fn rp_hw_poll;             /* optional, HW kind: song end flags (I219b) */
    sel_rp_hw_length_fn rp_hw_length;         /* optional, HW kind: catalogue length of the started subsong (I434f) */
    sel_rp_viz_sid_fn rp_viz_sid;             /* optional, HW kind: SID register mirror (I434j) */
    sel_rp_viz_voices_fn rp_viz_voices;       /* optional, HW kind: fills the scope feed itself (I434g) */
    sel_rp_viz_notes_fn rp_viz_notes;         /* optional, RENDER kind: per-voice notes for the note lanes (8c4f) */
    sel_rp_viz_ahead_fn rp_viz_ahead;         /* optional, RENDER kind: upcoming pattern notes, the lanes lookahead (8c4f) */
    uint32_t applied_pause;                   /* audio side: pause state last handed to rp_hw_pause */
    uint32_t pos_order, pos_row, pos_pattern, pos_valid; /* audio side writes after each render */
    sel_rp_render_fn rp_render; /* RENDER kind: the replayer mixes, rp_tick is NULL */
    const char* rp_name;
    uint32_t rp_render_calls;
    uint32_t rendered_frames; /* frames the RENDER replayer produced this subsong */
    sel_rp_info rp_info;
    uint8_t* song_data;
    const char* sid_chip[2]; /* I1521a-HVSCONLINE: SID models from the file's PSID/RSID header (static names), sid_chip_n of them */
    uint32_t sid_chip_n, sid_clock;
    sel_live* stream; /* I195b: live download behind song_data's head, closed after rp_close */
    sel_file_stream* fstream; /* I184d: local file read in pieces behind song_data's head, closed after rp_close */
    uint32_t stream_noted; /* audio side: the first-audio sentinel ran */
    char* path; /* kept for SUBSONG, which reopens the file in the idle slot */
    char* video; /* I285g-2: the song's video URL (heap), NULL when none; published as song.video_url */
    uint32_t subsong;
    char dbl_key[SEL_UADE_KEY_CHARS + 1u]; /* I605: UADE content key of the file, for the song length database */
    uint32_t dbl_state;   /* 0 key not read yet, 1 key valid, 2 unreadable (stream, archive member, missing) */
    uint32_t dbl_sub;     /* subsong + 1 that dbl_ms answers, 0 = not looked up */
    uint32_t dbl_ms;      /* database length of that subsong, 0 = none */
    uint32_t cat_sub;     /* I434f: subsong + 1 that cat_ms answers (catalogue lengths_ms sticker), 0 = not looked up */
    uint32_t cat_ms;      /* catalogue length of that subsong, 0 = none */
    uint32_t cat_retry;   /* subsong + 1 whose sticker read met a busy library; lib_reads_collect asks again, 0 = none */
    sel_mixer mixer;
    sel_scheduler sched;
    uint32_t frames_left; /* frames of the current tick still to mix */
    uint32_t ticks;
    uint32_t song_frames; /* frames mixed since the subsong started */
    uint32_t pos_emitted; /* whole seconds last reported */
    uint32_t last_tick;   /* the current tick carries SEL_TICK_ENDED */
    uint32_t ended;       /* set by render, reported by the next pump */
    uint32_t reported;    /* pump side: SONG_ENDED was emitted for this song */
    uint32_t scrobbled;   /* pump side: SCROBBLE_DUE was emitted for this song (I177) */
    sel_playpol pol;      /* loop count, fade and silence state of this song */
    uint32_t loud_active;      /* loudness gain applies to this song (I189a); set by prepare_slot before the swap */
    uint32_t loud_gain_q16;    /* this song's gain, 16.16 */
    const char* loud_source;   /* "off", "none", "stored", "provisional" or "leveler" */
    uint32_t lev_on;           /* auto mode, no gain known: the adaptive leveler runs on this slot (I190) */
    uint32_t lev_done;         /* the leveler's estimate was written back (command thread) */
    sel_leveler lev;           /* audio thread writes; the command thread reads it once the slot is returned */
} sel_slot;

/* I829: one library read the command thread posts instead of waiting on (home, search, folders). The same post-and-take
 * life as the I787 Your Library read: state 0 idle, 1 running, 2 answer ready (written with __atomic ops; the thread
 * publishes its answer before it stores 2). A post while one runs sets `again`: the pump starts one more read with the
 * newest request when the running one lands, so typing never queues a read per keystroke. */
typedef struct sel_lib_read {
    int state;
    int again;
    void (*run)(sel_engine* e);
    sel_engine* e;
#if defined(SEL_LI_THREAD)
    pthread_t th;
#endif
} sel_lib_read;

/* I906f: one library write the command thread queues instead of making. `run` is the library part (writer thread: library calls only,
 * no engine state), `done` the rest of the old handler (pump thread: errors, reloads, answers). Strings are copied into `buf` at queue time,
 * so the op owns everything the thread reads. */
typedef struct sel_wq_op {
    void (*run)(sel_library* lib, struct sel_wq_op* op);
    void (*done)(sel_engine* e, struct sel_wq_op* op);
    char* buf;
    void* res; /* I906g: the op's answer region (host memory), allocated on the pump at queue time, filled by run, freed after done */
    const char* s[4];
    int rc;
    int fin; /* written with __atomic ops: the thread stores 1 after run */
    uint32_t id, u1, u2;
    int64_t n1;
} sel_wq_op;

enum { SEL_WQ_N = 64 };
/* MAC-SIDEBAR-PLAYLISTS-MISSING: the folder tree text holds every row the view can list (about 96 bytes a line: indent,
 * kind, id, name); a fixed 4096 dropped every playlist past the first 4 KB, so the Playlists page showed a few. */
enum { SEL_RD_QUERY_MAX = 512, SEL_RD_FOLDERS_MAX = (int)(SEL_VIEW_FOLDER_ROWS * 96u) };
enum { SEL_MERGE_REKEY_MAX = 4096 }; /* I285n2j3: re-key pairs of one merge pass; more re-keys than fit keep playing via the OPEN fallback */
static void art_changed(sel_engine* e);
static void txt_changed(sel_engine* e);
static void lib_read_post(sel_engine* e, sel_lib_read* r, void (*run)(sel_engine* e));
static int lib_read_idle(const sel_lib_read* r);
static sel_wq_op* wq_new(sel_engine* e, void (*run)(sel_library*, sel_wq_op*), void (*done)(sel_engine*, sel_wq_op*), const char* s1,
                        const char* s2, const char* s3);
static sel_wq_op* wq_new4(sel_engine* e, void (*run)(sel_library*, sel_wq_op*), void (*done)(sel_engine*, sel_wq_op*), const char* s1,
                         const char* s2, const char* s3, const char* s4);
static void wq_submit(sel_engine* e);
static void wq_sticker_set_run(sel_library* lib, sel_wq_op* op);
static int song_extras_of(sel_engine* e, const char* key, sel_song_extras* out);
static int playlist_key_play(sel_engine* e, const char* key, const char* why, int start);
static void playlist_play(sel_engine* e, uint32_t id, const char* why);
static void folders_reload_posted(sel_engine* e);
static void wq_cache_drop_run(sel_library* lib, sel_wq_op* op);

/* I285e: googlevideo URLs run 1000-1300 chars; a 1024 buffer cut them and every YouTube song answered HTTP 403. */
#define SEL_STREAM_URL_MAX 2048u

/* I1416a: result of the network half of read_song. */
typedef struct sel_net_read {
    char path[SEL_STREAM_URL_MAX];  /* the station URL when station is set */
    const char* source;             /* station source name, or NULL */
    uint8_t* data;                  /* live head or whole stream; NULL when nothing was read */
    size_t size;
    sel_live* live;
    int fail, status;               /* fail: the open failed with `status` */
    int station, seekable, streamed, cancelled; /* streamed: net_stream ran; cancelled: a newer STOP or OPEN ended it */
    uint32_t applied_ms;            /* I285l: the stream was started at this time already (a seek restarted the pipe), 0 = from the start */
} sel_net_read;
#define SEL_VIDEO_QUALITY_DEFAULT 720u /* I285g-2: picture height asked of video_url until the Auto mode row (I285g) picks it */

/* I906g: what a song start reads from the library (best source, per-song config, stored loudness), filled by the rd_play read before the
 * pump starts the song. A start that finds no entry posts the read and waits (play_meta_ready); read_song, song_config_load and
 * loudness_slot take the entry's answers and call nothing (I1416d: no sync library fallback on the pump). */
typedef struct sel_play_meta {
    char path[SEL_DEFERRED_PATH_MAX];
    char best[SEL_BROWSE_PATH_MAX];
    char cfg[256];
    /* I1225: a remote key (hvsc:, modland:, ...) is fetched into the file cache by the same read, never on the pump:
     * fetch_key is the key fetched (the best source when there is one), cached/files/fetch_rc/fetch_status/banks_missing
     * are sel_library_fetch's answers that read_song takes in place of its own call. */
    char fetch_key[SEL_BROWSE_PATH_MAX];
    char cached[SEL_BROWSE_PATH_MAX];
    uint32_t files;
    int fetched, fetch_rc, fetch_status, banks_missing;
    int32_t cdb;
    char lengths[SEL_STICKER_VALUE_MAX]; /* I434f: the song's lengths_ms sticker, so the catalogue length needs no UI-thread round trip */
    int has_best, loud_ok, provisional, has_lengths, valid;
    /* I1415: a folder archive is unpacked by the same read; the chosen member is owned here (freed with the entry). */
    uint8_t* module;
    size_t module_size;
    char member[SEL_ARCHIVE_MEMBER_NAME_MAX];
    /* I1416c: the whole local file the read thread read (not an archive); read_song takes it so the pump never reads the disk. */
    uint8_t* file;
    size_t file_size;
    char file_src[SEL_BROWSE_PATH_MAX];
    /* I1416a: the network half of read_song (station URL, .pls/.m3u resolve, live open and head, whole-stream read) ran on rd_play;
     * read_song takes the answer. net_done 0: it did not run (fetched key, cancelled) and read_song does it itself. */
    sel_net_read net;
    int net_done;
} sel_play_meta;
#define SEL_PLAY_META_N 4u
enum { SEL_VOTE_CACHE = 256, SEL_VOTE_BATCH = 64, SEL_VOTE_BLK = 8192 };
static const sel_play_meta* play_meta_find(const sel_engine* e, const char* path);

/* I906d: the artwork ids of a view's rows come from this cache, never from a library call on the pump. A miss is queued in art_want; the
 * rd_art read resolves the batch (id, then album artist) and the pump merges it and moves art_generation so the view re-reads. The key
 * is the 64 bit FNV-1a of the song path. */
enum { SEL_ART_CACHE = 256, SEL_ART_BATCH = 64, SEL_ART_BLK = 16384 };
typedef struct sel_art_ent {
    uint64_t key;                  /* 0: free */
    uint32_t album;                /* albums.id, 0 when the song has none */
    char artist[SEL_VIEW_ARTIST_MAX];
} sel_art_ent;

/* I906e: title, album group and metadata of a song path for the desktop UI, from this cache and never from a library call on the pump.
 * A miss is queued; the rd_txt read resolves the batch and the pump merges it and moves txt_generation so the UI asks again. */
enum { SEL_TXT_CACHE = 4096, SEL_TXT_BATCH = 64, SEL_TXT_BLK = 16384, SEL_TXT_MAX = SEL_COMPOSER_MAX + 224 };
typedef struct sel_txt_ent {
    uint64_t key; /* 0: free */
    uint8_t found;
    char text[SEL_TXT_MAX];
} sel_txt_ent;
typedef struct sel_txt {
    sel_txt_ent cache[SEL_TXT_CACHE], res[SEL_TXT_BATCH];
    uint64_t want_key[SEL_TXT_BATCH], job_key[SEL_TXT_BATCH];
    uint8_t want_kind[SEL_TXT_BATCH], job_kind[SEL_TXT_BATCH];
    char want[SEL_TXT_BLK], job[SEL_TXT_BLK];
    uint32_t head, epoch, job_epoch, want_n, job_n, want_len;
} sel_txt;

/* I710ga4: a required system file this session has met (plan 2026-11-06-I710ga-system-files.md section 5). */
#define SEL_SF_MAX 16
#define SEL_SF_NAME_MAX 64
#define SEL_SF_DONE 3u /* beside SEL_SYSF_ST_NONE / FETCHING / FAILED: the file is stored and path is valid */
typedef struct sel_sf_entry {
    sel_sysfile_decl decl; /* strings live in the plugin descriptor */
    char name[SEL_SF_NAME_MAX];
    char path[320];
    uint32_t state;
} sel_sf_entry;

struct sel_engine {
    const sel_host* host;
    sel_snap* snap;                 /* I1082d: the published triple-buffer snapshot, NULL until sel_engine_publish_enable */
    char* aux_pool;                 /* I1082e: scratch the pump fills with row paths and the cursor key before each publish */
    uint32_t* aux_off;
    uint32_t aux_pool_cap, aux_off_cap;
    unsigned snap_mode;             /* 0 off, 1 publish and serve sel_engine_state from it, 2 publish only (measure) */
    sel_host rp_host;               /* copy of host whose config_get answers per-replayer options (I134) */
    sel_host pl_host;               /* copy of host whose config_get answers engine prefs first (I177b) */
    char rp_song_config[256];       /* per-song override list "plugin.key=value,...", read from the library DB sticker rp.config at OPEN (D-M2-8, I170) */
    char hist_key[SEL_DEFERRED_PATH_MAX + 8]; /* key of the song being played, "" none: its end or skip goes to the history table (I170) */
    char vote_song[SEL_DEFERRED_PATH_MAX + 8]; /* song key of the last VOTE request: the count the service answers is stored under it (I174a) */
    char vote_mkey[13];                    /* UADE key of that request, matched against the answer */
    unsigned vote_seen;                    /* vote result sequence already stored */
    uint32_t votes_generation;             /* moves when a count is stored; the view re-reads its vote texts */
    uint32_t art_generation;               /* moves when a scan or sync may have added or renamed albums; the view re-reads its artwork ids */
    uint32_t ui_view_styles; /* sel_view_style bits the active UI offers (SEL_UI_VIEW_STYLES), set by the shell */
    char last_play_error[SEL_RESULT_LINE_MAX]; /* the latest play-open ERROR, kept apart so a later sync_failed cannot overwrite it (I1475) */
    char last_error[SEL_RESULT_LINE_MAX];   /* the latest ERROR as `<code> <detail>`, reported by STATUS (plan 8a Q6) */
    uint32_t quit;           /* QUIT was asked: the shell takes it between turns (sel_engine_take_quit) */
    uint32_t quit_at_end;    /* QUIT inside BEGIN: becomes `quit` at END */
    char ui_switch[16];      /* id named by the last UI_SWITCH, "" none: the shell owns the UIs and takes it (I238) */
    sel_jam jam;             /* jam party session (I1544d); the shell glue owns the guest server and serves it while jam.active */
    char jam_url[128];       /* join URL the glue set while the server listens, "" none */
    char jam_link[192];       /* I1543b: follower link selecta://jam/<ip>:<port>/<token>, "" none */
    char jam_follow_req[192]; /* I1543b: link a UI asked to join ("" = leave), taken by the glue */
    int jam_follow_req_set;
    int jam_follow_state; /* SEL_JAM_FOLLOW_* */
    char jam_follow_host[64];
    uint32_t scrobble_due;   /* SCROBBLE_DUE events emitted (sentinel of the I177 rule) */
    uint32_t history_writes; /* history rows written (sentinel of the I170 writer) */
    uint32_t meta_fills;     /* I1314a: song rows whose empty title/author/length the playing song's player filled */
    uint32_t cue_sets, cue_gotos, sticker_ops; /* sentinels of I175 / I176 */
    uint32_t analyse_jobs, analyse_speed, analyse_gated; /* I187 sentinels: jobs stored, x real time, R128 (not fallback) */
    int32_t analyse_lufs_cdb, analyse_gain_cdb, analyse_peak_cdb;
    uint32_t home_item_shelves;                /* I678j sentinel: item shelves the home text carried */
    uint32_t home_chip;                        /* Home format chip: SEL_HOME_CHIP_* (I678j) */
    uint32_t home_rows;                        /* entries the last applied home read shows (I191 sentinel; a re-read replaces it, I1130) */
    uint32_t folder_view_rows;                 /* rows the folders view source built (I179 sentinel) */
    uint32_t lib_reads_applied;                /* I829: posted library reads the pump applied */
    uint32_t hidden_read_drops;                /* I1091: Home/Folders answers collected while another source was shown, not written (sentinel) */
    int lists_check;                           /* I1234: the Playlists view opened; the next folders answer decides which PLAYLISTS_ONLY sources sync */
    uint32_t lists_syncs;                      /* I1234: syncs of PLAYLISTS_ONLY sources the Playlists view queued (sentinel) */
    uint32_t import_runs, import_added, import_missing; /* PLAYLIST_IMPORT sentinel and last result (I652c) */
    uint32_t expand_runs, expand_id;           /* I285v: playlist hits turned into a Selecta playlist: counter and the last playlist's id */
    uint32_t stream_adds;                      /* STREAM_ADD URLs saved (I725a) */
    uint32_t pl_fail_runs, pl_fail_reason;     /* last failed PLAYLIST_IMPORT / PLAYLIST_ADD_FOLDER: counter and SEL_PLFAIL_* (I652e) */
    uint32_t songs_runs, songs_done, songs_stale, songs_skipped; /* SONGS_* sentinel, songs handled by the last verb, stale refusals (I632b) */
    uint32_t context_plays, context_rows;      /* PLAY_CONTEXT sentinel (I994a) */
    uint32_t songs_collection_opens, songs_hits_opens; /* I994b sentinels: songs_open bound list=collection / list=hits */
    char ctx_name[SEL_CTX_NAME_MAX];           /* PLAY_CONTEXT label, "" none */
    uint32_t ctx_start_id;                     /* queue id of the row PLAY_CONTEXT started; repeat all wraps to it (I994c, D4), 0 none */
    uint32_t order_fixed;                      /* random order: leading unplayed ids that keep queue order (hand-added before the context, D3) */
    uint32_t context_random_starts;            /* PLAY_CONTEXT with the random start sentinel (I994c) */
    char* songs_ranges;                        /* SONGS_RANGES staging: ranges text for the next SONGS_* verb, heap, NULL none */
    size_t songs_ranges_len;
    uint32_t addf_runs, addf_added;            /* PLAYLIST_ADD_FOLDER sentinel and songs the last run appended (I652d) */
    /* I652d: the PLAYLIST_ADD_FOLDER in flight: its scan collects the module paths (scan thread) into addf_buf, NUL separated;
     * scan_collect sorts them and appends them to playlist addf_id. */
    int addf_active;
    uint32_t addf_id, addf_count;
    char* addf_buf;
    size_t addf_len, addf_cap;
    int addf_oom;
    uint32_t folder_ops;                       /* FOLDER_* / PLAYLIST_MOVE commands run against the library (I178) */
    uint32_t links_parsed, links_made;         /* share links OPEN parsed / SHARE wrote (I180 sentinels) */
    char stats[2048];                          /* rows of the open stats screen, "label\0value\0" pairs (I192) */
    char* composers;                           /* DUI-P4-3 library page: "canon\0display\0songs\0" per composer, then "\0"; grown to the library (I303), NULL before the first COMPOSERS_SHOW */
    char* formats;                             /* I615c: "format\0songs\0" per song format, then "\0"; NULL before the first FORMATS_SHOW */
    char* composer_page;                       /* the drilled-into composer: "canon\0display\0songs\0" then "key\0name\0" per song, then "\0"; grown to its songs (I303), NULL: none */
    char* top_composers;                       /* I1522-SHELVES: the composers with the most songs, "canon\0display\0songs\0" per row (at most SEL_TOP_COMPOSERS), then "\0"; NULL before the first read */
    char* top_parties;                         /* I1522-PARTY: "party\0year\0songs\0" per row (at most SEL_TOP_PARTIES), then "\0"; read with top_composers */
    uint32_t top_clean;                        /* 1 while top_composers matches the library; 0 (the start, and every library change) re-reads it once no scan runs */
    uint32_t composers_open, composer_queries; /* the Library page is up / queries made against the library for it */
    char composer_filter[64];                  /* I611: COMPOSERS_VIEW text filter on the composer rows (empty: all) */
    uint32_t composer_sort, composer_views;    /* I611: COMPOSERS_VIEW sort (SEL_UIM_LSORT_*) and how many COMPOSERS_VIEW commands ran (sentinel) */
    uint32_t stats_open, stats_queries;        /* the screen is up / queries made against the stats views (I192 sentinel) */
    sel_uim_si_input si;                       /* I774n R10: UADE bake rows of the open song, published with the panel */
    int si_have;
    char panel[SEL_PANEL_BYTES];               /* catalogue rows of the open song, "label\0value\0" pairs (I185) */
    uint32_t songs_counted_at;                 /* DUI-P4-18: library_changes + 1 when state.library_songs was counted */
    uint32_t library_changes;                  /* I348, I1077c: library_serial; moves in lib_gen_poll only, once per published batch of commits */
    uint32_t panel_rows, panel_loads;          /* rows in `panel` / library lookups made for it (I185 sentinel) */
    uint32_t panel_clears;                     /* I1388 sentinel: times the shown panel rows were blanked (once per opened song) */
    const void* panel_state;                   /* replayer state the panel was loaded for (reload on a new song) */
    int panel_stale;                           /* I1388: a library write changed the open song's panel; read again, keep the shown rows */
    sel_lrc lyr;                               /* synced lyrics of the open song (I193), lyr.count 0: none */
    char lyr_plain[SEL_LYRICS_TEXT_MAX];       /* unsynced lyrics (song message, or endpoint text without stamps) */
    char lyr_file[SEL_LRC_TEXT_MAX];           /* scratch: the .lrc file as read */
    uint32_t lyr_source;                       /* SEL_LYRIC_* */
    sel_tag icy_tags[2];                       /* I196a: StreamTitle shadowing the decoder's metadata */
    sel_tag ex_tags[3];                       /* I285-finish-2: the source extras' title + artist under the decoder's metadata */
    sel_tag state_meta[SEL_META_UTF8_TAGS];    /* I444: song.meta with Latin-1 text converted */
    char state_text[SEL_META_UTF8_TEXT];
    sel_tag cat_tags[2];                       /* I1522-YTNAME4: the catalogue title over a decoder that reports none */
    char cat_title[256];
    char icy_title[256];
    char lyr_for[512];                         /* path the lyrics were chosen for; a seek reopens the song, not its lyrics */
    unsigned lyr_seen;                         /* library lyrics sequence already looked at */
    uint32_t lyr_fetches;                      /* DEViLBOX lyrics requests queued (sentinel: stays 0 for lrc / message) */
    sel_song_extras chap_ex;                   /* I285o3: the source's chapters of chap_for (titles live here) */
    sel_chapter chap[SEL_CHAPTERS_MAX];        /* song.chapters, pointing into chap_ex */
    uint32_t chap_count;
    char chap_for[512];                        /* path the chapters were asked for; a seek keeps them */
    uint64_t chap_next_ms;                     /* next extras ask (monotonic ms); 0 = done */
    uint64_t chap_until_ms;                    /* the asking stops here (30 s after the song opened) */
    uint32_t yt_chapters;                      /* stats: chapters of the last song that had any (sentinel) */
    char radio_seed[SEL_DEFERRED_PATH_MAX]; /* RADIO seed song (queue path or library key), "" radio off (I186) */
    char radio_last[SEL_DEFERRED_PATH_MAX]; /* last song the radio appended, left out of the next draw */
    uint32_t radio_rng;                     /* radio draw state, stepped once per appended song */
    uint32_t radio_appends;                 /* songs the radio appended to the queue (I186 sentinel) */
    sel_lib_read rd_radio;                  /* I906g: the radio draw (radio_run) */
    sel_lib_read rd_flags;                  /* I906g: skip flags of queue rows the cache has not seen (flags_run) */
    uint64_t* skc_tab;                      /* I906g: skip-flag cache, open addressing; entry = (path hash & ~1) | skipped, 0 empty */
    uint32_t skc_cap, skc_n;
    char* fl_buf;                           /* paths the flags read looks up, NUL separated; fl_res holds one verdict per path */
    uint8_t* fl_res;
    uint32_t fl_n, fl_bytes;
    int fl_failed;                          /* the cache could not grow: no further flags reads (rows stay candidates) */
    char rj_seed[SEL_DEFERRED_PATH_MAX], rj_last[SEL_DEFERRED_PATH_MAX], rj_pick[5][SEL_DEFERRED_PATH_MAX];
    uint32_t rj_rng0, rj_rng, rj_need, rj_n, rj_epoch, radio_epoch;
    uint32_t radio_min_ahead;               /* fewest songs queued after the playing one, measured after each top-up */
    uint32_t skip_excluded;  /* skip-flagged queue rows left out of a random order (sentinel of I171) */
    char rp_value[SEL_PREF_VALUE_MAX]; /* answer of the last rp_config_get */
    uint32_t rp_config_applied;     /* option values that came from an override layer (T61) */
    sel_state state;
    sel_spsc cmd_q;
    /* I195a/I195c: cancel generation. sel_engine_send (the one producer) increments cancel_gen for every STOP and OPEN
     * before the push; the pump counts each canceller it pops in cancel_served and registers (&cancel_gen,
     * cancel_served) with sel_net_set_cancel. A fetch is cancelled while cancel_gen != cancel_served, that is while a
     * newer canceller sits in the queue. Nothing is cleared, so a send landing between any two pump steps is seen. On
     * Amiga jobs run inline and the cancel is a no-op (decided later with I199). */
    volatile unsigned cancel_gen;
    volatile unsigned cancel_served;
    uint32_t net_cancels;                   /* URL fetches abandoned for a newer STOP or OPEN (I195a sentinel) */
    uint32_t net_cancel_lost;               /* canceller dispatched while another sat queued behind it with no cancel pending (I195c sentinel, must stay 0) */
    sel_spsc evt_q;
    uint32_t in_batch;
    uint32_t pending;
    uint32_t render_calls;
    SEL_THREAD_FIELDS
    uint32_t error_slot;
    int open_failed; /* 1 right after an OPEN whose song failed: the PLAY that follows it must not start the queue (I695e) */
    char open_video[SEL_STREAM_URL_MAX]; /* I285g-5: source key of the stream song the last read_song resolved, "" when none (prepare_slot starts its video lookup) */
    /* I285g-5: the video lookup (yt-dlp -g, 2-5 s) runs on its own thread after the audio opened, never on the open path. Pump thread
     * owns vid / vid_slot; the job owns its sel_vid_job. STOP and the next OPEN cancel a running job and let it end on its own
     * (I1540-HANG: never joined on the pump); destroy waits for vid_orphans to reach 0. */
    struct sel_vid_job* vid;
    int vid_orphans;
    uint32_t vid_slot;
    int open_bank_missing; /* I1127c: read_song found a companion bank on no mirror (prepare_slot copies it to the slot) */
    const char* open_source; /* I1072c: display name of the streams source whose song the last read_song resolved, NULL when none */
    int open_status; /* HTTP status of the last failed URL read in read_song, 0 when none (I195g) */
    char error_detail[8][SEL_ERROR_DETAIL_MAX];
    uint32_t log_slot;
    char log_line[8][SEL_LOG_LINE_MAX];
    char result_arena[SEL_RESULT_ARENA_MAX];
    uint32_t result_used;
    int result_overflow;
    uint32_t (*registry_count)(void);
    const sel_tag* (*registry_get)(uint32_t index);
    const char* (*registry_hidden_text)(void);
    const char* (*registry_last_reject)(void); /* I1352b */
    uint32_t rate;
    uint32_t resampler;
    /* Playback policy, parsed from the options by set_option; the audio side reads them. */
    uint32_t repeat;  /* 0 off, 1 one, 2 all */
    uint32_t loops;   /* LOOPED ticks before the fade starts */
    uint32_t fade_ms; /* 0..30000 */
    uint32_t max_song_ms;
    uint32_t silence_ms;
    uint32_t crossfade_ms; /* 0..10000, 0: gapless */
    sel_timer timer; /* sleep timer and alarm (timer.h) */
    char timer_text[8][16]; /* event strings live until the pump delivers them (ring) */
    uint32_t timer_text_next;
    /* Next song, prepared in the idle slot (plan M1.3 I95). nx and the xf_* fields belong to
     * the audio thread; nx_slot, nx_id and nx_qver to the pump. */
    uint32_t nx;                 /* audio: prepared incoming slot, or NONE */
    uint32_t xf_on, xf_pos, xf_total; /* audio: crossfade running, frames done, frames in all */
    volatile uint32_t xf_reason; /* audio writes before the switch: end reason of the old song */
    uint32_t nx_slot, nx_id, nx_qver; /* pump: slot, queue entry id and queue version of the prepared song */
    uint32_t xfade_frames, slots_mixed; /* audio: counters for @stats */
    sel_slot slot[SEL_SLOT_COUNT];
    sel_spsc swap_q;                /* pump -> audio: slot index to switch to */
    sel_spsc ret_q;                 /* audio -> pump: slot index to close */
    uint32_t cur;                   /* pump: newest published slot, or NONE */
    volatile uint32_t audio_slot;   /* audio writes, pump reads: slot being mixed */
    uint32_t act;                   /* audio only: same value, private copy */
    /* an OPEN or SUBSONG that found both slots busy, retried by the next pump */
    uint32_t deferred;
    uint32_t deferred_subsong;
    uint32_t deferred_seek; /* target ms of a deferred SEL_BEGIN_SEEK */
    uint32_t open_start_ms, open_applied_ms, pm_start_ms; /* I285l: seek target of the song being read, the part of it a pipe restart already covers, the target of the posted play read */
    char hit_len_key[SEL_DEFERRED_PATH_MAX];              /* I285l: key and length (ms) of the last search hit opened */
    uint32_t hit_len_ms;
    uint32_t seek_path;     /* SEL_SEEK_PATH_*: how the last SEEK got there */
    uint32_t seek_skipped;  /* frames the last restart-and-skip ran through */
    uint32_t songs_opened;  /* OPEN-kind song starts that succeeded (not seeks, restarts, subsongs) */
    uint32_t dup_redirects; /* reads that took the best source of the same md5 (D-M3-14, I184) */
    char dup_played[SEL_DEFERRED_PATH_MAX]; /* key of the last best source read */
    uint32_t archive_unpacks;    /* OPENs whose file was an archive and played the module inside (I405 sentinel) */
    char archive_member[SEL_ARCHIVE_MEMBER_NAME_MAX]; /* name of the member the last unpack played */
    char deferred_path[SEL_DEFERRED_PATH_MAX];
    char subsong_path[SEL_DEFERRED_PATH_MAX];
    sel_queue queue;
    sel_queue qview; /* the library query rows the query view source lists */
    sel_history history;
    uint32_t rng; /* shuffle generator state, 0: not seeded yet */
    /* random play order: the first order_done ids are played (the last one is
     * playing), the rest is the shuffled remainder. Valid for order_qver. */
    uint32_t* order;
    uint8_t* order_seen; /* scratch, one byte per queue position */
    uint32_t pool_cap;   /* I1373-2: size of the pools that do not follow the play queue (query view, results, browse) */
    uint32_t pool_text;
    int queue_fixed;     /* the caller set queue_capacity / queue_text_bytes: that size is a hard cap, no growth */
    uint32_t order_n;
    uint32_t order_done;
    uint32_t order_qver;
    /* PLAYLIST_LOAD / PLAYLIST_SAVE scratch, allocated once in create: the
     * codecs fill pl_entries and pl_text, a file is read whole into pl_file.
     * Each buffer grows on demand (pl_scratch_reserve) to the file it must
     * hold, never below the queue size; the *_cap fields are its sizes. */
    sel_pl_entry* pl_entries;
    char* pl_text;
    char* pl_file;
    size_t pl_entries_cap; /* entries */
    size_t pl_text_cap;    /* bytes */
    size_t pl_file_cap;    /* bytes */
    uint32_t q_playing; /* id of the playing queue entry, 0: none */
    uint32_t q_hint;    /* position NEXT and PLAY start from while q_playing is 0 */
    uint32_t song_over; /* the open song ended or the queue ran out: PLAY restarts the queue */
    sel_browse browse;  /* the listing LIBRARY_BROWSE fills */
    char browse_cursor[SEL_BROWSE_PATH_MAX]; /* path of the browse file row under the cursor (sel_engine_view_cursor_key) */
    sel_scan_info scan_info; /* counters of the last LIBRARY_SCAN */
    /* I315 live scan progress: the command thread writes under an odd scan_seq, readers retry until they see the same even value twice */
    volatile uint32_t scan_seq, scan_active, scan_done, scan_total;
    char scan_file[SEL_SCAN_FILE_MAX];
    /* I336: the scan runs on the library job thread; it owns these while scan_running, the pump reads them after the task ends */
    sel_local_scan_config scan_cfg;
    sel_local_scan_stats scan_stats;
    char scan_root[SEL_BROWSE_PATH_MAX];
    int scan_ok;
    int scan_running;
    uint32_t scan_mod_mark; /* sel_plugin_load_mark() at scan start (I1314b) */
    /* I506: roots of LIBRARY_SCANs that arrived while a scan ran, oldest first; scan_collect starts the next */
    char scan_next[SEL_SCAN_QUEUE][SEL_BROWSE_PATH_MAX];
    uint32_t scan_next_n;
    uint32_t scan_delay_ms; /* test hook SELECTA_SCAN_DELAY_MS: the scan thread sleeps this long before each file (I336) */
    sel_sync_info sync_info; /* counters of the last LIBRARY_SYNC */
    /* I527: a LIBRARY_SYNC runs in the same library job thread slot as the scan; the task owns these while sync_running,
     * the pump reads them after the task ends. A request that arrives while a scan or sync runs waits in sync_next. */
    int sync_running;
    int sync_ok;
    const sel_source* sync_src;
    char sync_id[SEL_SOURCE_ID_MAX];
    char sync_arg[SEL_BROWSE_PATH_MAX];
    int64_t sync_now;
    sel_sync_ctx sync_ctx;
    sel_tag sync_stats[SEL_SYNC_STATS_MAX];
    struct {
        char id[SEL_SOURCE_ID_MAX];
        char arg[SEL_BROWSE_PATH_MAX];
        int64_t now;
    } sync_next[SEL_SYNC_QUEUE];
    uint32_t sync_next_n;
    uint32_t search_n;
    uint32_t search_serial;                  /* I994b: the hit list's version; bumped when a search starts (the list empties) and when its hits are collected */
    uint32_t lib_slot;
    sel_tag lib_tags[4][4];                  /* LIBRARY_RESULT tags, a ring like error_detail */
    char lib_path[4][SEL_BROWSE_PATH_MAX];
    sel_search_hit search_hit[SEL_SEARCH_HITS_PER_SOURCE]; /* SOURCE_SEARCH landing (I406): the running task fills it, the events point here until the next task starts */
    /* I1019a: SOURCE_SEARCH * fans out over the enabled searchable sources. One bucket per registered source with a search hook, in registry
     * order; the collect of each finished task copies the landing into its bucket. The single-source form is one bucket.
     * I1035: the array is sized by the searchable source count and allocated when the engine starts (library engines); a source
     * registered later grows it at the next query (search_buckets_ensure), never during one.
     * I1373: the first query allocates it, not the engine start. */
    struct sel_search_bucket {
        char id[SEL_SOURCE_ID_MAX];
        int state;                           /* SEARCH_QUEUED .. SEARCH_FAILED */
        uint32_t n;
        int held;                            /* I1091: the last answer (n, hit) stays published while the same query re-runs (search_refresh) */
        uint32_t ms;                         /* I1044: wall time of this source's search */
        uint32_t at_ms;                      /* I1231: fan-out start to this source's landing (its first hits and its end: a section lands whole) */
        uint32_t land;                       /* YT-IDS-D4F7: order of this bucket's first landing in the query (1..), 0 none yet: the hit list runs in this order, as the UIs append the rows */
        int solo;                            /* I1231: searched by its own hook, not the grouped catalogue query (not synced, or not FTS words) */
        sel_tag done_tags[5];                /* I1044: the search_done event points here; several sources can land in one pump */
        sel_search_hit hit[SEL_SEARCH_HITS_PER_SOURCE];
    } * search_bucket;
    struct sel_search_job* search_jobs;      /* I1044: one thread per source of the running fan-out (threaded builds) */
    uint32_t search_peak;                    /* I1044: most searches in flight at once, ever (parallel sentinel) */
    uint32_t search_wall_ms;                 /* I1044: first launch to last landing of the latest query */
    uint64_t search_t0_ms;
    uint32_t search_bucket_cap;              /* buckets allocated */
    uint32_t search_buckets;                 /* buckets of the current query */
    uint32_t search_land_seq;                /* YT-IDS-D4F7: last bucket land order handed out */
    uint32_t search_cur;                     /* the bucket the running task fills */
    uint32_t search_gen;                     /* bumped per query; a task of an older generation is dropped at its collect */
    uint32_t search_task_gen;                /* the generation the running task started in */
    uint32_t search_stale_drops;             /* collects dropped by the generation check (sentinel) */
    char search_source[SEL_SOURCE_ID_MAX];   /* id of the running task's source */
    sel_tag search_done_tags[5];
    /* I406a: SOURCE_SEARCH runs on the library job thread (I782: the network never blocks the command thread). The task
     * owns search_* while search_running; one request that arrives while the slot is busy waits in search_wait_*. */
    int search_running;
    uint32_t search_timeout_one_ms;          /* I285c: the same cap for a search naming one source (not "*") */
    uint32_t search_timeout_ms;              /* I1400b: a network search source still silent after this lands failed (default SEARCH_TIMEOUT_MS) */
    int search_rc;
    char search_query[SEL_SEARCH_QUERY_MAX];
    char search_wait_source[SEL_SOURCE_ID_MAX]; /* I1086b: the source argument of the current SOURCE_SEARCH ("*" or one id), so a library change can run it again */
    char search_wait_query[SEL_SEARCH_QUERY_MAX]; /* the current query; queued buckets start from it, search_query belongs to the running task */
    sel_sync_ctx search_ctx;
    uint32_t source_searches;      /* searches started (STAT_SOURCE_SEARCHES) */
    uint32_t source_pins;          /* I406b: hits handed to the library (search_pin) */
    uint32_t source_saves;         /* I285n: YouTube songs saved into the library as files (SOURCE_SAVE) */
    /* I285n2c: saved files whose online row the next merge folds into the file row: queue keys equal to save_origin[i] become save_file[i] */
    uint32_t save_pairs;
    char save_origin[4][SEL_DEFERRED_PATH_MAX];
    char save_file[4][SEL_DEFERRED_PATH_MAX];
    uint32_t write_gen_seen, pin_gen_seen; /* I1077c: sel_library_write_gen / _pin_gen at the last pump pass */
    uint32_t touch_gen_seen;       /* I1130a: sel_library_touch_gen at the last pump pass */
    int gen_pending, gen_flush, gen_pins_only; /* I1077c: a committed write not yet published; flush = a task ended, publish now; pins_only = every commit since was a pin */
    int gen_touch_only;            /* I1130a: every commit since the last publish was a Recents touch */
    int follow_all;                /* I1130a: a publish since the last lib_models_follow moved more than the Recents order */
    uint32_t gen_pub_ms;           /* I1077c: host clock_ms of the last publish (SEL_LIB_GEN_MIN_MS during a scan or sync) */
    uint32_t followed_serial;      /* I1077c: library_changes the engine models (lib_models_follow) were last re-posted for */
    char helper_state_pub[16];     /* I285c: the helper outcome last published in the SOURCES rows (one shortcut: a single source has a stats hook today) */
    uint32_t sources_asked;        /* I1077c: a client sent SOURCES once; from then on the rows are republished when the library changes */
    uint32_t gen_publishes;        /* I1077c: sentinel, publishes of library_serial (sel_engine_library_publishes) */
    uint32_t search_worker_runs;   /* searches that ran on a thread other than the command thread */
    uint32_t search_catalogue_groups; /* I1231: grouped catalogue jobs started (one library request each) */
    uint32_t search_cache_hits;       /* I1231b: sections landed from the search result cache */
    uint32_t search_cached_n;         /* I1231b, serial build: cached hits shown for search_cur while its task runs */
#if defined(SEL_LI_THREAD)
    pthread_t search_cmd_thread;
#endif
    uint32_t st_slot;                         /* STICKER answers: ring of 8, like lib_tags */
    sel_tag st_tags[8][5];
    uint32_t sources_listed;                  /* SOURCES rows answered (DUI-P4-3) */
    uint32_t sources_rows;                    /* rows of the last SOURCES reply (one per registered source) */
    uint32_t models_followed;                 /* I1077c: sentinel, lib_models_follow passes (sel_engine_models_followed) */
    uint32_t lib_touch_calls;                 /* LIBRARY_TOUCH commands applied (I678c) */
    uint32_t collection_opens;                /* COLLECTION_OPEN commands applied (I678e) */
    uint32_t collection_kind;                 /* the collection page last opened: its kind (SEL_LIB_ITEM_*) */
    char collection_key[128];                 /* and its library key */
    uint32_t library_items_calls;             /* sel_engine_library_items calls that reached the library (I678a) */
    /* I787: the one async Your Library read. li_state 0 idle, 1 running, 2 result ready (written with __atomic ops; the
     * thread publishes the rows before it stores 2). */
    int li_state;
    unsigned li_wait_ms; /* CHIP-CANCELS-STALE-FLAKE-8C4F: ms sel_engine_pump_reads has waited on the running read; a post starts at 0 */
    uint32_t li_mask, li_max, li_n, li_total;
    int li_rc; /* MAC-SIDEBAR-FLASH: the read's failure code (negative), 0 when it worked; logged on take */
    char li_match[64]; /* I1551: the name filter of the posted read ("" = every row) */
    sel_engine_library_item* li_rows;
#if defined(SEL_LI_THREAD)
    pthread_t li_thread;
#endif
    /* I948a: the one async song_briefs read (the playlist and composer pages), same pattern as li_*. br_state 0 idle, 1 running,
     * 2 result ready; the thread publishes br_out/br_done/br_ok before it stores 2. */
    int br_state;
    char* br_keys;
    char* br_out;
    size_t br_cap;
    uint32_t br_done;
    int br_ok;
#if defined(SEL_LI_THREAD)
    pthread_t br_thread;
#endif
    /* I961c: the playlist page's key read as a posted read, same pattern as br_*: pk_state 0 idle, 1 running, 2 result ready. */
    int pk_state;
    uint32_t pk_reloads; /* I1082e sentinel: reloads the pump posted for a UI-thread take */
    int pk_reload; /* I1082e: set by a UI-thread take in snapshot mode; the pump posts the folder reload (atomic) */
    int rdc_filled; /* I1266: the page build filled an unfetched Hippo list; coll_publish posts the folder reload */
    int pk_filled; /* I1058e: the worker fetched an unfetched Hippo list; the pump reloads the folder rows when it takes the answer */
    /* I1223f: the Download Support Files action. sup_state 0 idle, 1 running, 2 answer ready (the pump publishes it). */
    int sup_state;
    int sup_consent;
    char sup_plugin[32], sup_cache[512];
    unsigned sup_have, sup_total;
    int sup_result;
#if defined(SEL_LI_THREAD)
    pthread_t sup_thread;
#endif
    /* I1530c: the Find Raspberry Pi Helper action; pi_state like sup_state. */
    int pi_state;
    int pi_result;
    sel_pi_info pi_found;
#if defined(SEL_LI_THREAD)
    pthread_t pi_thread;
#endif
    uint32_t pk_id, pk_n;
    char* pk_out;
    size_t pk_cap;
    int pk_ok;
#if defined(SEL_LI_THREAD)
    pthread_t pk_thread;
#endif
    uint32_t drill_rows;                      /* I790: source drill rows emitted by the library over all pages built */
    /* I829: the posted reads of the command path. Each thread reads only its rd_* request fields (written by the pump
     * before the post) and writes only its rd_* answer fields; the pump applies the answer in lib_reads_collect. */
    sel_lib_read rd_home, rd_search, rd_folders;
    /* I906b: FORMATS_SHOW and COMPOSERS_SHOW post their whole-catalogue group queries. The pump writes rd_comp_next_* at any time and
     * copies them into the request fields (rd_comp_*) only while the read is idle; the thread writes rd_fmt_blk / rd_comp_blk /
     * rd_comp_page_blk, which lib_reads_collect takes over. */
    sel_lib_read rd_formats, rd_composers, rd_top;
    /* I906c: STATS_SHOW posts its stats-view read; the thread fills rd_stats_buf / rd_stats_ok, lib_reads_collect publishes them while rd_stats_want holds. */
    sel_lib_read rd_stats;
    char rd_stats_buf[2048];
    int rd_stats_ok, rd_stats_want, rd_post_stats;
    int rd_post_formats, rd_post_composers; /* commands asked for a read; lib_reads_flush starts it once the pump dispatched every command (an earlier command never meets the read as a busy library) */
    char* rd_fmt_blk;
    int rd_fmt_rc; /* I1556: the formats read's failure code (negative), 0 when it worked; logged on the pump */
    char* rd_comp_blk;
    char* rd_comp_page_blk;
    char* rd_top_blk; /* I1522-SHELVES: written by top_composers_read_run only */
    char* rd_party_blk; /* I1522-PARTY: same */
    char rd_comp_next_want[SEL_COMPOSER_MAX], rd_comp_want[SEL_COMPOSER_MAX];
    char rd_comp_next_filter[64], rd_comp_filter[64];
    uint32_t rd_comp_next_sort, rd_comp_sort;
    uint32_t rd_home_chip, rd_home_lines;
    char* rd_home_text;                       /* SEL_VIEW_HOME_TEXT_MAX bytes */
    char rd_q[SEL_RD_QUERY_MAX];              /* the query the search thread runs */
    char rd_q_next[SEL_RD_QUERY_MAX];         /* the newest LIBRARY_SEARCH, run when the one in flight lands */
    sel_lib_job rd_job;
    int rd_search_ok;
    char* rd_res_text;                        /* the search thread's result buffers, swapped with res_text/res_meta on take */
    char* rd_res_meta;
    char rd_view[8];                          /* "search" or "query": a VIEW_SOURCE waiting for the search answer */
    char rd_fold_text[SEL_RD_FOLDERS_MAX];
    uint32_t rd_fold_lines;
    uint32_t collection_queries;              /* collection page lists that reached the library (I678f) */
    sel_collection_page coll;                 /* the page COLLECTION_OPEN built (I678f), published as state.collection */
    char* coll_rows;                          /* its song block, heap */
    char* coll_titles;                        /* I994d1: per-row sort fields of the page (title, artist, album, added, duration_ms, genre: 6 strings a row), for re-orders */
    uint32_t* coll_ord;                       /* I994d1: the page order block (shown position -> stored row), heap; the page's `order` points here */
    uint32_t collection_orders;               /* I994d1 sentinel: page orders built */
    uint32_t collection_views;                /* I994d2 sentinel: COLLECTION_VIEW commands applied */
    uint32_t rdc_sort, rdc_desc;              /* I1082f: the view the running build uses, staged from coll_sort/coll_desc/coll_filter when the job is posted (the engine thread edits those while the read runs) */
    char rdc_filter[64], rdc_tag[64], rdc_genre[64];         /* I1440n2: rdc_tag stages coll_tag the same way */
    int rdc_reorder, rdc_next_reorder;        /* I994d2: the read re-orders the published page under the new view (no rebuild) */
    uint32_t coll_sort, coll_desc;            /* I994d1: the engine-global collection view the next build uses (SEL_COLL_SORT_*, 0/1) */
    char coll_filter[64], coll_tag[64], coll_genre[64];       /* I1440n2: the DeepSID tag filter of the collection view ("": none) */
    /* I910: COLLECTION_OPEN posts the page build to a read slot (design 2026-11-01-ui-thread-library-waits.md section 4). The thread builds
     * into rdc_pg / rdc_blk from rdc_kind / rdc_key; the pump publishes them as e->coll when the read lands. rdc_next_* is the newest ask. */
    sel_lib_read rd_coll;
    sel_collection_page rdc_pg;
    sel_collection_page* coll_target;         /* the page drill_query counts its rows into: only the read thread sets it */
    int coll_read_failed;                     /* 8C4F: a drill query of this build failed; a follow rebuild keeps the published page */
    char* rdc_blk;
    char* rdc_titles;
    uint32_t* rdc_ord;
    uint32_t rdc_kind, rdc_next_kind, coll_serial;
    char rdc_key[128], rdc_next_key[128];
    int rdc_follow, rdc_next_follow;          /* I994d3a: the build refreshes the open playlist page; identical content is dropped, never republished */
    int rdc_page, rdc_next_page;              /* the read builds a page (0: a playlist open, the read only touches) */
    /* I906d: the Now Playing panel of a newly opened song is read on rd_panel (design 2026-11-01-ui-thread-library-waits.md section 4). The
     * thread fills rdp_buf / rdp_rows for rdp_path; the pump publishes them when rdp_state is still the open song's state. */
    sel_lib_read rd_panel;
    /* I906g: the song-start read (sel_play_meta). The thread reads pm_want into pm_job; lib_reads_collect files it in pm[]. */
    sel_lib_read rd_play;
    /* I906g: the vote counts of a view's rows (view_votes). A miss is queued in vw_*; the rd_vote read fills vj_*; the pump files them in the
     * vc_* cache and moves votes_generation so the view asks again. vote_epoch drops an answer a vote write overtook. */
    sel_lib_read rd_vote;
    /* I1549b: a stream prewarm and its cancel run net_station (yt-dlp fork) and sel_live_prewarm (joins the old pipe's reader), so they
     * run on rd_pw, never on the pump. pw_want / pw_cancel are the pump's pending keys (newest wins); pw_job_* are the thread's copies. */
    sel_lib_read rd_pw;
    /* I1540-HANG: SOURCE_SAVE resolves (net_station) and downloads (minutes) on rd_save, never on the pump or the writer thread, so likes
     * and adds no longer wait behind a save. save_*[0] is the job in flight; the pump queues up to 4 and takes save_rc / save_fin. */
    sel_lib_read rd_save;
    char save_key[4][SEL_OPEN_PATH_MAX];
    char save_dir[4][1024];
    char save_id[4][64];
    uint32_t save_n;
    int save_rc; /* -1 not a stream, 0 failed, 1 saved as save_fin */
    char save_fin[1024];
    char pw_want[1024], pw_cancel[1024], pw_job_want[1024], pw_job_cancel[1024];
    char vc_val[SEL_VOTE_CACHE][SEL_VIEW_VOTES_MAX], vw_blk[SEL_VOTE_BLK], vj_blk[SEL_VOTE_BLK], vj_val[SEL_VOTE_BATCH][SEL_VIEW_VOTES_MAX];
    uint64_t vc_key[SEL_VOTE_CACHE], vw_hash[SEL_VOTE_BATCH], vj_hash[SEL_VOTE_BATCH];
    uint8_t vc_state[SEL_VOTE_CACHE], vj_state[SEL_VOTE_BATCH]; /* 0 free, 1 asked: none stored, 2 stored */
    uint32_t vc_head, vw_n, vw_len, vj_n, vote_epoch, vj_epoch, vote_reads;
    /* I1388L: list ratings (view_stars, state.queue_stars). A miss is queued in stars; the rd_star read fills sj_*; the pump files them
     * with sel_star_fill. star_epoch drops an answer a RATE overtook. qstars is the published copy for the queue. */
    sel_lib_read rd_star;
    sel_star_cache stars;
    char sj_blk[SEL_STAR_BLK + 1];
    uint64_t sj_hash[SEL_STAR_BATCH];
    uint8_t sj_stars[SEL_STAR_BATCH], qstars[SEL_QUEUE_STARS_MAX];
    uint32_t sj_n, sj_got, sj_epoch, star_epoch, qstars_n, qstars_ver, qstars_gen;
    sel_play_meta pm[4], pm_job;
    char pm_want[SEL_DEFERRED_PATH_MAX];
    uint32_t pm_next, pm_wait, play_meta_reads;
    /* I1415: the open in progress. open_cancel is a generation (bumped on the pump) that ends the read thread's download; pm_cancel_start
     * is its value when the read was posted. op_* are written by the pump (op_watch by the read thread) and polled by the UIs. */
    volatile unsigned open_cancel, pm_cancel_start, pm_served; /* pm_served: cancel_served when the read was posted (live streams are cancelled against cancel_gen) */
    volatile uint32_t op_active, op_phase, op_start_ms;
    sel_cache_watch op_watch;
    char op_path[SEL_OPEN_PATH_MAX];
    char pm_rules[512]; /* I1225: companion rules for the read's remote fetch, built on the pump before the post */
    char rdp_path[SEL_DEFERRED_PATH_MAX], rdp_next_path[SEL_DEFERRED_PATH_MAX];
    char rdp_file[SEL_BROWSE_PATH_MAX], rdp_next_file[SEL_BROWSE_PATH_MAX]; /* I774t: the cached file of a remote song, empty for a local one */
    char rdp_buf[SEL_PANEL_BYTES];
    sel_uim_si_input rdp_si; /* I774n R10: filled beside rdp_buf on the read thread */
    int rdp_si_have;
    uint32_t rdp_rows;
    const void *rdp_state, *rdp_next_state;
    uint32_t panel_reads;                      /* panel reads that landed and were published (I906d sentinel) */
    /* I906d: view artwork ids on rd_art. art_want is filled by the view callback on the pump, copied to art_job when the read is posted. */
    sel_lib_read rd_art;
    sel_lib_read rd_txt;
    /* I1416b: LIBRARY_FETCH runs on rd_fetch (a whole mirror download). STOP, CANCEL_OPEN, a newer OPEN and destroy bump fetch_cancel, which ends it. */
    sel_lib_read rd_fetch;
    volatile unsigned fetch_cancel;
    unsigned fetch_start;
    sel_cache_watch fetch_watch;
    char fetch_key[SEL_BROWSE_PATH_MAX], fetch_rules[512], fetch_out[SEL_BROWSE_PATH_MAX];
    uint32_t fetch_files;
    int fetch_rc;
    sel_txt* txt;
    uint32_t txt_generation, txt_reads;
    /* I906e: the Queue page album groups are a function of the whole queue, read in one posted read keyed by the queue hash the UI computes.
     * grp_snap is the queue's paths at post time (an empty string for a divider), grp_job_* the read's answer, grp_* the published one. */
    sel_lib_read rd_grp;
    char* grp_snap;
    uint32_t grp_snap_n, grp_job_key, grp_job_epoch, grp_epoch, grp_reads, grp_key, grp_n, grp_valid;
    char* grp_job_pool;
    size_t grp_job_pool_n, grp_job_pool_cap;
    uint32_t* grp_job_name;
    char* grp_pool;
    uint32_t* grp_name;
    sel_art_ent art_cache[SEL_ART_CACHE], art_res[SEL_ART_BATCH];
    uint32_t art_head, art_epoch, art_job_epoch, art_want_n, art_job_n, art_want_len, art_want_more, art_reads;
    uint64_t art_want_key[SEL_ART_BATCH], art_job_key[SEL_ART_BATCH];
    /* I936: the catalogue song count (the source_songs sum since I1196; was COUNT over songs) is read on rd_total, never on the pump. rdt_at is
     * library_changes + 1 when the read was posted; an answer for an older library state is published and the next pump asks again. */
    sel_lib_read rd_total;
    /* I906f: the write queue. wq_tail is the pump's (queued), wq_run the thread's (executed), wq_head the pump's (done callbacks run). */
    sel_lib_read rd_wq;
    sel_wq_op wq[SEL_WQ_N];
    uint32_t wq_head, wq_run, wq_tail, wq_writes;
    uint32_t rdt_total, rdt_at, total_reads, rdt_playlists;
    int rdt_rc;
    char art_want[SEL_ART_BLK], art_job[SEL_ART_BLK];
    uint32_t evt_dropped;                     /* events emit() could not queue because evt_q was full (I546) */
    sel_tag src_tags[SEL_SOURCE_MAX][13];      /* one SOURCES row per registered source (the registry holds SEL_SOURCE_MAX) */
    char st_key[8][SEL_DEFERRED_PATH_MAX];
    char st_name[8][128];
    char st_value[8][SEL_STICKER_VALUE_MAX];
    sel_library* lib;     /* the database of the front end; NULL: no library */
    uint32_t pf_id;       /* queue entry id whose song is being prefetched (I168); 0 = none */
    uint32_t pf_qver;     /* queue version that request was made under */
    char pw_key[1024];    /* I285m: queue key whose stream prefetch_sync prewarmed; "" = none */
    uint32_t sm_key;      /* smart download plan made for this queue version, playing entry and prefs generation (I169); 0 = none */
    char* res_text;       /* last query result: keys, each NUL terminated */
    uint32_t res_count;
    uint32_t res_truncated; /* I1416s2: 1 when the last search stopped at its hit cap (a 1-3 letter query), so the Search page tells the user */
    char* res_meta;       /* last query result: title, artist, format, duration, album, copies, albums.id per key, each NUL terminated */
    uint32_t res_meta_used;
    char* qmeta;          /* snapshot of res_meta taken with qview (VIEW_SOURCE query) */
    uint32_t* qmeta_off;  /* qmeta offset of each qview row; UINT32_MAX: no metadata */
    uint32_t qmeta_rows;
    uint32_t searches, fts_queries;
    char lib_err[4][24]; /* query error codes of the library worker, a ring (the event keeps the pointer) */
    uint32_t lib_err_slot;
    sel_view view;
    sel_viz_tap viz;       /* visualisation taps; the audio thread writes, the pump reads */
    const sel_tag* out_hooks;        /* hooks of the chosen output (sel_engine_set_output) */
    volatile uint32_t out_latency_ms; /* real latency of the open output, SEL_OUT_LATENCY_QUERY (I1042); 0 when it has none */
    sel_out_video_frame_fn out_video_frame; /* SEL_OUT_VIDEO_FRAME of the chosen output, NULL when none (I1390d) */
    sel_out_stream_url_fn out_stream_url;   /* SEL_OUT_STREAM_URL of the chosen output (I1390d) */
    volatile uint32_t tv_streaming;         /* 1 while the last TV frame went to a live stream: no TV delay */
    uint32_t viz_spectrum; /* capability: the spectrum is computed (CPU 68030 and up) */
    sel_dsp_chain dsp;
    sel_mix_stage stage; /* LED filter and stereo width, before the DSP chain (I127, I128) */
    sel_loudness_gain loud; /* the -1 dBFS limiter on the mixed output, after the DSP chain (I189); the gain is per slot */
    uint32_t loud_ref;       /* audio thread: this render call's reference gain, 16.16; the limiter stage applies it (I189b) */
    uint32_t lev_frames;     /* frames the adaptive leveler measured (sentinel of I190) */
    uint32_t lev_writes;     /* provisional gains written back to the library (I190) */
    uint32_t loud_mixed;     /* audio thread: a slot with a loudness gain was mixed in this render call */
    uint32_t mutes; /* mute mask changes, for @stats (T39) */
    uint32_t fades; /* end fades started; audio side (T39) */
    uint32_t mixed_path; /* 1: the engine mixes (a DSP chain can run); 0: the output plays voices itself */
    const sel_voices* voice_sink; /* the output's own voice backend (Paula-direct), or NULL: voices go to the mixer */
    sel_engine_output_switch_fn out_switch; /* the app's output swap (I532); NULL: the output never changes */
    void* out_switch_ctx;
    const char* audio_list;       /* the machine's SEL_MACHINE_AUDIO list ("paula,ahi"); NULL: unknown */
    int has_fpu;                  /* sel_machine_has_fpu of the config machine: the song pick ranks NEEDS_FLOAT lower without */
    char home_output[SEL_OUTPUT_NAME_MAX]; /* the voice-only output swapped out for a PCM sink; "" when none */
    uint32_t voice_max;           /* most voices voice_sink plays (SEL_OUT_VOICE_MAX); 0: no limit */
    sel_engine_handover_fn handover; /* app hook that closes and reopens the output (I219), or NULL */
    void* handover_ctx;
    sel_engine_flush_fn flush;    /* app hook to the output's OUT_FLUSH after a user song change (I1039), or NULL */
    void* flush_ctx;
    uint32_t handed_over;         /* 1: the output is closed, a HW-kind replayer owns the hardware */
    uint32_t hw_stepped;          /* 1: the app steps a handed-over song itself (sel_engine_hw_step), hw_clock stands down */
    uint32_t hw_clock_ms;         /* host clock_ms of the last self-clocked render while handed over */
    uint32_t hw_handovers;        /* stats: output handed over (I219) */
    uint32_t hw_starts;           /* stats: HW RP_START successes (I219) */
    /* I710ga4: required system files. One entry per declared name seen this session. */
    sel_sf_entry sf[SEL_SF_MAX];
    uint32_t sf_n;
    int sf_wait;                  /* sf[] index the requested song waits for, -1: none */
    uint32_t sf_wait_sub;
    char sf_wait_path[SEL_DEFERRED_PATH_MAX]; /* the requested song while sf_wait >= 0 */
    char sf_err[160];
    uint32_t sf_missing_reports, sf_fetches, sf_installed, sf_reopens;
    uint32_t open_unpack_reads; /* I1415: song-start reads that unpacked a folder archive on the read thread */
    uint32_t open_fetch_reads, open_fetch_ms_max, open_rp_ms_max, open_prepare_ms_max; /* I1225: wall ms of the open phases run on the pump thread */
    uint32_t route_direct;        /* routing of the song started last: 1 = voice_sink, 0 = mixer (sel_engine_voice_route) */
    /* Pattern window request (I101). The pump writes pat_order/pat_row_lo/pat_rows and then
     * raises pat_req; the audio thread fills pat_res between render calls and sets pat_ack
     * equal to pat_req; the pump copies pat_res to pat_pub and points the snapshot at it.
     * No new request is written while pat_ack differs from pat_req, so the audio thread
     * never reads torn parameters. */
    volatile uint32_t pat_req, pat_ack;
    uint32_t pat_order, pat_row_lo, pat_rows;
    /* I1082e: in snapshot mode the UI thread cannot write the request fields (the audio side reads them), so it fills this
     * mailbox and raises pm_pending; the pump copies it into pat_* and raises pat_req. pm_* are written by the UI thread
     * only while pm_pending is 0, and read by the pump only after it saw pm_pending 1. */
    uint32_t pm_order, pm_row_lo, pm_rows, pm_num;
    int pm_pending;
    /* Sample audition (DUI-P4-12). SAMPLE_PLAY writes smp_want and raises smp_gen; the audio thread, which owns the
     * replayer, starts the voice at its next render call (smp_seen) and re-reads the sample from the replayer every
     * block, so a closed song stops the voice instead of leaving a dangling pointer. */
    volatile uint32_t smp_want, smp_gen;
    uint32_t smp_seen, smp_n, smp_slot, smp_active;
    uint64_t smp_pos_q16; /* read position in source frames, 16.16 */
    uint32_t sample_plays, sample_frames;
    sel_pattern_view pat_res; /* audio writes while pat_ack != pat_req, pump copies after */
    sel_pattern_view pat_pub; /* what the snapshot points at */
    sel_prefs prefs;
    char config_dir[256]; /* "": prefs.conf is not read or written */
    sel_tag view_tags[4][5]; /* VIEW_CHANGED / VIEW_ROWS tags, a ring */
    uint32_t view_slot;
};

static const char* const k_option_names[] = {
#define SEL_OPTION_NAME(id, name) name,
    SEL_OPTIONS(SEL_OPTION_NAME)
#undef SEL_OPTION_NAME
};

const char* sel_option_name(sel_option_id id) {
    return (uint32_t)id < SEL_OPTION_COUNT ? k_option_names[id] : NULL;
}

const char* sel_play_state_name(sel_play_state s) {
    switch (s) {
    case SEL_PLAYING:
        return "playing";
    case SEL_PAUSED:
        return "paused";
    case SEL_STOPPED:
    default:
        return "stopped";
    }
}

/* ---- event emission -------------------------------------------------- */

static void evt_init(sel_message* m, sel_evt_id id) {
    memset(m, 0, sizeof *m);
    m->kind = SEL_MSG_EVT;
    m->id = id;
}

static void evt_str(sel_message* m, const char* s) {
    sel_arg* a = &m->args[m->argc++];
    a->type = SEL_ARG_STR;
    a->v.s = s;
}

static void evt_int(sel_message* m, int32_t v) {
    sel_arg* a = &m->args[m->argc++];
    a->type = SEL_ARG_INT;
    a->v.i = v;
}

static void evt_uint(sel_message* m, uint32_t v) {
    sel_arg* a = &m->args[m->argc++];
    a->type = SEL_ARG_UINT;
    a->v.u = v;
}

static void evt_tags(sel_message* m, const sel_tag* t) {
    sel_arg* a = &m->args[m->argc++];
    a->type = SEL_ARG_TAGS;
    a->v.t = t;
}

/* The slot's metadata as engine UTF-8 (I444). The event queue holds the pointer, so the copy lives in the slot. */
static const sel_tag* slot_meta(sel_slot* sl) {
    const sel_tag* meta = sl->rp_metadata != NULL ? sl->rp_metadata(sl->rp_state) : NULL;

    return meta != NULL ? sel_meta_utf8(meta, sl->meta_out, SEL_META_UTF8_TAGS, sl->meta_text, sizeof sl->meta_text)
                        : NULL;
}

static void emit(sel_engine* e, const sel_message* m) {
    if (!sel_spsc_push(&e->evt_q, m)) {
        e->evt_dropped++;
        e->host->log(e->host, SEL_LOG_WARN, "event queue full, event dropped");
    }
}

static void emit_state(sel_engine* e) {
    sel_message m;
    evt_init(&m, SEL_EVT_STATE);
    evt_str(&m, sel_play_state_name(e->state.play));
    emit(e, &m);
}

static void emit_volume(sel_engine* e) {
    sel_message m;
    evt_init(&m, SEL_EVT_VOLUME);
    evt_int(&m, e->state.volume);
    emit(e, &m);
}

static void emit_output(sel_engine* e) {
    sel_message m;
    evt_init(&m, SEL_EVT_OUTPUT_CHANGED);
    evt_str(&m, e->state.output);
    emit(e, &m);
}

static void emit_option(sel_engine* e, uint32_t idx) {
    sel_message m;
    evt_init(&m, SEL_EVT_OPTIONS_CHANGED);
    evt_str(&m, k_option_names[idx]);
    evt_str(&m, e->state.options[idx]);
    emit(e, &m);
}

/* Emits now, or marks for the END flush while a batch is open. */
static void changed(sel_engine* e, uint32_t bit) {
    if (e->in_batch) {
        e->pending |= bit;
        return;
    }
    if (bit == PENDING_STATE) {
        emit_state(e);
    } else if (bit == PENDING_VOLUME) {
        emit_volume(e);
    } else if (bit == PENDING_OUTPUT) {
        emit_output(e);
    } else {
        uint32_t i;
        for (i = 0; i < (uint32_t)SEL_OPTION_COUNT; i++) {
            if (bit == (PENDING_OPTION_BASE << i)) {
                emit_option(e, i);
            }
        }
    }
}

static void flush_pending(sel_engine* e) {
    uint32_t i;
    uint32_t pending = e->pending;
    e->pending = 0;
    if (pending & PENDING_STATE) {
        emit_state(e);
    }
    if (pending & PENDING_VOLUME) {
        emit_volume(e);
    }
    if (pending & PENDING_OUTPUT) {
        emit_output(e);
    }
    for (i = 0; i < (uint32_t)SEL_OPTION_COUNT; i++) {
        if (pending & (PENDING_OPTION_BASE << i)) {
            emit_option(e, i);
        }
    }
}

static void copy_str(char* dst, size_t cap, const char* src) {
    size_t n = src ? strlen(src) : 0;
    if (n >= cap) {
        n = cap - 1;
    }
    memcpy(dst, src ? src : "", n);
    dst[n] = '\0';
}

void sel_engine_scan_wait(sel_engine* e, sel_event_sink sink, void* ctx) {
    while (e->scan_running || e->sync_running || e->search_running || search_queued(e)) {
#if defined(__unix__) || defined(__APPLE__)
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 1000000L;
        nanosleep(&ts, NULL);
#endif
        sel_engine_pump(e, sink, ctx);
    }
}

void sel_engine_report_error(sel_engine* e, const char* code, const char* detail) {
    sel_message m;
    char* slot = e->error_detail[e->error_slot++ & 7u];
    snprintf(e->last_error, sizeof e->last_error, "%s%s%s", code, detail != NULL ? " " : "", detail != NULL ? detail : "");
    if (strcmp(code, "open_failed") == 0 || strcmp(code, "no_replayer") == 0 || strcmp(code, "unsupported_kind") == 0 ||
        strcmp(code, "replayer_incomplete") == 0 || strcmp(code, "replayer_load_failed") == 0) {
        memcpy(e->last_play_error, e->last_error, sizeof e->last_play_error);
    }
    evt_init(&m, SEL_EVT_ERROR);
    evt_str(&m, code);
    if (detail) {
        copy_str(slot, SEL_ERROR_DETAIL_MAX, detail);
        evt_str(&m, slot);
    }
    emit(e, &m); /* errors are never deferred */
}

static void emit_log(sel_engine* e, const char* a, const char* b) {
    sel_message m;
    char* slot = e->log_line[e->log_slot++ & 7u];
    snprintf(slot, SEL_LOG_LINE_MAX, "%s %s", a, b ? b : "");
    evt_init(&m, SEL_EVT_LOG);
    evt_str(&m, slot);
    emit(e, &m);
}

/* One RESULT line answering the verb being dispatched. The text is copied, so it may live on the caller's stack. A
 * line that does not fit the arena (or is over SEL_RESULT_LINE_MAX) is dropped and one result_truncated ERROR is
 * emitted per pump; the control layer then answers the whole command with that error. */
static void open_progress_live(const sel_engine* e, sel_open_progress* out);

static void emit_result(sel_engine* e, const char* text) {
    size_t len = strlen(text);
    sel_message m;
    char* dst;

    if (len > SEL_RESULT_LINE_MAX || e->result_used + len + 1u > SEL_RESULT_ARENA_MAX) {
        if (!e->result_overflow) {
            e->result_overflow = 1;
            sel_engine_report_error(e, "result_truncated", NULL);
        }
        return;
    }
    dst = e->result_arena + e->result_used;
    memcpy(dst, text, len + 1u);
    e->result_used += (uint32_t)len + 1u;
    evt_init(&m, SEL_EVT_RESULT);
    evt_str(&m, dst);
    emit(e, &m);
}

/* ---- handlers -------------------------------------------------------- */

static void set_play(sel_engine* e, sel_play_state s) {
    if (e->state.play != s) {
        e->state.play = s;
        changed(e, PENDING_STATE);
    }
}

static void cmd_PAUSE(sel_engine* e, const sel_message* m) {
    (void)m;
    if (e->state.play == SEL_PLAYING) {
        set_play(e, SEL_PAUSED);
    } else if (e->state.play == SEL_PAUSED) {
        set_play(e, SEL_PLAYING);
    }
}

static void cmd_PAUSE_PLAYBACK(sel_engine* e, const sel_message* m) {
    const char* v = m->argc ? m->args[0].v.s : "";
    if (strcmp(v, "on") == 0) {
        if (e->state.play == SEL_PLAYING) {
            set_play(e, SEL_PAUSED);
        }
    } else if (strcmp(v, "off") == 0) {
        if (e->state.play == SEL_PAUSED) {
            set_play(e, SEL_PLAYING);
        }
    } else {
        sel_engine_report_error(e, "argument_type", "PAUSE_PLAYBACK");
    }
}

/* I1415: ends the open in progress; the playing slot is not touched, so the previous song keeps playing. */
static void cmd_CANCEL_OPEN(sel_engine* e, const sel_message* m) {
    (void)m;
    if (!lib_read_idle(&e->rd_fetch)) SEL_ATOMIC_INC_REL(&e->fetch_cancel); /* I1416b: a LIBRARY_FETCH in flight ends too */
    if (!e->op_active) return;
    SEL_ATOMIC_INC_REL(&e->open_cancel);
    if (e->deferred == SEL_BEGIN_OPEN) {
        e->deferred = 0;
        e->pm_wait = 0;
    }
    e->op_active = 0;
}

static void cmd_STOP(sel_engine* e, const sel_message* m) {
    cmd_CANCEL_OPEN(e, m); /* I1416a: STOP ends the open in progress (its rd_play download or stream head wait) too */
    e->sf_wait = -1; /* I710ga4: a stopped player does not re-open a song when a system file lands */
    set_play(e, SEL_STOPPED);
}

static void cmd_VOLUME(sel_engine* e, const sel_message* m) {
    const sel_arg* a = &m->args[0];
    int32_t v = (a->flags & SEL_ARG_RELATIVE) ? e->state.volume + a->v.i : a->v.i;
    if (v < 0) {
        v = 0;
    }
    if (v > 100) {
        v = 100;
    }
    e->state.volume = v;
    changed(e, PENDING_VOLUME);
}

/* The mask is a state field (the snapshot shows it) and a VOICE event. The
 * audio thread reads it every render call; a 32-bit store is atomic enough. */
static void set_mute_mask(sel_engine* e, uint32_t mask) {
    static const sel_tag no_tags[1] = {{SEL_TAG_END, 0}};
    sel_message m;
    e->state.mute_mask = mask;
    e->mutes++;
    evt_init(&m, SEL_EVT_VOICE);
    evt_uint(&m, mask);
    evt_tags(&m, no_tags);
    emit(e, &m);
}

/* MUTE <voice> on|off|toggle: voices count from 1. A voice beyond 32 is a
 * range error; a voice the loaded song lacks is accepted (the mask outlives
 * the song) so the mask is the same on every replayer. */
static void cmd_MUTE(sel_engine* e, const sel_message* m) {
    uint32_t v = m->args[0].v.u;
    const char* how = m->args[1].v.s;
    uint32_t bit, mask = e->state.mute_mask;
    if (v < 1u || v > 32u) {
        sel_engine_report_error(e, "range", "MUTE");
        return;
    }
    bit = 1u << (v - 1u);
    if (strcmp(how, "on") == 0) {
        mask |= bit;
    } else if (strcmp(how, "off") == 0) {
        mask &= ~bit;
    } else if (strcmp(how, "toggle") == 0) {
        mask ^= bit;
    } else {
        sel_engine_report_error(e, "range", "MUTE");
        return;
    }
    set_mute_mask(e, mask);
}

/* SOLO <voice>: mute every other voice of the loaded song; SOLO 0 clears the
 * mask. The song's channel count comes from the tracker geometry (RENDER
 * replayers report no voices), else the voice count, else all 32 bits. */
static void cmd_SOLO(sel_engine* e, const sel_message* m) {
    uint32_t v = m->args[0].v.u;
    uint32_t n = 32u;
    sel_rp_tracker_info ti;
    const sel_slot* sl = e->act < SEL_SLOT_COUNT ? &e->slot[e->act] : NULL;
    if (v > 32u) {
        sel_engine_report_error(e, "range", "SOLO");
        return;
    }
    if (sel_engine_tracker_info(e, 0, &ti) && ti.channels > 0u && ti.channels < 32u) {
        n = ti.channels;
    } else if (sl != NULL && sl->busy && sl->rp_info.voice_count > 0u && sl->rp_info.voice_count < 32u) {
        n = sl->rp_info.voice_count;
    }
    set_mute_mask(e, v == 0u ? 0u : (n >= 32u ? 0xFFFFFFFFu : ((1u << n) - 1u)) & ~(1u << (v - 1u)));
}

/* PITCH <cents>: scales every voice's resample step (VOICE kind) or the
 * replayer's pitch factor (RENDER kind, RP_SET_SPEED) by 2^(cents / 1200). */
static void cmd_PITCH(sel_engine* e, const sel_message* m) {
    const sel_arg* a = &m->args[0];
    int32_t c = (a->flags & SEL_ARG_RELATIVE) ? e->state.pitch_cents + a->v.i : a->v.i;
    if (c < -SEL_PITCH_MAX_CENTS || c > SEL_PITCH_MAX_CENTS) {
        sel_engine_report_error(e, "range", "PITCH");
        return;
    }
    e->state.pitch_cents = c;
    e->state.pitch_q16 = sel_pitch_q16[c + SEL_PITCH_MAX_CENTS];
}

/* TEMPO <percent>: -50..100, 100 percent doubles the tick rate. VOICE kind
 * shortens or lengthens the scheduler's tick interval; RENDER kind passes the
 * factor to RP_SET_SPEED. */
static void cmd_TEMPO(sel_engine* e, const sel_message* m) {
    const sel_arg* a = &m->args[0];
    int32_t t = (a->flags & SEL_ARG_RELATIVE) ? e->state.tempo_percent + a->v.i : a->v.i;
    if (t < -50 || t > 100) {
        sel_engine_report_error(e, "range", "TEMPO");
        return;
    }
    e->state.tempo_percent = t;
}

static int switch_output(sel_engine* e, const char* id);

/* Select Output. With the app's swap callback (sel_engine_set_output_switch) a different id swaps the open output at runtime: the
 * song keeps playing (the engine keeps its position; the new output pulls from it, so a stretch of audio is dropped at the swap).
 * A song handed straight to the voice sink stays on it until the next song. An id the app cannot open leaves the output as it was. */
static void cmd_OUTPUT(sel_engine* e, const sel_message* m) {
    uint32_t i, n = e->registry_count != NULL && e->registry_get != NULL ? e->registry_count() : 0;
    if (e->out_switch != NULL && strcmp(e->state.output, m->args[0].v.s) != 0) {
        if (!switch_output(e, m->args[0].v.s)) {
            sel_engine_report_error(e, "output_switch_failed", m->args[0].v.s);
            return;
        }
        e->home_output[0] = '\0'; /* a user pick ends the route-driven swap back */
    }
    copy_str(e->state.output, SEL_OUTPUT_NAME_MAX, m->args[0].v.s);
    for (i = 0; i < n; i++) { /* the output's capability decides the path (SEL_OUT_VOICES: no mixing) */
        const sel_tag* desc = e->registry_get(i);
        const char* pid = (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0);
        if (sel_tag_find(desc, SEL_PLUGIN_KIND, 0) == SEL_PLUGIN_KIND_OUTPUT && pid != NULL &&
            strcmp(pid, m->args[0].v.s) == 0) {
            e->mixed_path = !sel_hooks_has((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0), SEL_OUT_VOICES);
        }
    }
    changed(e, PENDING_OUTPUT);
}

static void order_reset(sel_engine* e);

/* Decimal text to a number; 0 when value is not a plain unsigned number. */
static int parse_uint(const char* v, uint32_t max, uint32_t* out) {
    uint32_t n = 0;
    if (*v == '\0') {
        return 0;
    }
    for (; *v; v++) {
        if (*v < '0' || *v > '9' || n > max) {
            return 0;
        }
        n = n * 10u + (uint32_t)(*v - '0');
    }
    if (n > max) {
        return 0;
    }
    *out = n;
    return 1;
}

/* Validates the options that drive the playback policy and caches their numbers
 * for the audio side. Returns 0 (and reports) for a value out of range. */
static int policy_option(sel_engine* e, sel_option_id id, const char* value) {
    uint32_t n = 0;
    switch (id) {
    case SEL_OPT_REPEAT:
        if (strcmp(value, "off") == 0) {
            e->repeat = 0;
        } else if (strcmp(value, "one") == 0) {
            e->repeat = 1;
        } else if (strcmp(value, "all") == 0) {
            e->repeat = 2;
        } else {
            return 0;
        }
        return 1;
    case SEL_OPT_LOOPS:
        if (!parse_uint(value, 1000u, &n) || n == 0) {
            return 0;
        }
        e->loops = n;
        return 1;
    case SEL_OPT_FADE_MS:
        if (!parse_uint(value, 30000u, &n)) {
            return 0;
        }
        e->fade_ms = n;
        return 1;
    case SEL_OPT_MAX_SONG_MS:
        if (!parse_uint(value, 86400000u, &n)) {
            return 0;
        }
        e->max_song_ms = n;
        return 1;
    case SEL_OPT_SILENCE_MS:
        if (!parse_uint(value, 3600000u, &n)) {
            return 0;
        }
        e->silence_ms = n;
        return 1;
    case SEL_OPT_CROSSFADE:
        if (!parse_uint(value, 10000u, &n)) {
            return 0;
        }
        e->crossfade_ms = n;
        return 1;
    default:
        return 1;
    }
}

static void set_option(sel_engine* e, sel_option_id id, const char* value) {
    if (id == SEL_OPT_CROSSFADE && !e->mixed_path && strcmp(value, "0") != 0) {
        /* A Paula-direct output owns its voices: two songs cannot be mixed (plan M1.3 I95). */
        sel_engine_report_error(e, "unsupported_path", "OPTION");
        return;
    }
    if (!policy_option(e, id, value)) {
        sel_engine_report_error(e, "range", k_option_names[id]);
        return;
    }
    if (id == SEL_OPT_RANDOM && strcmp(value, "on") == 0) {
        order_reset(e);
    }
    copy_str(e->state.options[id], SEL_OPTION_VALUE_MAX, value);
    changed(e, PENDING_OPTION_BASE << (uint32_t)id);
}

static void cmd_PLAY(sel_engine* e, const sel_message* m);
static void cmd_JAM_START(sel_engine* e, const sel_message* m);
static void cmd_JAM_END(sel_engine* e, const sel_message* m);
static void cmd_JAM_KICK(sel_engine* e, const sel_message* m);
static void cmd_SNAPSHOT_QUEUE(sel_engine* e, const sel_message* m);
static void cmd_QUEUE_CHANGES(sel_engine* e, const sel_message* m);

/* Local time of day in ms from HOSTQ_LOCAL_TIME; 0 when the host has no clock. */
static uint32_t local_ms(const sel_engine* e) {
    sel_tag ask, ans;
    ask.tag = SEL_HOSTQ_LOCAL_TIME;
    ask.value = 0;
    ans.tag = SEL_TAG_END;
    ans.value = 0;
    if (e->host->query != NULL && e->host->query(e->host, &ask, &ans) && ans.tag == SEL_HOSTQ_LOCAL_TIME) {
        return (uint32_t)ans.value % SEL_DAY_MS;
    }
    return 0;
}

static void emit_timer(sel_engine* e, uint32_t which, const char* value) {
    sel_message m;
    char* text = e->timer_text[e->timer_text_next++ % 8u];
    copy_str(text, sizeof e->timer_text[0], value);
    evt_init(&m, SEL_EVT_OPTIONS_CHANGED);
    evt_str(&m, which == 0u ? "sleep_timer" : "alarm");
    evt_str(&m, text);
    emit(e, &m);
}

/* SLEEP_TIMER minutes: 0 cancels, at most 1440. */
static void cmd_SLEEP_TIMER(sel_engine* e, const sel_message* m) {
    uint32_t min = m->args[0].v.u;
    char buf[16];
    if (min > 1440u) {
        sel_engine_report_error(e, "range", "SLEEP_TIMER");
        return;
    }
    sel_timer_set_sleep(&e->timer, min * 60000u, local_ms(e));
    if (min == 0u && e->timer.ramp_dir == SEL_RAMP_DOWN) {
        sel_timer_ramp_clear(&e->timer); /* cancelled mid-ramp: volume back at once */
    }
    snprintf(buf, sizeof buf, "%lu", (unsigned long)min * 60000ul);
    emit_timer(e, 0, buf);
}

/* ALARM HH:MM|off: one daily alarm on the local clock. */
static void cmd_ALARM(sel_engine* e, const sel_message* m) {
    const char* v = m->args[0].v.s;
    unsigned hh, mm;
    char buf[8];
    if (strcmp(v, "off") == 0) {
        sel_timer_set_alarm(&e->timer, SEL_ALARM_OFF, local_ms(e));
        emit_timer(e, 1, "off");
        return;
    }
    if (strlen(v) != 5u || v[2] != ':' || v[0] < '0' || v[0] > '9' || v[1] < '0' || v[1] > '9' || v[3] < '0' ||
        v[3] > '9' || v[4] < '0' || v[4] > '9') {
        sel_engine_report_error(e, "range", "ALARM");
        return;
    }
    hh = (unsigned)((v[0] - '0') * 10 + (v[1] - '0'));
    mm = (unsigned)((v[3] - '0') * 10 + (v[4] - '0'));
    if (hh > 23u || mm > 59u) {
        sel_engine_report_error(e, "range", "ALARM");
        return;
    }
    sel_timer_set_alarm(&e->timer, (hh * 60u + mm) * 60000u, local_ms(e));
    snprintf(buf, sizeof buf, "%02u:%02u", hh, mm);
    emit_timer(e, 1, buf);
}

/* Pump side of the timers: a finished down ramp pauses and restores the volume
 * gain; a fired alarm resumes (or starts the queue) with a rising ramp. */
static void timer_pump(sel_engine* e) {
    sel_timer* t = &e->timer;
    if (t->sleep_expired) {
        t->sleep_expired = 0;
        emit_timer(e, 0, "0");
    }
    if (t->sleep_done) {
        t->sleep_done = 0;
        sel_timer_ramp_clear(t);
        if (e->state.play == SEL_PLAYING) {
            set_play(e, SEL_PAUSED);
        }
    }
    if (t->alarm_fired) {
        t->alarm_fired = 0;
        if (e->state.play != SEL_PLAYING) {
            sel_timer_ramp_up(t, (uint32_t)((uint64_t)SEL_ALARM_RAMP_MS * e->rate / 1000u));
            cmd_PLAY(e, NULL);
        }
    }
    if (t->ramp_dir == SEL_RAMP_DOWN && e->state.play != SEL_PLAYING) {
        sel_timer_ramp_clear(t); /* paused or stopped by hand mid-ramp */
    }
}

/* REPEAT off|one|all: the repeat option. */
static void cmd_REPEAT(sel_engine* e, const sel_message* m) {
    set_option(e, SEL_OPT_REPEAT, m->args[0].v.s);
}

static void cmd_OPTION(sel_engine* e, const sel_message* m) {
    uint32_t i;
    for (i = 0; i < (uint32_t)SEL_OPTION_COUNT; i++) {
        if (strcmp(k_option_names[i], m->args[0].v.s) == 0) {
            set_option(e, (sel_option_id)i, m->args[1].v.s);
            return;
        }
    }
    sel_engine_report_error(e, "unknown_option", m->args[0].v.s);
}

/* ---- prefs ----------------------------------------------------------- */

static void emit_pref(sel_engine* e, int id) {
    sel_message m;
    evt_init(&m, SEL_EVT_PREFS_CHANGED);
    evt_str(&m, sel_prefs_key(id));
    evt_str(&m, e->prefs.value[id]);
    emit(e, &m);
}

/* The reply to PREF_GET is the PREFS_CHANGED event carrying the current value. */
static void cmd_PREF_GET(sel_engine* e, const sel_message* m) {
    int id = sel_prefs_find(m->args[0].v.s);
    if (id < 0) {
        sel_engine_report_error(e, "unknown_pref", m->args[0].v.s);
        return;
    }
    emit_pref(e, id);
}

/* The stage state follows the two prefs (output.led, mix.stereo_width) whichever way they were set: at start,
 * through FILTER_LED / MIX_STEREO_WIDTH, or through PREF_SET from a settings slider (I1504d). The stage is
 * touched only when a value changed: setting the LED resets the filter history. */
static void apply_stage_prefs(sel_engine* e, int force) {
    uint32_t led = strcmp(e->prefs.value[SEL_PREF_OUTPUT_LED], "on") == 0;
    uint32_t w = (uint32_t)strtoul(e->prefs.value[SEL_PREF_MIX_STEREO_WIDTH], NULL, 10);
    if (w > 100u) {
        w = 100u;
    }
#if defined(__amigaos__) || defined(AMIGA)
    w = 100u; /* I1504a: a saved width pref does not show on the Amiga */
#endif
    if (led != e->state.led_on || w != e->state.stereo_width || force) {
        e->state.led_on = led;
        e->state.stereo_width = w;
        sel_engine_set_stage(e, led, w);
    }
}

/* I1530e (plan B-T4): the https route follows pi.tls and the helper address whichever way they were set; the probe
 * runs only while pi.tls is on, once per address (sel_pi_available cache). Off or down: every fetch stays direct. */
static void apply_pi_tls_prefs(sel_engine* e) {
    sel_pi_tls_set(strcmp(e->prefs.value[SEL_PREF_PI_TLS], "on") == 0, e->prefs.value[SEL_PREF_PI_ADDRESS],
                   (unsigned)strtoul(e->prefs.value[SEL_PREF_PI_PORT], NULL, 10), e->prefs.value[SEL_PREF_PI_KEY], NULL);
}

static void cmd_PREF_SET(sel_engine* e, const sel_message* m) {
    int rc = sel_prefs_set(&e->prefs, m->args[0].v.s, m->args[1].v.s);
    if (rc == SEL_PREFS_SET_UNKNOWN) {
        sel_engine_report_error(e, "unknown_pref", m->args[0].v.s);
        return;
    }
    if (rc == SEL_PREFS_SET_BAD) {
        sel_engine_report_error(e, "bad_format", m->args[0].v.s);
        return;
    }
    if (e->config_dir[0] != '\0' && !sel_prefs_save(&e->prefs, e->config_dir)) {
        sel_engine_report_error(e, "prefs_save_failed", e->config_dir);
    }
    if (e->lib != NULL) {
        sel_library_set_sources_off(e->lib, e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF]);
        if (e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF][0] != '\0') { /* I1231b: a switched-off source keeps no cached search */
            /* I1305f: queued on the writer thread, never a call here: the pump must not wait on a busy library (I829). */
            if (wq_new(e, wq_cache_drop_run, NULL, e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF], NULL, NULL) != NULL) {
                wq_submit(e);
            }
        }
        sel_library_set_hide_duplicates(e->lib, e->prefs.value[SEL_PREF_LIBRARY_HIDE_DUPLICATES]);
        sel_library_scrape_set_enabled(e->lib, strcmp(e->prefs.value[SEL_PREF_LIBRARY_SCRAPE_ARTWORK], "on") == 0);
        sel_library_demozoo_set_enabled(e->lib, strcmp(e->prefs.value[SEL_PREF_ART_DEMOZOO], "on") == 0);
    }
    apply_stage_prefs(e, 0);
    apply_pi_tls_prefs(e);
    emit_pref(e, sel_prefs_find(m->args[0].v.s));
}

/* The registry descriptor of the DSP plugin `id`, or NULL. */
static const sel_tag* find_dsp(const sel_engine* e, const char* id) {
    uint32_t i, n;
    if (e->registry_count == NULL || e->registry_get == NULL) {
        return NULL;
    }
    n = e->registry_count();
    for (i = 0; i < n; i++) {
        const sel_tag* desc = e->registry_get(i);
        const char* pid = (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0);
        if (sel_tag_find(desc, SEL_PLUGIN_KIND, 0) == SEL_PLUGIN_KIND_DSP && pid != NULL && strcmp(pid, id) == 0) {
            return desc;
        }
    }
    return NULL;
}

/* Applies the LED and width state to the stage, the snapshot and the prefs. The pref is what
 * prefs.conf keeps, so the next start comes up the same (apply_stage_prefs). */
static void stage_changed(sel_engine* e, int pref_id) {
    emit_pref(e, pref_id);
    if (e->config_dir[0] != '\0' && !sel_prefs_save(&e->prefs, e->config_dir)) {
        sel_engine_report_error(e, "prefs_save_failed", e->config_dir);
    }
}

static void cmd_FILTER_LED(sel_engine* e, const sel_message* m) {
    const char* mode = m->args[0].v.s;
    uint32_t on;
    if (strcmp(mode, "on") == 0) {
        on = 1;
    } else if (strcmp(mode, "off") == 0) {
        on = 0;
    } else if (strcmp(mode, "toggle") == 0) {
        on = !e->state.led_on;
    } else {
        sel_engine_report_error(e, "argument_type", "FILTER_LED");
        return;
    }
    e->state.led_on = on;
    sel_engine_set_stage(e, on, e->state.stereo_width);
    (void)sel_prefs_set(&e->prefs, "output.led", on ? "on" : "off");
    stage_changed(e, SEL_PREF_OUTPUT_LED);
}

static void cmd_MIX_STEREO_WIDTH(sel_engine* e, const sel_message* m) {
#if defined(__amigaos__) || defined(AMIGA)
    /* I1504a: no mid/side stage on the Amiga (no software mix when not needed); Mac and host keep it. */
    (void)e;
    (void)m;
    return;
#else
    const sel_arg* a = &m->args[0];
    int32_t v = (a->flags & SEL_ARG_RELATIVE) ? (int32_t)e->state.stereo_width + a->v.i : a->v.i;
    char text[16];
    if (v < 0) {
        v = 0;
    }
    if (v > 100) {
        v = 100;
    }
    e->state.stereo_width = (uint32_t)v;
    sel_engine_set_stage(e, e->state.led_on, (uint32_t)v);
    snprintf(text, sizeof text, "%d", (int)v);
    (void)sel_prefs_set(&e->prefs, "mix.stereo_width", text);
    stage_changed(e, SEL_PREF_MIX_STEREO_WIDTH);
#endif
}

/* DSP <name> on|off. The chain only exists on the mixed path: a Paula-direct
 * output plays voices without any PCM to filter. */
static void cmd_DSP(sel_engine* e, const sel_message* m) {
    const char* name = m->args[0].v.s;
    const char* mode = m->args[1].v.s;
    const sel_tag* desc = find_dsp(e, name);
    int on;
    if (desc == NULL) {
        sel_engine_report_error(e, "unknown_dsp", name);
        return;
    }
    if (strcmp(mode, "on") == 0) {
        on = 1;
    } else if (strcmp(mode, "off") == 0) {
        on = 0;
    } else {
        sel_engine_report_error(e, "argument_type", "DSP");
        return;
    }
    if (!on) {
        sel_dsp_chain_disable(&e->dsp, (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0));
        return;
    }
    if (!e->mixed_path) {
        sel_engine_report_error(e, "unsupported_path", "DSP");
        return;
    }
    if (!sel_dsp_chain_enable(&e->dsp, e->host, (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0),
                              sel_plugin_resolve((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0)), e->rate)) { /* I1193b-M1 */
        sel_engine_report_error(e, "dsp_failed", name);
    }
}

static void cmd_COMMANDS(sel_engine* e, const sel_message* m) {
    uint32_t i;
    (void)m;
    for (i = 0; i < SEL_CMD_COUNT; i++) {
        char line[SEL_RESULT_LINE_MAX + 1u];
        const char* names = sel_cmd_argnames(i);
        snprintf(line, sizeof line, "%s%s%s\t%s\targs=%s area=%s", sel_cmd_name(i), names[0] ? " " : "", names,
                 sel_cmd_label(i), sel_cmd_args(i), sel_cmd_area(i));
        emit_result(e, line);
    }
}

static void cmd_EVENTS(sel_engine* e, const sel_message* m) {
    uint32_t i;
    (void)m;
    for (i = 0; i < SEL_EVT_COUNT; i++) {
        char line[SEL_RESULT_LINE_MAX + 1u];
        snprintf(line, sizeof line, "%s %s", sel_evt_name(i), sel_evt_args(i));
        emit_result(e, line);
    }
}

/* I1543a: AUTH and IDLE on a local channel (control socket, ARexx, CLI). Those are trusted already, so AUTH is accepted; the
 * TCP remote server (plugins/shared/remote/remote_proto.c) checks the token and parks IDLE itself before a line reaches the
 * engine. Here IDLE only checks the event names and returns at once: a one-line channel cannot wait. */
static void cmd_AUTH(sel_engine* e, const sel_message* m) {
    (void)e;
    (void)m;
}

static void cmd_IDLE(sel_engine* e, const sel_message* m) {
    uint32_t i;
    for (i = 0; i < m->argc; i++) {
        if (!sel_evt_by_name(m->args[i].v.s, NULL)) {
            sel_engine_report_error(e, "unknown_event", m->args[i].v.s);
            return;
        }
    }
}

static void cmd_TAGTYPES(sel_engine* e, const sel_message* m) {
    uint32_t count, i;
    const sel_tag_info* table = sel_tag_table(&count);
    (void)m;
    for (i = 0; i < count; i++) {
        if ((table[i].tag & 0xF000u) == 0x8000u) {
            emit_result(e, table[i].name);
        }
    }
}

/* STATUS: one RESULT line per field, key=value, values unquoted (plan M4-AX section 4.1). */
static void cmd_STATUS(sel_engine* e, const sel_message* m) {
    const sel_state* st = &e->state;
    const sel_tag* meta = st->song.meta;
    const char* title = meta != NULL ? (const char*)sel_tag_find(meta, SEL_META_TITLE, 0) : NULL;
    const char* composer = meta != NULL ? (const char*)sel_tag_find(meta, SEL_META_AUTHOR, 0) : NULL;
    char line[SEL_RESULT_LINE_MAX + 1u];
    uint32_t i, pos = 0;
    (void)m;
    for (i = 0; i < st->queue_count; i++) {
        if (st->queue[i].id == st->queue_playing) {
            pos = i + 1u;
        }
    }
    snprintf(line, sizeof line, "state=%s", sel_play_state_name(st->play));
    emit_result(e, line);
    snprintf(line, sizeof line, "title=%s", title != NULL ? title : "");
    emit_result(e, line);
    snprintf(line, sizeof line, "composer=%s", composer != NULL ? composer : "");
    emit_result(e, line);
    snprintf(line, sizeof line, "path=%s", st->song.path != NULL ? st->song.path : "");
    emit_result(e, line);
    if (st->song.video_url != NULL) {
        snprintf(line, sizeof line, "video_url=%.200s", st->song.video_url);
        emit_result(e, line);
    }
    snprintf(line, sizeof line, "subsong=%u/%u", (unsigned)st->song.subsong, (unsigned)st->song.subsong_count);
    emit_result(e, line);
    snprintf(line, sizeof line, "position_ms=%u", (unsigned)st->song.position_ms);
    emit_result(e, line);
    snprintf(line, sizeof line, "duration_ms=%u", (unsigned)st->song.duration_ms);
    emit_result(e, line);
    snprintf(line, sizeof line, "volume=%d", (int)st->volume);
    emit_result(e, line);
    snprintf(line, sizeof line, "repeat=%.*s", (int)(sizeof line - sizeof "repeat="), st->options[SEL_OPT_REPEAT]);
    emit_result(e, line);
    snprintf(line, sizeof line, "random=%.*s", (int)(sizeof line - sizeof "random="), st->options[SEL_OPT_RANDOM]);
    emit_result(e, line);
    snprintf(line, sizeof line, "queue_pos=%u/%u", (unsigned)pos, (unsigned)st->queue_count);
    emit_result(e, line);
    /* the text of the latest failure: over ARexx RC=10 carries only a number, so a script reads the reason here */
    {
        static const char* const phase[] = {"none", "connecting", "downloading", "unpacking", "starting", "buffering"};
        sel_open_progress op;
        open_progress_live(e, &op);
        snprintf(line, sizeof line, "open=%s", phase[op.active && op.phase <= SEL_OPEN_BUFFERING ? op.phase : 0u]); /* I285z2b: UI hook for "Buffering" */
        emit_result(e, line);
        snprintf(line, sizeof line, "open_ms=%u", (unsigned)(op.active ? op.elapsed_ms : 0u));
        emit_result(e, line);
        snprintf(line, sizeof line, "prewarm_hits=%u", (unsigned)sel_stream_prewarm_hits());
        emit_result(e, line);
    }
    if (e->jam_url[0] != '\0') { /* I1544: the join link, so a script (ctest jam-party-reach-live) can reach the guest server */
        snprintf(line, sizeof line, "jam_url=%.*s", (int)(sizeof line - sizeof "jam_url="), e->jam_url);
        emit_result(e, line);
    }
    snprintf(line, sizeof line, "last_play_error=%.*s", (int)(sizeof line - sizeof "last_play_error="), e->last_play_error);
    emit_result(e, line);
    snprintf(line, sizeof line, "last_error=%.*s", (int)(sizeof line - sizeof "last_error="), e->last_error);
    emit_result(e, line);
}

/* QUIT: the engine owns no run loop, so it only holds the request; the shell takes it between turns. Inside BEGIN it
 * waits for END (plan M4-AX section 4.2). */
static void cmd_QUIT(sel_engine* e, const sel_message* m) {
    (void)m;
    if (e->in_batch) {
        e->quit_at_end = 1;
    } else {
        e->quit = 1;
    }
}

static void cmd_BEGIN(sel_engine* e, const sel_message* m) {
    (void)m;
    e->in_batch = 1;
}

static void cmd_END(sel_engine* e, const sel_message* m) {
    (void)m;
    e->in_batch = 0;
    if (e->quit_at_end) {
        e->quit_at_end = 0;
        e->quit = 1;
    }
    flush_pending(e);
}

/* ---- songs ----------------------------------------------------------- */

/* RP_POSITION into the slot's display fields. Runs on the thread that owns
 * the replayer instance: the audio thread after each render call, or the
 * pump thread while the slot is still unpublished. The pump only reads the
 * copies, so it never touches the replayer while it renders. */
static void sample_position(sel_slot* sl) {
    sel_rp_position p;
    if (sl->rp_position != NULL && sl->rp_position(sl->rp_state, &p)) {
        sl->pos_order = p.order;
        sl->pos_row = p.row;
        sl->pos_pattern = p.pattern;
        sl->pos_valid = 1;
    }
}

static void emit_position(sel_engine* e, sel_slot* sl) {
    sel_message m;
    uint32_t seconds = sl->song_frames / e->rate;
    evt_init(&m, SEL_EVT_POSITION);
    evt_uint(&m, sl->subsong);
    evt_uint(&m, sl->ticks);
    evt_uint(&m, seconds);
    evt_uint(&m, sl->song_frames);
    if (sl->pos_valid) {
        evt_uint(&m, sl->pos_order);
        evt_uint(&m, sl->pos_row);
        evt_uint(&m, sl->pos_pattern);
    }
    sl->pos_emitted = seconds;
    emit(e, &m);
}

/* Scrobble rule (I177, last.fm): a song longer than 30 s is due once it has played half its length or 4 minutes,
 * whichever comes first. A song of unknown length (duration 0) is due at the 4 minute mark. */
#define SEL_SCROBBLE_MIN_MS 30000u
#define SEL_SCROBBLE_CAP_MS 240000u

static void scrobble_check(sel_engine* e, sel_slot* sl) {
    uint32_t dur = (uint32_t)sel_tag_find(sl->rp_metadata != NULL ? sl->rp_metadata(sl->rp_state) : NULL,
                                          SEL_META_DURATION_MS, 0);
    uint32_t due = SEL_SCROBBLE_CAP_MS;
    uint32_t played = (uint32_t)((uint64_t)sl->song_frames * 1000u / e->rate);
    sel_message ev;

    if (sl->scrobbled) return;
    if (dur != 0) {
        if (dur <= SEL_SCROBBLE_MIN_MS) return;
        if (dur / 2u < due) due = dur / 2u;
    }
    if (played < due) return;
    sl->scrobbled = 1;
    e->scrobble_due++;
    evt_init(&ev, SEL_EVT_SCROBBLE_DUE);
    emit(e, &ev);
}

/* Pump thread only: RP_CLOSE and free; the audio thread no longer mixes the slot. */
static void leveler_writeback(sel_engine* e, sel_slot* sl);

static void close_slot(sel_engine* e, sel_slot* sl) {
    leveler_writeback(e, sl);
    sl->lev_on = 0;
    if (sl->rp_state != NULL) {
        SEL_SEG_GUARDED(sl->rp_close(sl->rp_state), (void)0); /* 8c4f: a module abort() in close is dropped */
        sl->rp_state = NULL;
        sel_plugin_hold(sl->rp_hooks, 0);
        sl->rp_hooks = NULL;
    }
    if (sl->stream != NULL) {
        sel_live_close(sl->stream); /* ends the download thread; the replayer is already closed */
        sl->stream = NULL;
    }
    if (sl->fstream != NULL) {
        sel_file_stream_close(sl->fstream);
        sl->fstream = NULL;
    }
    if (sl->song_data != NULL) {
        e->host->mem_free(e->host, sl->song_data);
        sl->song_data = NULL;
    }
    if (sl->path != NULL) {
        e->host->mem_free(e->host, sl->path);
        sl->path = NULL;
    }
    if (sl->video != NULL) {
        e->host->mem_free(e->host, sl->video);
        sl->video = NULL;
    }
    sl->frames_left = 0;
    sl->ended = 0;
    sl->reported = 0;
    sl->scrobbled = 0;
    sl->last_tick = 0;
    memset(&sl->pol, 0, sizeof sl->pol);
    sl->hw = 0;
    sl->busy = 0;
}

/* Gives the sound hardware back from every HW-kind slot but `keep` (I219): one replayer owns Paula at a time. */
static void release_hw_slots(sel_engine* e, const sel_slot* keep) {
    uint32_t i;
    for (i = 0; i < SEL_SLOT_COUNT; i++) {
        sel_slot* o = &e->slot[i];
        if (o != keep && o->busy && o->hw && o->rp_state != NULL && o->rp_hw_release != NULL) {
            o->rp_hw_release(o->rp_state);
        }
    }
}

/* Output handover before a song starts (I219): routing SEL_ROUTE_HANDOVER closes the app's output, any other
 * routing reopens it once the HW replayer has given the hardware back. */
static void handover_for(sel_engine* e, const sel_slot* sl, uint32_t route) {
    release_hw_slots(e, sl);
    if (route == SEL_ROUTE_HANDOVER && !e->handed_over) {
        if (e->handover != NULL) {
            e->handover(e->handover_ctx, 1);
        }
        e->handed_over = 1;
        SEL_THREAD_UNMARK_AUDIO(e); /* no output thread now: the pump renders (hw_clock) */
        e->hw_clock_ms = e->host->clock_ms(e->host);
        e->hw_handovers++;
    } else if (route != SEL_ROUTE_HANDOVER && e->handed_over) {
        if (e->handover == NULL || e->handover(e->handover_ctx, 0)) {
            e->handed_over = 0;
        }
    }
}

/* The PCM sink a mixer-routed song needs when the open output only plays voices (I532, design section 5): AHI when
 * the machine lists it, else paula14 on a machine with Paula. One row per candidate: its id, and the entry of the
 * machine's SEL_MACHINE_AUDIO list that makes it available. It must be a registered output without SEL_OUT_VOICES. */
static const char* pcm_output_for(const sel_engine* e) {
    static const struct {
        const char* id;
        const char* needs;
    } k_pcm[] = {{"ahi", "ahi"}, {"paula14", "paula"}};
    uint32_t i, j, n = e->registry_count != NULL && e->registry_get != NULL ? e->registry_count() : 0;
    for (i = 0; i < sizeof k_pcm / sizeof k_pcm[0]; i++) {
        if (!sel_library_csv_has(e->audio_list, k_pcm[i].needs)) {
            continue;
        }
        for (j = 0; j < n; j++) {
            const sel_tag* desc = e->registry_get(j);
            const char* pid = (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0);
            if (sel_tag_find(desc, SEL_PLUGIN_KIND, 0) == SEL_PLUGIN_KIND_OUTPUT && pid != NULL && strcmp(pid, k_pcm[i].id) == 0 &&
                !sel_hooks_has((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0), SEL_OUT_VOICES)) {
                return pid;
            }
        }
    }
    return NULL;
}

/* Swaps the app's output to `id` through the app callback, then tells the engine what the output is. */
static int switch_output(sel_engine* e, const char* id) {
    uint32_t i, n = e->registry_count != NULL && e->registry_get != NULL ? e->registry_count() : 0;
    for (i = 0; i < n; i++) {
        const sel_tag* desc = e->registry_get(i);
        const char* pid = (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0);
        if (sel_tag_find(desc, SEL_PLUGIN_KIND, 0) == SEL_PLUGIN_KIND_OUTPUT && pid != NULL && strcmp(pid, id) == 0) {
            if (!e->out_switch(e->out_switch_ctx, pid)) {
                return 0;
            }
            sel_engine_set_output(e, sel_plugin_resolve((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0))); /* I1193b-M1 */
            copy_str(e->state.output, SEL_OUTPUT_NAME_MAX, pid);
            changed(e, PENDING_OUTPUT);
            return 1;
        }
    }
    return 0;
}

/* Output follows the route (I532): a song routed to the mixer needs a PCM sink, and a voice-only output (Paula)
 * discards PCM, so the song would play silent while its position moves. Swap to a PCM sink for it, and back to the
 * voice output once a song goes to the voice sink directly. */
static void follow_route(sel_engine* e, uint32_t route) {
    if (e->out_switch == NULL) {
        return;
    }
    if (route == SEL_ROUTE_MIXER && !e->mixed_path) {
        const char* pcm = pcm_output_for(e);
        if (pcm != NULL) {
            char home[SEL_OUTPUT_NAME_MAX];
            copy_str(home, SEL_OUTPUT_NAME_MAX, e->state.output);
            if (switch_output(e, pcm)) {
                copy_str(e->home_output, SEL_OUTPUT_NAME_MAX, home);
            }
        }
    } else if (route == SEL_ROUTE_DIRECT && e->home_output[0] != '\0') {
        char home[SEL_OUTPUT_NAME_MAX];
        copy_str(home, SEL_OUTPUT_NAME_MAX, e->home_output);
        if (switch_output(e, home)) {
            e->home_output[0] = '\0';
        }
    }
}

/* Fresh mixer and scheduler, then the replayer's start. */
/* I434f: the catalogue length of the slot's current subsong (0-based) in ms: entry `subsong` of the song's `lengths_ms` sticker,
 * which the HVSC sync wrote from Songlengths.md5 (plugins/sources/hvsc). The read never waits (I829): a busy library leaves
 * cat_retry set and lib_reads_collect asks again. 0 when there is no library, sticker or entry. */
uint32_t sel_engine_catalogue_lengths; /* sentinel: lookups that found a length (tests/engine/playsid_test.c) */
static void catalogue_length_read(sel_engine* e, sel_slot* sl) {
    char key[SEL_DEFERRED_PATH_MAX + 8], v[SEL_STICKER_VALUE_MAX];
    const char* p = v;
    uint32_t sub = sl->subsong, d0, ms = 0;
    int was, got;
    const char* site;
    const sel_play_meta* pm;
    if (sl->cat_sub == sub + 1u) return;
    sl->cat_retry = 0;
    if (e->lib == NULL || sl->path == NULL || !sel_song_key_of(sl->path, key, sizeof key)) {
        sl->cat_sub = sub + 1u;
        sl->cat_ms = 0;
        return;
    }
    pm = play_meta_find(e, sl->path); /* the song-start read already holds the sticker (I906g): no library call on this thread */
    if (pm != NULL) {
        got = pm->has_lengths;
        if (got) snprintf(v, sizeof v, "%s", pm->lengths);
        d0 = sel_library_deferred();
    } else {
        d0 = sel_library_deferred();
        was = sel_library_nowait(1);
        site = sel_library_site("catalogue_length_read");
        got = sel_library_sticker_get(e->lib, key, "lengths_ms", v, sizeof v);
        sel_library_site(site);
        sel_library_nowait(was);
    }
    if (sel_library_deferred() != d0) { /* busy library: no answer yet, the pump asks again */
        sl->cat_retry = sub + 1u;
        return;
    }
    if (got) {
        while (sub-- > 0u && p != NULL) {
            p = strchr(p, ',');
            if (p != NULL) p++;
        }
        if (p != NULL) ms = (uint32_t)strtoul(p, NULL, 10);
    }
    if (ms != 0u) sel_engine_catalogue_lengths++;
    sl->cat_sub = sl->subsong + 1u;
    sl->cat_ms = ms;
}

static uint32_t songlen_db_ms(sel_engine* e, sel_slot* sl);
static const sel_search_hit* search_find(sel_engine* e, const char* key, const char** source);

/* I434f: THE song length (ms, 0 = unknown) of the slot's current subsong; the display duration and the hardware replayer's
 * end (rp_hw_length) both come from here. Order: what the player itself published (exact for the tune), then the user's
 * songlengths.bin (I605: an explicit local file), then the catalogue sticker (a synced default that may lag the file). */
static uint32_t song_length_ms(sel_engine* e, sel_slot* sl) {
    uint32_t ms = 0u;
    if (sl->rp_state != NULL && sl->rp_metadata != NULL) ms = (uint32_t)sel_tag_find(sl->rp_metadata(sl->rp_state), SEL_META_DURATION_MS, 0);
    if (ms == 0u) ms = songlen_db_ms(e, sl);
    if (ms == 0u) catalogue_length_read(e, sl); /* I434: every replayer kind, not only the hardware path */
    if (ms == 0u && sl->cat_sub == sl->subsong + 1u) ms = sl->cat_ms;
    if (ms == 0u && sl->path != NULL) { /* I285l: the search hit's length (a pipe stream has none of its own) */
        /* YT-SEEK-QUEUE-D4F7: every queued hit still in the table, not only the one hit_len remembers (the song-start sticker read can
         * run before the pin op wrote lengths_ms, and hit_len holds only the first hit of the last pin) */
        const sel_search_hit* hit = search_find(e, sl->path, NULL);
        if (hit != NULL) ms = hit->duration * 1000u;
        if (ms == 0u && e->hit_len_key[0] != '\0' && strcmp(sl->path, e->hit_len_key) == 0) ms = e->hit_len_ms;
    }
    return ms;
}

/* Hardware kind: tell the replayer the song length once the catalogue read has landed. Called after rp_start and again when a
 * deferred read arrives (the replayer then ends the tune on its next poll when the clock is already past the length). */
static void hw_length_apply(sel_engine* e, sel_slot* sl) {
    catalogue_length_read(e, sl); /* I434: also for a render-kind replayer, whose duration comes from song_length_ms */
    if (sl->rp_hw_length == NULL) return;
    if (sl->cat_retry == 0u) sl->rp_hw_length(sl->rp_state, song_length_ms(e, sl));
}

static int start_subsong(sel_engine* e, sel_slot* sl, uint32_t subsong) {
    int rc;
    sl->rp_render_calls = 0;
    sl->rendered_frames = 0;
    {
        uint32_t route = sel_engine_route(sl->hw ? SEL_RP_KIND_HW : (sl->rp_render != NULL ? SEL_RP_KIND_RENDER : SEL_RP_KIND_VOICE),
                                          sl->rp_info.voice_count, e->voice_sink != NULL, e->voice_max);
        handover_for(e, sl, route);
        follow_route(e, route);
    }
    if (sl->hw) { /* the replayer plays through the hardware on its own clock; the engine only counts time */
        sl->frames_left = 0;
        sl->ticks = 0;
        sl->song_frames = 0;
        sl->pos_emitted = 0;
        sl->ended = 0;
        sl->reported = 0;
        sl->scrobbled = 0;
        sl->last_tick = 0;
        sl->applied_pause = 0;
        memset(&sl->pol, 0, sizeof sl->pol);
        sl->subsong = subsong;
        e->route_direct = 0;
        SEL_SEG_GUARDED(rc = sl->rp_start(sl->rp_state, subsong, e->rate, NULL), rc = 0);
        if (rc) {
            e->hw_starts++;
            hw_length_apply(e, sl);
        } else {
            handover_for(e, sl, SEL_ROUTE_MIXER); /* the hardware stays free: give the output back */
        }
        return rc;
    }
    if (sl->rp_render != NULL) {
        sl->frames_left = 0;
        sl->ticks = 0;
        sl->song_frames = 0;
        sl->pos_emitted = 0;
        sl->ended = 0;
        sl->reported = 0;
        sl->scrobbled = 0;
        sl->last_tick = 0;
        memset(&sl->pol, 0, sizeof sl->pol);
        sl->subsong = subsong;
        SEL_SEG_GUARDED(rc = sl->rp_start(sl->rp_state, subsong, e->rate, NULL), rc = 0);
        return rc;
    }
    sel_mixer_init(&sl->mixer, e->rate, sl->rp_info.voice_count, e->resampler);
    sel_scheduler_init(&sl->sched, sl->rp_info.timebase_hz, e->rate);
    sl->frames_left = 0;
    sl->ticks = 0;
    sl->song_frames = 0;
    sl->pos_emitted = 0;
    sl->ended = 0;
    sl->reported = 0;
    sl->scrobbled = 0;
    sl->last_tick = 0;
    memset(&sl->pol, 0, sizeof sl->pol);
    sl->subsong = subsong;
    e->route_direct = sel_engine_voice_route(sl->rp_info.voice_count, e->voice_sink != NULL, e->voice_max) == SEL_ROUTE_DIRECT;
    SEL_SEG_GUARDED(rc = sl->rp_start(sl->rp_state, subsong, e->rate, e->route_direct ? e->voice_sink : sel_mixer_voices(&sl->mixer)),
                    rc = 0);
    return rc;
}

/* Reads the whole file into host memory; NULL when it cannot be read. */
static uint8_t* read_whole_file(sel_engine* e, const char* path, size_t* size) {
    FILE* f;
    long len;
    uint8_t* buf;

    f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = e->host->mem_alloc(e->host, (size_t)len + 1u, SEL_MEM_FAST);
    if (buf == NULL || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        if (buf != NULL) {
            e->host->mem_free(e->host, buf);
        }
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)len;
    return buf;
}

/* I1416a: the network half of read_song, split out so rd_play can run it (play_meta_run) and the pump only takes the answer. */
static void net_station(sel_engine* e, const char* path, sel_net_read* r, uint32_t start_ms) {
    /* I725c: a song of a streams source (radio-browser) plays its station URL through the stream path. */
    sel_sync_ctx sctx;
    sel_host shost;
    int sr;

    r->seekable = sel_source_key_seekable(path); /* I725f: the source answers HTTP Range (podcast) */
    memset(&sctx, 0, sizeof sctx);
    sctx.scfg.host = &e->pl_host;
    sctx.scfg.lib = e->lib;
    sel_sync_host_bind(&shost, &e->pl_host, &sctx); /* the source's play_url asks the host's net and cache folder */
    if (start_ms >= 1000u && sel_source_key_pipe_seek(path)) {
        /* I285l: a seek in a pipe source restarts the pipe at the target second (whole seconds; the engine skips the rest). */
        char at[SEL_DEFERRED_PATH_MAX + 16];
        snprintf(at, sizeof at, "%s@%u", path, (unsigned)(start_ms / 1000u));
        sr = sel_source_stream_url(&shost, at, r->path, sizeof r->path);
        r->applied_ms = sr > 0 ? start_ms / 1000u * 1000u : 0u;
    } else {
        sr = sel_source_stream_url(&shost, path, r->path, sizeof r->path);
    }
    if (sr < 0) {
        r->fail = 1;
        r->status = 0;
    } else if (sr > 0) {
        r->source = sel_source_stream_name(path);
        r->station = 1; /* I285g-5: the video URL is no longer looked up here: video_start runs it beside the playing audio */
    }
}

#if defined(SEL_LI_THREAD)
/* I285g-5 / I1540-HANG: one video lookup. state 0 running, 1 answered (the pump joins and frees it), 2 orphaned by STOP or the next
 * OPEN (the job frees itself): the Music videos curl ignores the cancel for up to 20 s, and joining it on the pump froze the GUI. */
typedef struct sel_vid_job {
    sel_engine* e;
    pthread_t th;
    int state;
    char key[SEL_STREAM_URL_MAX];
    char url[SEL_STREAM_URL_MAX];
} sel_vid_job;

static void* video_job(void* arg) {
    sel_vid_job* j = (sel_vid_job*)arg;
    sel_engine* e = j->e;
    sel_sync_ctx sctx;
    sel_host shost;
    int run = 0;

    memset(&sctx, 0, sizeof sctx);
    sctx.scfg.host = &e->pl_host;
    sctx.scfg.lib = e->lib;
    sel_sync_host_bind(&shost, &e->pl_host, &sctx);
    if (!sel_source_video_url(&shost, j->key, SEL_VIDEO_QUALITY_DEFAULT, j->url, sizeof j->url)) {
        j->url[0] = '\0';
    }
    if (!__atomic_compare_exchange_n(&j->state, &run, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        free(j); /* orphaned: nobody takes the answer */
        __atomic_fetch_sub(&e->vid_orphans, 1, __ATOMIC_ACQ_REL);
    }
    return NULL;
}
#endif

/* I285g-5, pump thread: STOP, the next OPEN and destroy end the lookup. A running one is cancelled (the source kills its helper) and
 * left to end on its own thread (I1540-HANG); an answered one is joined (it is returning) and freed. */
static void video_stop(sel_engine* e) {
#if defined(SEL_LI_THREAD)
    sel_vid_job* j = e->vid;
    char key[SEL_STREAM_URL_MAX];
    int run = 0;

    if (j == NULL) return;
    e->vid = NULL;
    snprintf(key, sizeof key, "%s", j->key); /* j may be freed by its thread once orphaned */
    __atomic_fetch_add(&e->vid_orphans, 1, __ATOMIC_ACQ_REL);
    if (__atomic_compare_exchange_n(&j->state, &run, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        /* only a lookup still in its call is cancelled: the source keeps a cancel nobody consumes for its next lookup.
         * shortcut: a job answering between the exchange and the cancel still leaves one; close it with a cancel token in the source API if seen. */
        sel_source_video_cancel(&e->pl_host, key);
        (void)pthread_detach(j->th);
        return;
    }
    __atomic_fetch_sub(&e->vid_orphans, 1, __ATOMIC_ACQ_REL);
    (void)pthread_join(j->th, NULL);
    free(j);
#else
    (void)e;
#endif
}

/* I285g-5, pump thread: 1 while a lookup for `key` is live (running, or answered and not yet taken). */
static int video_live_for(const sel_engine* e, const char* key) {
#if defined(SEL_LI_THREAD)
    return e->vid != NULL && key != NULL && strcmp(e->vid->key, key) == 0;
#else
    (void)e;
    (void)key;
    return 0;
#endif
}

/* I285g-5, pump thread: the lookup for slot idx's song (key = its source key) starts once its audio is open. A lookup still live for
 * the same key (a second OPEN of the song, the pipe restart of a SEEK) is kept and only moves to slot idx: killing it there restarted
 * a 2-5 s yt-dlp run on every such restart, so a song seeked or re-opened within that time never got its video (CTEST4-FIX). */
static void video_start(sel_engine* e, uint32_t idx, const char* key) {
    if (video_live_for(e, key)) {
        e->vid_slot = idx; /* video_take hands the answer to the slot now playing the song */
        return;
    }
    video_stop(e);
#if defined(SEL_LI_THREAD)
    {
        sel_vid_job* j = (sel_vid_job*)calloc(1u, sizeof *j);

        if (j == NULL) return;
        j->e = e;
        snprintf(j->key, sizeof j->key, "%s", key);
        if (pthread_create(&j->th, NULL, video_job, j) != 0) {
            free(j);
            return;
        }
        e->vid = j;
        e->vid_slot = idx;
    }
#else
    (void)idx;
    (void)key; /* no thread: no video (the Amiga has no video_url hook either) */
#endif
}

/* I285g-5, pump thread: a finished lookup's URL reaches its slot (published as song.video_url). */
static void video_take(sel_engine* e, sel_slot* sl) {
#if defined(SEL_LI_THREAD)
    sel_vid_job* j = e->vid;

    if (j == NULL || sl != &e->slot[e->vid_slot] || sl->path == NULL || __atomic_load_n(&j->state, __ATOMIC_ACQUIRE) != 1) {
        return;
    }
    (void)pthread_join(j->th, NULL); /* the job has stored state 1: it is returning */
    e->vid = NULL;
    if (j->url[0] != '\0' && (sl->video = e->host->mem_alloc(e->host, strlen(j->url) + 1u, SEL_MEM_FAST)) != NULL) {
        memcpy(sl->video, j->url, strlen(j->url) + 1u);
    }
    free(j);
#else
    (void)e;
    (void)sl;
#endif
}

/* `path` is the URL or pipe to read (after the station and file cache steps); `start` is the cancel_served value live streams are
 * cancelled against; `in_rd` marks the rd_play thread, where open_cancel also ends the waits. Fills r->data / live / fail / status. */
static void net_stream(sel_engine* e, const char* path, int want_live, unsigned start, int in_rd, sel_net_read* r) {
    char resolved[SEL_STREAM_URL_MAX];
    int seekable = r->seekable;
    int station = r->station;
    (void)station;
    r->streamed = 1;
#define NET_CANCELED() (SEL_ATOMIC_LOAD_ACQ(&e->cancel_gen) != SEL_ATOMIC_LOAD_ACQ(&e->cancel_served) || (in_rd && e->open_cancel != e->pm_cancel_start))
    if (sel_stream_is_url(path)) {
        /* I725a: a .pls / .m3u URL names the real stream; play the first http(s) entry it lists. */
        int rr = sel_stream_resolve(e->host, path, resolved, sizeof resolved);
        if (rr < 0) {
            r->fail = 1;
            r->status = sel_stream_status();
            return;
        }
        if (rr > 0) {
            path = resolved;
        }
    }
    if (want_live && (sel_stream_is_url(path) || sel_stream_is_pipe(path))) {
        /* I285h: a `pipe:` path (YouTube through yt-dlp) is a live stream too: sel_live reads its stdout. */
        /* I195b: start the download and hand back only its head; the rest plays while it arrives. */
        /* I196b/I196c: with OPTION record_to (a directory) set, the same single request also feeds the record sink (F36):
         * a new file per OPEN and per ICY title change. */
        const char* rec = e->state.options[SEL_OPT_RECORD_TO];
        sel_live* st = NULL;
        if (rec[0] == '\0' && sel_stream_is_pipe(path)) {
            st = sel_live_take_prewarm(path, &e->cancel_gen, start, e->host->clock_ms(e->host)); /* I285z2b: yt-dlp already resolving */
        }
        if (st == NULL && seekable && rec[0] == '\0') {
            st = sel_live_open_seekable(e->host, path, &e->cancel_gen, start);
        }
        if (st == NULL) {
            st = rec[0] != '\0' ? sel_live_open_record_dir(e->host, path, &e->cancel_gen, start, rec)
                                : sel_live_open(e->host, path, &e->cancel_gen, start);
        }
        if (st != NULL) {
            uint8_t first[10];
            uint8_t head[SEL_STREAM_HEAD];
            size_t n = 0, nfirst = 0, tag;
            uint8_t* copy;
            /* I1080: an ID3v2 tag too long to leave the probe its frames inside the head (podcast cover art, hundreds
             * of KB) is skipped as it streams: the ring never holds it and the probe sees the first frames behind it.
             * A short tag stays in the head (the title reader needs it). */
            if (in_rd && sel_stream_is_pipe(path)) e->op_phase = SEL_OPEN_BUFFERING; /* I285z2b: the helper has not sent its first byte */
            if (!sel_live_head(st, first, sizeof first, &nfirst)) {
                if (NET_CANCELED()) r->cancelled = 1;
                r->fail = 1;
                r->status = sel_live_status(st);
                sel_live_close(st);
                return;
            }
            tag = sel_id3v2_len(first, nfirst);
            if (tag + SEL_ID3_PROBE_ROOM > SEL_STREAM_HEAD && !sel_live_skip(st, tag)) {
                if (NET_CANCELED()) r->cancelled = 1;
                r->fail = 1;
                r->status = sel_live_status(st);
                sel_live_close(st);
                return;
            }
            if (!sel_live_head(st, head, sizeof head, &n)) {
                if (NET_CANCELED()) r->cancelled = 1;
                r->fail = 1;
                r->status = sel_live_status(st);
                sel_live_close(st);
                return;
            }
            copy = e->host->mem_alloc(e->host, n + 1u, SEL_MEM_FAST);
            if (copy == NULL) {
                sel_live_close(st);
                r->fail = 1;
                return;
            }
            memcpy(copy, head, n);
            copy[n] = 0;
            r->size = n;
            r->live = st;
            r->data = copy;
            return;
        }
    }
    if (sel_stream_is_url(path) || sel_stream_is_pipe(path)) {
        r->data = sel_stream_read(e->host, path, &r->size); /* I195: URL or pipe, the whole stream in memory */
        if (r->data == NULL) {
            r->fail = 1;
            r->status = sel_stream_is_url(path) ? sel_stream_status() : 0;
            if (NET_CANCELED()) r->cancelled = 1; /* I195a: the fetch was abandoned for a newer STOP or OPEN */
        }
    }
#undef NET_CANCELED
}


static void play_result_post(sel_engine* e, const char* key, int ok);

/* Reads a song for prepare_slot. `file_path` (SEL_BROWSE_PATH_MAX bytes) gets the cached file of a remote key, else "". With `live` and an http(s) URL on the desktop only the head is read and *live gets
 * the running download (I195b). With `fs` a local file is opened as a file-backed stream and only its head is read (I184d); the caller keeps the
 * stream for a SEL_RP_STREAMING replayer and closes it before reading the whole file for any other. */
static uint8_t* read_song(sel_engine* e, const char* path, size_t* size, sel_live** live, sel_file_stream** fs,
                          char* file_path) {
    e->open_status = 0;
    e->open_applied_ms = 0;
    e->open_source = NULL;
    e->open_video[0] = '\0';
    e->open_bank_missing = 0;
    file_path[0] = '\0';
    const char* asked = path; /* RADIO-OFFLINE-VISIBLE-8C4F: the station's own key, before any best-source redirect */
    char cached[SEL_BROWSE_PATH_MAX];
    char best[SEL_BROWSE_PATH_MAX];
    char resolved[SEL_STREAM_URL_MAX];
    /* D-M3-14 (I184): a library song with twins of the same md5 plays its best source. */
    const sel_play_meta* pm = play_meta_find(e, path);
    /* I1416d: begin_song_run waits for the rd_play read (play_meta_ready), so a library song always has its entry: no library call here. */
    int got_best = pm != NULL && pm->has_best && snprintf(best, sizeof best, "%s", pm->best) > 0;
    sel_net_read inl;
    sel_net_read* nr = &inl;
    if (got_best && strcmp(best, path) != 0) {
        snprintf(e->dup_played, sizeof e->dup_played, "%s", best);
        e->dup_redirects++;
        path = best;
        if (pm->has_best == 2) emit_log(e, "file_missing_online", best); /* I285n2j: the shells' toast "File missing, playing online" */
    }
    memset(&inl, 0, sizeof inl);
    if (pm != NULL && pm->net_done) {
        nr = (sel_net_read*)&pm->net; /* I1416a: rd_play already ran the station and stream steps */
    } else {
        net_station(e, path, &inl, e->open_start_ms);
    }
    if (nr->fail) {
        e->open_status = nr->status;
        if (!nr->cancelled) play_result_post(e, asked, 0);
        return NULL;
    }
    if (nr->station) {
        e->open_applied_ms = nr->applied_ms;
        e->open_source = nr->source;
        snprintf(e->open_video, sizeof e->open_video, "%s", path); /* I285g-5: the source key; prepare_slot starts its video lookup */
        snprintf(resolved, sizeof resolved, "%s", nr->path);
        path = resolved;
    }
    if (e->lib != NULL && sel_cache_is_remote(path) && pm != NULL && pm->fetched && strcmp(pm->fetch_key, path) == 0) {
        /* I1225: the song-start read (play_meta_run) already fetched the file off the pump; take its answer. */
        if (pm->fetch_rc <= 0) {
            e->open_status = pm->fetch_status;
            return NULL;
        }
        e->open_bank_missing = pm->banks_missing;
        snprintf(cached, sizeof cached, "%s", pm->cached);
        path = cached;
        snprintf(file_path, SEL_BROWSE_PATH_MAX, "%s", cached);
    } else if (e->lib != NULL && sel_cache_is_remote(path)) {
        /* I1416b: play_meta_run fetches every remote key a start can reach (the path, its best source, a station's resolved URL), so none lands
         * here; the pump never downloads. open_fetch_ms_max stays 0 and a stray key fails the open. */
        return NULL;
    }
    if (!nr->streamed) net_stream(e, path, live != NULL, SEL_ATOMIC_LOAD_ACQ(&e->cancel_served), 0, nr);
    if (nr->cancelled) e->net_cancels++; /* I195a: the fetch was abandoned for a newer STOP or OPEN */
    if (nr->fail) {
        e->open_status = nr->status;
        if (!nr->cancelled) play_result_post(e, asked, 0);
        return NULL;
    }
    if (nr->data != NULL) {
        uint8_t* data = nr->data;
        e->open_status = 0;
        play_result_post(e, asked, 1);
        *size = nr->size;
        if (nr->live != NULL) {
            *live = nr->live;
            if (nr->station) sel_live_mark_station(nr->live);
        }
        nr->data = NULL;
        nr->live = NULL;
        return data;
    }
    if (pm != NULL && pm->valid && pm->file != NULL && strcmp(pm->file_src, path) == 0) {
        uint8_t* f = pm->file; /* I1416c: read on rd_play; a streaming replayer gets the whole file in memory (fs stays NULL) */
        *size = pm->file_size;
        ((sel_play_meta*)pm)->file = NULL;
        return f;
    }
    if (fs != NULL) {
        uint8_t* head = NULL;
        size_t headn = 0;

        *fs = sel_file_stream_open(e->host, path, &head, &headn);
        if (*fs != NULL) {
            *size = headn;
            return head;
        }
    }
    return read_whole_file(e, path, size);
}

/* The replayer hook list that claims the data: the best by sel_replayer_outranks among the YES answers, else among
 * the UNSURE ones (on a machine without an FPU, players without SEL_RP_NEEDS_FLOAT first, then SEL_RP_PRIORITY);
 * ties keep registration order (as sel_registry_format_owner does). */
static const sel_tag* find_replayer_with(const sel_engine* e, const uint8_t* data, size_t size, const char* path,
                                         int (*probe)(const sel_tag**, const uint8_t*, size_t, const char*)) {
    const sel_tag* best = NULL;
    const sel_tag* best_yes = NULL;
    uint32_t i, n;
    if (e->registry_count == NULL || e->registry_get == NULL) {
        return NULL;
    }
    n = e->registry_count();
    for (i = 0; i < n; i++) {
        const sel_tag* desc = e->registry_get(i);
        const sel_tag* hooks;
        int r;
        if (sel_tag_find(desc, SEL_PLUGIN_KIND, 0) != SEL_PLUGIN_KIND_REPLAYER) {
            continue;
        }
        hooks = (const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0);
        r = probe(&hooks, data, size, path);
        if (r == SEL_PROBE_YES) {
            if (sel_replayer_outranks(hooks, best_yes, e->has_fpu)) {
                best_yes = hooks;
            }
        } else if (r == SEL_PROBE_UNSURE) {
            if (sel_replayer_outranks(hooks, best, e->has_fpu)) {
                best = hooks;
            }
        }
    }
    return best_yes != NULL ? best_yes : best;
}

/* Name-claimed probes first; with none, every unopened module is opened and content-probed (lazy manifest, M4). */
static const sel_tag* find_replayer(const sel_engine* e, const uint8_t* data, size_t size, const char* path) {
    const sel_tag* hooks = find_replayer_with(e, data, size, path, sel_plugin_probe);
    return hooks != NULL ? hooks : find_replayer_with(e, data, size, path, sel_plugin_probe_deep);
}

/* Hands finished slots back: every index the audio thread returned gets its
 * RP_CLOSE here, on the pump thread. */
static void reclaim_slots(sel_engine* e) {
    sel_message r;
    while (sel_spsc_pop(&e->ret_q, &r)) {
        if (r.args[0].v.u < SEL_SLOT_COUNT) {
            close_slot(e, &e->slot[r.args[0].v.u]);
        }
    }
}

static int find_free_slot(const sel_engine* e, uint32_t* idx) {
    uint32_t i;
    for (i = 0; i < SEL_SLOT_COUNT; i++) {
        if (!e->slot[i].busy) {
            *idx = i;
            return 1;
        }
    }
    return 0;
}

/* 8c4f: guarded replayer calls live in their own small frames, so the
 * setjmp in SEL_SEG_GUARDED never shares a frame with a big function's
 * locals (gcc -Wclobbered on m68k). Results go through memory, not locals. */
static void seg_render(sel_rp_render_fn fn, void* st, int16_t* out, uint32_t frames, uint32_t* got) {
    SEL_SEG_GUARDED(*got = fn(st, out, frames), *got = 0); /* abort() ends the song */
}
static int seg_tick(sel_rp_tick_fn fn, void* st, sel_tick_result* r) {
    volatile int ok = 1;
    SEL_SEG_GUARDED(fn(st, r), (memset(r, 0, sizeof *r), r->flags = SEL_TICK_ENDED, ok = 0));
    return ok;
}
static void seg_open(sel_rp_open_fn fn, const sel_song_source* src, const sel_host* host, sel_rp_info* info, void** st) {
    SEL_SEG_GUARDED(*st = fn(src, host, info), *st = NULL); /* abort() fails the open */
}

/* Restart-and-skip (design: Seek): the fresh instance runs its ticks through the
 * scheduler without mixing until `target` frames have passed. The voice path is
 * deterministic, so the voices end up where a full render would have left them.
 * Pump thread; the slot is not yet published. Returns the frames skipped. */
static uint32_t skip_frames(sel_slot* sl, uint32_t target) {
    if (sl->hw) { /* the hardware plays from the start; nothing to skip (I219) */
        return 0;
    }
    if (sl->rp_render != NULL) {
        /* A RENDER replayer without RP_SEEK has no voices to advance:
         * render and discard. */
        int16_t scratch[512u * 2u];
        while (sl->song_frames < target && !sl->ended) {
            uint32_t want = target - sl->song_frames < 512u ? target - sl->song_frames : 512u;
            uint32_t got;
            seg_render(sl->rp_render, sl->rp_state, scratch, want, &got);
            sl->song_frames += got;
            if (got < want) {
                sl->ended = 1;
            }
        }
        return sl->song_frames;
    }
    while (sl->song_frames < target && !sl->ended) {
        uint32_t n;
        if (sl->frames_left == 0) {
            sel_tick_result r;
            if (!seg_tick(sl->rp_tick, sl->rp_state, &r)) sl->ended = 1; /* 8c4f */
            sl->ticks++;
            sl->frames_left = sel_scheduler_frames(&sl->sched, r.length);
            if (r.flags & (SEL_TICK_ENDED | SEL_TICK_LOOPED)) {
                sl->last_tick = 1;
            }
        }
        n = target - sl->song_frames < sl->frames_left ? target - sl->song_frames : sl->frames_left;
        sel_mixer_advance(&sl->mixer, n);
        sl->frames_left -= n;
        sl->song_frames += n;
        if (sl->frames_left == 0 && sl->last_tick) {
            sl->last_tick = 0;
            sl->ended = 1;
        }
    }
    return sl->song_frames;
}

/* Value of `key` in a "k=v,k=v" list into e->rp_value; 0 when absent. */
static int rp_list_find(sel_engine* e, const char* list, const char* key) {
    size_t kl = strlen(key);
    while (*list != '\0') {
        const char* end = strchr(list, ',');
        size_t n = end != NULL ? (size_t)(end - list) : strlen(list);
        if (n > kl && list[kl] == '=' && strncmp(list, key, kl) == 0) {
            size_t vl = n - kl - 1u;
            if (vl >= sizeof e->rp_value) vl = sizeof e->rp_value - 1u;
            memcpy(e->rp_value, list + kl + 1u, vl);
            e->rp_value[vl] = '\0';
            return 1;
        }
        if (end == NULL) break;
        list = end + 1;
    }
    return 0;
}

/* I710ga4: the stored path of a declared system file for config key "sysfile.<name>", NULL when none is stored. */
static const char* sf_config_path(const sel_engine* e, const char* key) {
    uint32_t i;

    if (strncmp(key, "sysfile.", 8) != 0) return NULL;
    for (i = 0; i < e->sf_n; i++) {
        if (e->sf[i].state == SEL_SF_DONE && strcmp(e->sf[i].name, key + 8) == 0) return e->sf[i].path;
    }
    return NULL;
}

/* host->config_get handed to replayers (I134): the per-song override beats the pref "rp.config",
 * which beats whatever the real host answers. Each layer that answered counts in rp_config_applied. */
static const char* rp_config_get(const sel_host* h, const char* key, const char* def) {
    sel_engine* e = (sel_engine*)h->ctx;
    int have = 0;
    if (rp_list_find(e, e->prefs.value[SEL_PREF_RP_CONFIG], key)) {
        e->rp_config_applied++;
        have = 1;
    }
    if (rp_list_find(e, e->rp_song_config, key)) {
        e->rp_config_applied++;
        have = 1;
    }
    if (have) return e->rp_value;
    if (strcmp(key, "support.dir") == 0) { /* I751d: where the support-file downloader keeps maker-owned files (Beepola ROM and samples) */
        sel_cache cache;
#if defined(__amigaos__) || defined(AMIGA)
        if (GetVar((STRPTR) "BBMP_BEEPOLA_DATA", (STRPTR)e->rp_value, (LONG)sizeof e->rp_value, 0) > 0) return e->rp_value;
#endif
        sel_cache_init(&cache, NULL, 0);
        if (snprintf(e->rp_value, sizeof e->rp_value, "%s/support", cache.dir) < (int)sizeof e->rp_value) return e->rp_value;
    }
    {
        const char* sp = sf_config_path(e, key);
        if (sp != NULL) return sp; /* I710ga4: the checked file the host stored for this replayer */
    }
    if (strcmp(key, "config.dir") == 0 && e->config_dir[0] != '\0') return e->config_dir; /* ROM files (sid, MPS-1) */
    {   /* a set engine pref the replayer names by its key (playsid.mode, output.id) beats the real host (I434b) */
        int id = sel_prefs_find(key);
        if (id >= 0 && e->prefs.value[id][0] != '\0') return e->prefs.value[id];
    }
    return e->host->config_get != NULL ? e->host->config_get(e->host, key, def) : def;
}

/* host->config_get handed to integrations (I177b): a set engine pref beats whatever the real host answers. */
static const char* pl_config_get(const sel_host* h, const char* key, const char* def) {
    const sel_engine* e = (const sel_engine*)h->ctx;
    int id = sel_prefs_find(key);
    const char* sp = sf_config_path(e, key);
    if (sp != NULL) return sp;
    if (strcmp(key, "config.dir") == 0 && e->config_dir[0] != '\0') return e->config_dir; /* the Settings ROM rows (MPS-1c) */
    if (id >= 0 && e->prefs.value[id][0] != '\0') return e->prefs.value[id];
    return e->host->config_get != NULL ? e->host->config_get(e->host, key, def) : def;
}

/* The per-song override of `path` comes from the library DB (sticker rp.config, I170); no library: none. */
static void song_config_load(sel_engine* e, const char* path) {
    const sel_play_meta* pm = play_meta_find(e, path);
    e->rp_song_config[0] = '\0';
    if (pm != NULL) snprintf(e->rp_song_config, sizeof e->rp_song_config, "%s", pm->cfg); /* I1416d: no entry means no library: no sync call */
}

/* I906d: the catalogue rows of the open song, read off the pump thread. Runs on the read thread (inline without threads). */
static void panel_run(sel_engine* e) {
    e->rdp_rows = 0u;
    e->rdp_buf[0] = '\0';
    if (!sel_library_song_panel(e->lib, e->rdp_path, e->rdp_buf, sizeof e->rdp_buf, &e->rdp_rows)) e->rdp_rows = 0u;
    {   /* I774n R10: the bake rows (songlengths/uadeinfo/uadecredits/uadeprov beside the config drawer), off the pump thread */
        char key[SEL_UADE_KEY_CHARS + 1u];
        e->rdp_si_have = e->config_dir[0] != '\0' && sel_uade_key_file(e->rdp_file[0] != '\0' ? e->rdp_file : e->rdp_path, key) && sel_uadesong_load(e->config_dir, key, &e->rdp_si);
        if (e->rdp_si_have) { /* I774t: a remote row has no uade_key in the db; its cached file's key fills the sections the db pass left out */
            uint32_t used;
            const char* q = e->rdp_buf;
            int has_heading = 0;
            while (*q != '\0') {
                has_heading |= (unsigned char)q[0] == 1u;
                q += strlen(q) + 1u;
                q += strlen(q) + 1u;
            }
            used = (uint32_t)(q - e->rdp_buf);
            if (!has_heading) e->rdp_rows += sel_uim_si_panel_put(&e->rdp_si, e->rdp_buf, sizeof e->rdp_buf, &used);
        }
    }
}

static void panel_post(sel_engine* e) {
    if (lib_read_idle(&e->rd_panel)) {
        e->rdp_state = e->rdp_next_state;
        snprintf(e->rdp_path, sizeof e->rdp_path, "%s", e->rdp_next_path);
        snprintf(e->rdp_file, sizeof e->rdp_file, "%s", e->rdp_next_file);
    }
    lib_read_post(e, &e->rd_panel, panel_run);
}

/* I936: the catalogue song count, read off the pump thread. */
static void total_run(sel_engine* e) {
    e->rdt_total = 0u;
    e->rdt_rc = sel_library_song_total(e->lib, &e->rdt_total);
    e->rdt_playlists = 0u;
    if (sel_library_folder_counts(e->lib, NULL, NULL, &e->rdt_playlists, NULL) != SEL_FOLDER_OK) e->rdt_playlists = 0u; /* I906e: the Clear dialog and New Playlist count */
}

/* The pump takes the finished panel; an answer for a song that is no longer open (or whose panel was invalidated) is dropped. */
static void panel_publish(sel_engine* e) {
    if (e->rdp_state != e->panel_state) return;
    memcpy(e->panel, e->rdp_buf, sizeof e->panel);
    e->panel_rows = e->rdp_rows;
    e->si_have = e->rdp_si_have;
    if (e->si_have) e->si = e->rdp_si;
    e->panel_loads++;
    e->panel_reads++;
}

/* A library write changed a field the Now Playing panel shows (rating, play count, a sticker): forget the loaded panel so
 * the next state publish reads it again (I288). The panel is otherwise loaded once per opened song. */
static void panel_reload(sel_engine* e) {
    e->panel_stale = 1; /* I1388: never blank the shown rows (rating marks went dark on every hvsc library write) */
}

/* History (I170): the song that was playing ended. skipped = 0: it reached its natural end (a play);
 * skipped = 1: the user replaced it first. One row per song, written through the library worker. */
static void wq_hist_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_history_add(lib, op->s[0], op->n1, (int)op->u1);
}

static void wq_hist_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc) {
        e->history_writes++;
        panel_reload(e);
    }
}

/* I906f: the history row is written on the writer thread; the key is copied into the op, so hist_key is free at once. */
static void hist_end(sel_engine* e, int skipped) {
    if (e->hist_key[0] != '\0' && e->lib != NULL) {
        sel_wq_op* op = wq_new(e, wq_hist_run, wq_hist_done, e->hist_key, NULL, NULL);

        if (op == NULL) {
            sel_engine_report_error(e, "library_busy", "history");
        } else {
            op->n1 = (int64_t)time(NULL);
            op->u1 = (uint32_t)skipped;
            wq_submit(e);
        }
    }
    e->hist_key[0] = '\0';
}

/* The library key of a song (I211): sel_song_key_of is the one canonical derivation. A path that does not fit
 * leaves an empty key, which no library call stores. */
static void song_key(const char* path, char* key, size_t cap) {
    if (!sel_song_key_of(path, key, cap)) key[0] = '\0';
}

/* The path half of a song key, what the loudness row keeps beside the key. */
static const char* loudness_path(const char* key) {
    const char* colon = strchr(key, ':');
    return colon != NULL ? colon + 1 : key;
}

/* Loudness (I189, I189a, D-M3-9): the gain is a property of the song, so it is fixed per slot here on the command
 * thread, before the slot is published through the swap ring. mix.loudness off leaves the samples alone; track and
 * auto apply the library's stored gain of the song. A song without a stored gain stays untouched (auto's adaptive
 * leveler is I190). */
static void loudness_slot(sel_engine* e, sel_slot* sl, const char* path) {
    const char* mode = e->prefs.value[SEL_PREF_MIX_LOUDNESS];
    char key[SEL_DEFERRED_PATH_MAX + 8];
    int32_t cdb = 0;
    int provisional = 0;
    sl->loud_active = 0;
    sl->loud_gain_q16 = SEL_GAIN_UNITY;
    sl->lev_on = 0;
    sl->lev_done = 0;
    sel_leveler_init(&sl->lev);
    if (strcmp(mode, "off") == 0) {
        sl->loud_source = "off";
        return;
    }
    song_key(path, key, sizeof key);
    {
        const sel_play_meta* pm = play_meta_find(e, path);
        int found = pm != NULL && pm->loud_ok; /* I1416d: the entry is always there for a library song (play_meta_ready) */
        if (found) {
            cdb = pm->cdb;
            provisional = pm->provisional;
        }
        if (key[0] == '\0') found = 0;
        if (found) {
            sl->loud_source = provisional ? "provisional" : "stored";
            sl->loud_active = 1;
            sl->loud_gain_q16 = sel_gain_q16_from_cdb(cdb);
            return;
        }
    }
    if (strcmp(mode, "auto") == 0) { /* no gain known: the adaptive leveler (I190) */
        sl->loud_source = "leveler";
        sl->loud_active = 1;
        sl->lev_on = 1;
        return;
    }
    sl->loud_source = "none";
}

static void wq_leveler_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_loudness_set_ex(lib, op->s[0], op->s[1], (int32_t)op->n1, 1);
}

static void wq_leveler_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc) e->lev_writes++;
}

/* Command thread (I190): a song the leveler measured long enough leaves its estimate in the library as a
 * provisional gain; a real analysis or DEViLBOX value overrides it (the library never lets a provisional write
 * replace a real gain). The slot is no longer rendered when this runs. The audio thread only wrote the estimate. */
static void leveler_writeback(sel_engine* e, sel_slot* sl) {
    int32_t cdb = 0;
    char key[SEL_DEFERRED_PATH_MAX + 8];
    if (!sl->lev_on || sl->lev_done || sl->path == NULL || e->lib == NULL ||
        !sel_leveler_estimate_cdb(&sl->lev, e->rate, &cdb)) {
        return;
    }
    sl->lev_done = 1;
    song_key(sl->path, key, sizeof key);
    if (key[0] != '\0') {
        /* I906f2c: the provisional gain is a queued write (this runs on the pump, from reclaim_slots); a full queue drops it as a failed write did */
        sel_wq_op* op = wq_new(e, wq_leveler_run, wq_leveler_done, key, loudness_path(key), NULL);

        if (op != NULL) {
            op->n1 = (int64_t)cdb;
            wq_submit(e);
        }
    }
}

static void wq_meta_fill_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_song_meta_fill(lib, op->s[0], op->s[1], op->s[2], op->s[3], (int32_t)op->u1, (int32_t)op->n1,
                                         (int)op->u2);
}

static void wq_meta_fill_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc == 2) { /* the row changed: titles shown from the text cache and the Now Playing panel read it again */
        e->meta_fills++;
        txt_changed(e);
        panel_reload(e);
    }
}

/* I285p-P4 (yt-dlp sites design 4): a pasted or first-played song's cover URL from its info JSON, stored like a search row's (op->s[0] the key). */
static void wq_cover_url_run(sel_library* lib, sel_wq_op* op) {
    char src[64];
    const char* colon = strchr(op->s[0], ':');
    size_t n = colon != NULL ? (size_t)(colon - op->s[0]) : 0u;

    if (n == 0u || n >= sizeof src) return;
    memcpy(src, op->s[0], n);
    src[n] = '\0';
    sel_library_cover_url_put(lib, src, colon + 1, op->s[1]);
}

/* The art step runs again now that the URL is in: it fetches the image when the song has no cover yet. */
static void wq_cover_url_done(sel_engine* e, sel_wq_op* op) {
    sel_library_demozoo_kick(e->lib, op->s[0]);
}

static void wq_chip_fill_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_chip_fill(lib, op->s[0], op->s[1], op->s[2], op->u1);
}

/* I1521a-HVSCONLINE: an online HVSC song is never scanned as a file, so it has no chip.* stickers until it plays; the play fetched its
 * bytes anyway, so the header's SID models go in then (the Chip browse level reads them). Queued like the history row: neither the
 * audio nor the UI thread waits, and the library rewrites nothing that already holds the value. */
static void chip_fill_writeback(sel_engine* e, const sel_slot* sl) {
    char key[SEL_DEFERRED_PATH_MAX + 8];
    sel_wq_op* op;

    if (e->lib == NULL || sl->path == NULL || sl->sid_chip_n == 0) return;
    song_key(sl->path, key, sizeof key);
    if (strncmp(key, "hvsc:", 5) != 0) return; /* a local or saved file got its stickers from the scan */
    op = wq_new4(e, wq_chip_fill_run, NULL, key, sl->sid_chip[0], sl->sid_chip_n > 1 ? sl->sid_chip[1] : "", NULL);
    if (op != NULL) {
        op->u1 = sl->sid_clock;
        wq_submit(e);
    }
}

/* I1314a: a scan that described a song by its signature (SEL_RP_SCAN_META) left title, author and length empty; once the song is open its
 * player's metadata fills them. Queued like the history row; the library writes only the fields of the row that are still empty, and
 * the commit moves library_serial, so every view re-reads. */
static void meta_fill_writeback(sel_engine* e, sel_slot* sl) {
    const sel_tag* meta;
    const char* title;
    const char* author;
    const char* release;
    int32_t dur;
    int32_t year = 0;
    char artist[SEL_COMPOSER_MAX], group[SEL_COMPOSER_MAX];
    char key[SEL_DEFERRED_PATH_MAX + 8];
    sel_wq_op* op;

    chip_fill_writeback(e, sl);
    if (e->lib == NULL || sl->path == NULL) return;
    meta = slot_meta(sl);
    if (meta == NULL) return;
    title = (const char*)sel_tag_find(meta, SEL_META_TITLE, 0);
    author = (const char*)sel_tag_find(meta, SEL_META_AUTHOR, 0);
    dur = (int32_t)sel_tag_find(meta, SEL_META_DURATION_MS, 0);
    release = (const char*)sel_tag_find(meta, SEL_META_RELEASE, 0);
    group[0] = '\0';
    /* I1443: a SID file's author is often "<?>" and its released field is "1988 Group": artist, year and group (album) from them */
    if (sel_sid_credit((const char*)sel_tag_find(meta, SEL_META_FORMAT, 0), author, release, artist, sizeof artist, group, sizeof group,
                       &year)) {
        author = artist;
    }
    if ((title == NULL || title[0] == '\0') && (author == NULL || author[0] == '\0') && dur <= 0 && group[0] == '\0' && year <= 0) return;
    song_key(sl->path, key, sizeof key);
    if (key[0] == '\0') return;
    op = wq_new4(e, wq_meta_fill_run, wq_meta_fill_done, key, title != NULL ? title : "", author != NULL ? author : "", group);
    if (op != NULL) {
        op->u1 = year > 0 ? (uint32_t)year : 0u;
        op->n1 = dur > 0 ? dur : 0;
        wq_submit(e);
    }
}

/* Audio thread: the loudness reference gain of this render call, 16.16 (I189b). The DSP chain and the mix stage
 * between the mix and the limiter work in place on 16-bit samples, so a boost cannot travel through them. Instead the
 * slots are mixed at their gain relative to the largest gain of the songs that can sound in this call (at most
 * unity, so no slot or crossfade sum can pass 16 bits) and the limiter stage multiplies that reference back in
 * wide arithmetic, saturating only after its ceiling. A call without a boost has reference unity: the slot gains
 * are applied as before, bit for bit. Every song that can sound must carry a gain, else the limiter would raise
 * an unscaled song. */
static uint32_t loud_reference(const sel_engine* e, uint32_t frames) {
    uint32_t ref = SEL_GAIN_UNITY;
    uint32_t idx[2];
    uint32_t i;
    idx[0] = e->act;
    idx[1] = e->nx;
    for (i = 0; i < 2u; i++) {
        const sel_slot* sl;
        if (idx[i] >= SEL_SLOT_COUNT) {
            continue;
        }
        sl = &e->slot[idx[i]];
        if (!sl->loud_active) {
            return SEL_GAIN_UNITY;
        }
        {
            uint32_t g = sl->lev_on ? sel_leveler_ceiling_q16(&sl->lev, frames, e->rate) : sl->loud_gain_q16;
            if (g > ref) {
                ref = g;
            }
        }
    }
    return ref;
}

/* Audio thread: this slot's gain on its own samples, before the crossfade mix, relative to the call's reference
 * gain (at most unity, so it never saturates). The limiter runs once on the mixed output. */
static void slot_gain(sel_engine* e, sel_slot* sl, int16_t* stereo, uint32_t frames) {
    uint32_t i;
    uint32_t gain;
    if (!sl->loud_active || frames == 0u) {
        return;
    }
    e->loud_mixed = 1;
    if (sl->lev_on) { /* the leveler: gain per short chunk, measured on the unscaled samples (I190) */
        uint32_t at = 0;
        while (at < frames) {
            uint32_t n = frames - at < SEL_LEVELER_CHUNK ? frames - at : SEL_LEVELER_CHUNK;
            int16_t* p = stereo + (size_t)at * 2u;
            uint32_t g = sel_leveler_chunk(&sl->lev, p, n, e->rate);
            if (e->loud_ref > SEL_GAIN_UNITY) {
                g = (uint32_t)((((uint64_t)g << 16) + (e->loud_ref >> 1)) / e->loud_ref);
            }
            if (g != SEL_GAIN_UNITY) {
                for (i = 0; i < n * 2u; i++) {
                    int64_t v = ((int64_t)p[i] * g + 32768) >> 16;
                    p[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
                }
            }
            at += n;
        }
        e->lev_frames += frames;
        sl->loud_gain_q16 = sel_gain_q16_from_cdb((int32_t)((sl->lev.cur_q16 + 32768) >> 16));
        return;
    }
    gain = sl->loud_gain_q16;
    if (e->loud_ref > SEL_GAIN_UNITY) {
        gain = (uint32_t)((((uint64_t)gain << 16) + (e->loud_ref >> 1)) / e->loud_ref);
    }
    if (gain == SEL_GAIN_UNITY) {
        return;
    }
    for (i = 0; i < frames * 2u; i++) {
        int64_t v = ((int64_t)stereo[i] * gain + 32768) >> 16; /* saturates only when a song without a gain shares the call */
        stereo[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
    }
}

static void hist_begin(sel_engine* e, const char* path) {
    song_key(path, e->hist_key, sizeof e->hist_key); /* the canonical song key, I211 */
}

/* Frees a song that did not reach a slot, and its live download. */
static void drop_song(sel_engine* e, uint8_t* data, sel_live* live, sel_file_stream* fs) {
    if (live != NULL) {
        sel_live_close(live);
    }
    if (fs != NULL) {
        sel_file_stream_close(fs);
    }
    e->host->mem_free(e->host, data);
}

/* open_failed for `detail`; after a failed HTTP read the status leads the detail ("http_status=404 <url>") so the
 * number survives the detail truncation and every consumer of the error event shows it (I195g). */
static void report_open_failed(sel_engine* e, const char* detail) {
    if (e->open_status == SEL_LIVE_PIPE_FAILED) {
        /* I285h: a pipe source's helper failed (yt-dlp missing, too old, video unavailable): not an HTTP status; the helper's stderr is dropped */
        sel_engine_report_error(e, "open_failed", "the download helper failed (is yt-dlp installed and up to date?)");
    } else if ((e->open_status == 401 || e->open_status == 403) && e->open_source != NULL) {
        /* I1072c: a source whose host refuses the download (ccMixter answers every file 403) says so, not a bare status. */
        char buf[SEL_ERROR_DETAIL_MAX];
        snprintf(buf, sizeof buf, "http_status=%d %s blocks downloads of this song", e->open_status, e->open_source);
        sel_engine_report_error(e, "open_failed", buf);
    } else if (e->open_status >= 100 && detail != NULL) {
        char buf[SEL_ERROR_DETAIL_MAX];
        snprintf(buf, sizeof buf, "http_status=%d %s", e->open_status, detail);
        sel_engine_report_error(e, "open_failed", buf);
    } else {
        sel_engine_report_error(e, "open_failed", detail);
    }
}

#define SEL_ARCHIVE_MEMBER_MAX (16u * 1024u * 1024u) /* largest member an archived module may be */

typedef struct unpack_ctx {
    sel_engine* e;
    uint8_t* module; /* host copy of the member found, NULL: none yet */
    size_t module_size;
    char member[SEL_ARCHIVE_MEMBER_NAME_MAX]; /* I1415: kept here, not in e, so the walk can run on the read thread */
    const sel_cache_watch* watch; /* NULL on the pump; the read thread passes the open's watch to end the walk on cancel */
} unpack_ctx;

/* The first member some replayer takes becomes the module (I405: Aminet songs are LHA archives). */
static int on_archive_member(void* vctx, const char* name, const uint8_t* data, size_t size) {
    unpack_ctx* u = vctx;
    uint8_t* copy;

    if (u->watch != NULL && sel_cache_watch_cancelled(u->watch)) {
        return 0;
    }
    if (size == 0 || find_replayer(u->e, data, size, name) == NULL) {
        return 1;
    }
    copy = u->e->host->mem_alloc(u->e->host, size + 1u, SEL_MEM_FAST);
    if (copy == NULL) {
        return 0;
    }
    memcpy(copy, data, size);
    copy[size] = 0;
    u->module = copy;
    u->module_size = size;
    snprintf(u->member, sizeof u->member, "%s", name);
    return 0;
}

/* I1415: the walk both threads share (pump fallback, rd_play read). Returns the host copy of the first member some replayer
 * takes (its name in `member`), or NULL when `data` is no folder archive or holds none. Touches no pump-only state. */
static uint8_t* archive_pick_module(sel_engine* e, const uint8_t* data, size_t size, const sel_cache_watch* watch, char* member,
                                    size_t* msize) {
    unpack_ctx u;
    int kind = sel_archive_kind(data, size);

    if (kind == SEL_ARCHIVE_NONE || !sel_archive_is_folder(kind)) {
        return NULL;
    }
    memset(&u, 0, sizeof u);
    u.e = e;
    u.watch = watch;
    sel_archive_each(e->host, kind, data, size, SEL_ARCHIVE_MEMBER_MAX, on_archive_member, &u);
    if (u.module == NULL) {
        return NULL;
    }
    snprintf(member, SEL_ARCHIVE_MEMBER_NAME_MAX, "%s", u.member);
    *msize = u.module_size;
    return u.module;
}

/* `data` is the file read for OPEN. When it is a folder archive (LHA, zip) holding a member some replayer takes, replaces
 * it with that member (the old buffer is freed) and returns the member's replayer; otherwise leaves `data` alone and
 * returns NULL. */
static const sel_tag* unpack_archived_module(sel_engine* e, const char* path, uint8_t** data, size_t* size) {
    size_t msize = 0;
    char member[SEL_ARCHIVE_MEMBER_NAME_MAX];
    sel_play_meta* pm = (sel_play_meta*)play_meta_find(e, path);
    uint8_t* module;

    if (pm != NULL && pm->module != NULL && pm->valid) { /* I1415: the song-start read already unpacked it */
        module = pm->module;
        msize = pm->module_size;
        snprintf(member, sizeof member, "%s", pm->member);
        pm->module = NULL;
    } else {
        module = archive_pick_module(e, *data, *size, NULL, member, &msize);
    }
    if (module == NULL) {
        return NULL;
    }
    snprintf(e->archive_member, sizeof e->archive_member, "%s", member);
    e->host->mem_free(e->host, *data);
    *data = module;
    *size = msize;
    e->archive_unpacks++;
    return find_replayer(e, module, msize, e->archive_member);
}

/* I710ga4: the engine entry for system file `name`, created from `decl` on first use; NULL when the table is full. */
static sel_sf_entry* sf_entry(sel_engine* e, const sel_sysfile_decl* decl) {
    uint32_t i;

    for (i = 0; i < e->sf_n; i++) {
        if (strcmp(e->sf[i].name, decl->name) == 0) return &e->sf[i];
    }
    if (e->sf_n >= SEL_SF_MAX) return NULL;
    memset(&e->sf[e->sf_n], 0, sizeof e->sf[0]);
    e->sf[e->sf_n].decl = *decl;
    copy_str(e->sf[e->sf_n].name, sizeof e->sf[0].name, decl->name);
    return &e->sf[e->sf_n++];
}

/* I710ga4: the contract before RP_OPEN. Every system file the replayer declares must be installed and checked;
 * the first missing one reports system_file_missing, starts one download per name and session, and fails the open. */
static int sysfiles_ready(sel_engine* e, const sel_tag* hooks, const char* path, uint32_t subsong, int queued) {
    sel_sysfile_decl d[SEL_SYSFILE_MAX];
    size_t n, i;
    char found[320];
    char detail[160];

    if (e->config_dir[0] == '\0') return 1;
    n = sel_sysfile_decls(hooks, sel_plugin_owner_id(e->registry_count, e->registry_get, hooks), d, SEL_SYSFILE_MAX, NULL, NULL);
    for (i = 0; i < n; i++) {
        sel_sf_entry* en = sf_entry(e, &d[i]);

        if (sel_sysfile_resolve(e->config_dir, &d[i], found, sizeof found) && en != NULL) {
            copy_str(en->path, sizeof en->path, found);
            en->state = SEL_SF_DONE;
            continue;
        }
        if (en == NULL) continue;
        {
            const char* pn = (const char*)sel_tag_find(hooks, SEL_RP_NAME, 0);
            snprintf(detail, sizeof detail, "%s:%s", pn != NULL ? pn : "replayer", d[i].name);
        }
        sel_engine_report_error(e, "system_file_missing", detail);
        e->sf_missing_reports++;
        if (en->state == SEL_SF_DONE) en->state = SEL_SYSF_ST_FAILED;
        if (en->state == SEL_SYSF_ST_NONE) {
            if (e->lib != NULL && sel_library_sysfile_request(e->lib, e->config_dir, &d[i])) {
                en->state = SEL_SYSF_ST_FETCHING;
                e->sf_fetches++;
            } else {
                en->state = SEL_SYSF_ST_FAILED;
            }
        }
        if (!queued) {
            e->sf_wait = (int)(en - e->sf);
            copy_str(e->sf_wait_path, sizeof e->sf_wait_path, path);
            e->sf_wait_sub = subsong;
        }
        return 0;
    }
    return 1;
}

/* I1383: the no_replayer detail "format=<ext> <key>": the file extension of the song (lower case, 1-8 letters or digits),
 * "unknown" when the name has none. Never the source id of the key (modland:, zxart: hold thousands of formats). */
static void no_replayer_detail(char* out, size_t cap, const char* path, const char* err_detail) {
    const char* base = strrchr(path, '/');
    const char* dot;
    char fmt[9];
    size_t n = 0;

    base = base != NULL ? base + 1 : path;
    dot = strrchr(base, '.');
    if (dot != NULL && dot != base) {
        for (dot++; dot[n] != '\0' && n < 9 && isalnum((unsigned char)dot[n]); n++) {
        }
        if (dot[n] == '\0' && n >= 1 && n <= 8) {
            size_t i;
            for (i = 0; i < n; i++) fmt[i] = (char)tolower((unsigned char)dot[i]);
            fmt[n] = '\0';
        } else {
            n = 0;
        }
    }
    snprintf(out, cap, "format=%s %s", n ? fmt : "unknown", err_detail != NULL ? err_detail : path);
}

/* Prepares the idle slot `idx` with the song at `path` (all allocation, file
 * read, RP_OPEN and RP_START happen here) and publishes it through the swap
 * ring. On failure the slot stays free and the error is reported. */
/* I1530d (plan 2026-11-25-pi-offload.md section 2 A4/A5): no player on this machine took the song. With Pi decode on
 * in Settings and the helper healthy, the Pi renders it to PCM; the reply lands in <config dir>/pi_pcm_<slot>.tmp
 * (one file per slot, so a playing slot's file is never rewritten) and opens as a file stream for the pipcm player.
 * NULL on any Pi failure: the caller keeps today's no_replayer path. Blocks the command thread for the upload and
 * the Pi render (there is no download thread on the Amiga). */
static uint8_t* pi_decode_song(sel_engine* e, uint32_t idx, const char* path, const uint8_t* data, size_t size,
                               sel_file_stream** fs, size_t* headn) {
    const char* addr = e->prefs.value[SEL_PREF_PI_ADDRESS];
    unsigned port = (unsigned)strtoul(e->prefs.value[SEL_PREF_PI_PORT], NULL, 10);
    const char* base = path;
    const char* p;
    char tmp[SEL_BROWSE_PATH_MAX];
    uint8_t* head = NULL;
#if defined(__amigaos__) || defined(AMIGA)
    const unsigned rate = 22050u; /* Paula plays below 28 kHz; half the bytes over the Amiga's slow network */
#else
    const unsigned rate = 44100u;
#endif
    if (e->config_dir[0] == '\0' ||
        !sel_pi_route_decode(strcmp(e->prefs.value[SEL_PREF_PI_DECODE], "on") == 0, 0, addr, port, NULL)) {
        return NULL;
    }
    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == ':') {
            base = p + 1;
        }
    }
    if (snprintf(tmp, sizeof tmp, "%s/pi_pcm_%u.tmp", e->config_dir, (unsigned)idx) >= (int)sizeof tmp ||
        !sel_pi_decode_file(addr, port, e->prefs.value[SEL_PREF_PI_KEY], base, rate, data, size, tmp)) {
        return NULL;
    }
    *fs = sel_file_stream_open(e->host, tmp, &head, headn);
    if (*fs != NULL && head == NULL) { /* the caller only keeps fs with the head it probes */
        sel_file_stream_close(*fs);
        *fs = NULL;
    }
    return *fs != NULL ? head : NULL;
}

static int prepare_slot(sel_engine* e, uint32_t idx, const char* path, uint32_t subsong,
                        uint32_t skip_ms, const char* err_detail, uint32_t queued) {
    sel_slot* sl = &e->slot[idx];
    sel_song_source src;
    const sel_tag* hooks;
    sel_rp_open_fn open;
    size_t size = 0;
    uint8_t* data;
    sel_live* live = NULL;
    sel_file_stream* fs = NULL;
    sel_message sw;
    uintptr_t kind;
    char file_path[SEL_BROWSE_PATH_MAX];

    e->open_start_ms = skip_ms;
    data = read_song(e, path, &size, &live, &fs, file_path);
    if (data == NULL) {
        report_open_failed(e, err_detail);
        return 0;
    }
    hooks = size ? find_replayer(e, data, size, path) : NULL;
    if (live != NULL && (hooks == NULL || sel_tag_find(hooks, SEL_RP_STREAMING, 0) == 0)) {
        /* The replayer needs the whole file: finish the same download, then probe again. */
        size_t whole = 0;
        uint8_t* all = sel_live_drain(live, &whole);
        if (SEL_ATOMIC_LOAD_ACQ(&e->cancel_gen) != SEL_ATOMIC_LOAD_ACQ(&e->cancel_served) && all == NULL) {
            e->net_cancels++;
        }
        e->open_status = all == NULL ? sel_live_status(live) : 0;
        sel_live_close(live);
        live = NULL;
        e->host->mem_free(e->host, data);
        data = all;
        size = whole;
        if (data == NULL) {
            report_open_failed(e, err_detail);
            return 0;
        }
        hooks = find_replayer(e, data, size, path);
    }
    if (fs != NULL && (hooks == NULL || sel_tag_find(hooks, SEL_RP_STREAMING, 0) == 0)) {
        /* The replayer needs the whole file (trackers, archives): read it all through the stream, which holds the
         * file read_song resolved (a cached remote song or a best-source twin, not `path`). */
        e->host->mem_free(e->host, data);
        data = sel_file_stream_drain(fs, &size);
        sel_file_stream_close(fs);
        fs = NULL;
        if (data == NULL) {
            report_open_failed(e, err_detail);
            return 0;
        }
        hooks = find_replayer(e, data, size, path);
    }
    if (live == NULL && fs == NULL) {
        /* I405: a folder archive (LHA, zip) holding a module plays that module. Tried before the replayer that claimed
         * the archive itself: the YM probe takes every LHA (a .ym is LH5-packed), and a .mod inside would fail there. */
        const sel_tag* inner = unpack_archived_module(e, path, &data, &size);
        if (inner != NULL) {
            hooks = inner;
        }
    }
    if (hooks == NULL && live == NULL && fs == NULL && data != NULL && size > 0) {
        size_t pcm_n = 0;
        uint8_t* pcm = pi_decode_song(e, idx, path, data, size, &fs, &pcm_n);
        if (pcm != NULL) {
            e->host->mem_free(e->host, data);
            data = pcm;
            size = pcm_n;
            hooks = find_replayer(e, data, size, path); /* pipcm claims the header */
        }
    }
    if (hooks == NULL) {
        char nr[SEL_ERROR_DETAIL_MAX];
        drop_song(e, data, live, fs);
        no_replayer_detail(nr, sizeof nr, path, err_detail);
        sel_engine_report_error(e, "no_replayer", nr);
        return 0;
    }
    hooks = sel_plugin_resolve(hooks); /* I427e: a manifest plugin's module loads here, before any hook lookup */
    if (hooks == NULL) {
        drop_song(e, data, live, fs);
        {
            const char* why = e->registry_last_reject != NULL ? e->registry_last_reject() : ""; /* I1352b: name the player file and the reason */
            sel_engine_report_error(e, "replayer_load_failed", why[0] != '\0' ? why : err_detail);
        }
        return 0;
    }
    kind = sel_tag_find(hooks, SEL_RP_KIND, 0);
    if (kind != SEL_RP_KIND_VOICE && kind != SEL_RP_KIND_RENDER && kind != SEL_RP_KIND_HW) {
        drop_song(e, data, live, fs);
        sel_engine_report_error(e, "unsupported_kind", err_detail);
        return 0;
    }
    open = (sel_rp_open_fn)sel_tag_find(hooks, SEL_RP_OPEN, 0);
    sl->rp_close = (sel_rp_close_fn)sel_tag_find(hooks, SEL_RP_CLOSE, 0);
    sl->rp_start = (sel_rp_start_fn)sel_tag_find(hooks, SEL_RP_START, 0);
    sl->rp_tick = (sel_rp_tick_fn)sel_tag_find(hooks, SEL_RP_TICK, 0);
    sl->rp_metadata = (sel_rp_metadata_fn)sel_tag_find(hooks, SEL_RP_METADATA, 0);
    sl->rp_render = kind == SEL_RP_KIND_RENDER ? (sel_rp_render_fn)sel_tag_find(hooks, SEL_RP_RENDER, 0) : NULL;
    sl->rp_name = (const char*)sel_tag_find(hooks, SEL_RP_NAME, 0);
    sl->rp_seek = (sel_rp_seek_fn)sel_tag_find(hooks, SEL_RP_SEEK, 0);
    sl->rp_position = (sel_rp_position_fn)sel_tag_find(hooks, SEL_RP_POSITION, 0);
    sl->rp_tracker_info = (sel_rp_tracker_info_fn)sel_tag_find(hooks, SEL_RP_TRACKER_INFO, 0);
    sl->rp_tracker_cells = (sel_rp_tracker_cells_fn)sel_tag_find(hooks, SEL_RP_TRACKER_CELLS, 0);
    sl->rp_sample_get = (sel_rp_sample_get_fn)sel_tag_find(hooks, SEL_RP_SAMPLE_GET, 0);
    sl->rp_mute = kind == SEL_RP_KIND_RENDER || kind == SEL_RP_KIND_HW ? (sel_rp_mute_fn)sel_tag_find(hooks, SEL_RP_MUTE, 0) : NULL;
    sl->applied_mute = 0;
    sl->rp_mute_calls = 0;
    sl->rp_set_speed =
        kind == SEL_RP_KIND_RENDER ? (sel_rp_set_speed_fn)sel_tag_find(hooks, SEL_RP_SET_SPEED, 0) : NULL;
    sl->applied_pitch = 0;
    sl->applied_tempo = 0;
    sl->pos_valid = 0;
    sl->hw = kind == SEL_RP_KIND_HW;
    sl->rp_hw_pause = sl->hw ? (sel_rp_hw_pause_fn)sel_tag_find(hooks, SEL_RP_HW_PAUSE, 0) : NULL;
    sl->rp_hw_release = sl->hw ? (sel_rp_hw_release_fn)sel_tag_find(hooks, SEL_RP_HW_RELEASE, 0) : NULL;
    sl->rp_hw_poll = sl->hw ? (sel_rp_hw_poll_fn)sel_tag_find(hooks, SEL_RP_HW_POLL, 0) : NULL;
    sl->rp_seekable = (sel_rp_seekable_fn)sel_tag_find(hooks, SEL_RP_SEEKABLE, 0);
    sl->rp_cfg_applied = (sel_rp_cfg_applied_fn)sel_tag_find(hooks, SEL_RP_CFG_APPLIED, 0);
    sl->rp_hw_length = sl->hw ? (sel_rp_hw_length_fn)sel_tag_find(hooks, SEL_RP_HW_LENGTH, 0) : NULL;
    sl->rp_viz_sid = (sel_rp_viz_sid_fn)sel_tag_find(hooks, SEL_RP_VIZ_SID, 0); /* HW and RENDER kinds alike (I1226) */
    sl->rp_viz_voices = sl->hw ? (sel_rp_viz_voices_fn)sel_tag_find(hooks, SEL_RP_VIZ_VOICES, 0) : NULL;
    sl->rp_viz_notes = kind == SEL_RP_KIND_RENDER ? (sel_rp_viz_notes_fn)sel_tag_find(hooks, SEL_RP_VIZ_NOTES, 0) : NULL;
    sl->rp_viz_ahead = kind == SEL_RP_KIND_RENDER ? (sel_rp_viz_ahead_fn)sel_tag_find(hooks, SEL_RP_VIZ_AHEAD, 0) : NULL;
    sl->applied_pause = 0;
    if (kind != SEL_RP_KIND_VOICE) {
        sl->rp_tick = NULL;
    }
    if (queued == 1u && kind == SEL_RP_KIND_HW) {
        /* RP_START of a HW-kind replayer plays at once and the handover closes the output (I219a), so it is
         * never prepared early: the playing song keeps sounding and this one starts when it ended. */
        drop_song(e, data, live, fs);
        return 0;
    }
    if (!open || !sl->rp_close || !sl->rp_start || (kind == SEL_RP_KIND_VOICE && !sl->rp_tick) ||
        (kind == SEL_RP_KIND_RENDER && !sl->rp_render)) {
        drop_song(e, data, live, fs);
        sel_engine_report_error(e, "replayer_incomplete", err_detail);
        return 0;
    }
    if (!sysfiles_ready(e, hooks, path, subsong, queued)) {
        drop_song(e, data, live, fs);
        return 0;
    }
    src.data = data;
    src.size = size;
    src.path = file_path[0] != '\0' ? file_path : path; /* a remote key opens as its cached file, so sibling banks resolve (I1127b) */
    src.stream = live != NULL ? sel_live_source(live) : (fs != NULL ? sel_file_stream_source(fs) : NULL);
    memset(&sl->rp_info, 0, sizeof sl->rp_info);
    {
        uint32_t t0 = e->host->clock_ms(e->host);
        seg_open(open, &src, &e->rp_host, &sl->rp_info, &sl->rp_state); /* 8c4f */
        t0 = e->host->clock_ms(e->host) - t0;
        if (t0 > e->open_rp_ms_max) e->open_rp_ms_max = t0;
    }
    if (sl->rp_state == NULL) {
        drop_song(e, data, live, fs);
        sel_engine_report_error(e, "open_failed", err_detail);
        return 0;
    }
    sl->rp_hooks = hooks;
    sel_plugin_hold(hooks, 1);
    sl->song_data = data; /* the replayer reads it until close */
    sl->sid_chip_n = data != NULL ? sel_sid_chips(data, size, sl->sid_chip) : 0u;
    sl->sid_clock = data != NULL ? sel_sid_clock(data, size) : 0u;
    sl->stream = live;
    sl->fstream = fs;
    sl->stream_noted = 0;
    sl->dbl_state = 0;
    sl->dbl_sub = 0;
    sl->dbl_ms = 0;
    sl->cat_sub = 0;
    sl->cat_ms = 0;
    sl->cat_retry = 0;
    sl->bank_missing = (uint32_t)e->open_bank_missing;
    sl->path = e->host->mem_alloc(e->host, strlen(path) + 1u, SEL_MEM_FAST);
    if (sl->path != NULL) {
        memcpy(sl->path, path, strlen(path) + 1u);
    }
    sl->video = NULL; /* I285g-5: video_take sets it when the lookup started below answers */
    if (e->open_video[0] != '\0') {
        video_start(e, idx, e->open_video);
    }
    if (sl->path == NULL ||
        !start_subsong(e, sl, subsong == SEL_SUBSONG_DEFAULT ? sl->rp_info.default_subsong : subsong)) {
        close_slot(e, sl);
        sel_engine_report_error(e, "start_failed", err_detail);
        return 0;
    }
    /* I434f: take the catalogue length from the song-start read now; begin_song drops that entry right after this, and the first
     * song_length_ms (display duration) would otherwise ask the library on the UI thread. */
    if (play_meta_find(e, path) != NULL) catalogue_length_read(e, sl);
    if (skip_ms > 0) {
        /* The target is converted from ms to a frame once, here. */
        uint32_t target = (uint32_t)((uint64_t)skip_ms * e->rate / 1000u);
        if (e->open_applied_ms > 0u) {
            /* I285l: the pipe restarted at open_applied_ms, so the stream's first frame is that time; skip only the remainder. */
            sl->song_frames = (uint32_t)((uint64_t)e->open_applied_ms * e->rate / 1000u);
            e->seek_skipped = skip_frames(sl, target);
            e->seek_path = SEL_SEEK_PATH_SKIP;
        } else if (sl->rp_seek != NULL && sl->rp_seek(sl->rp_state, skip_ms)) {
            sl->song_frames = target;
            e->seek_skipped = 0;
            e->seek_path = SEL_SEEK_PATH_NATIVE;
        } else {
            e->seek_skipped = skip_frames(sl, target);
            e->seek_path = SEL_SEEK_PATH_SKIP;
        }
    }
    sample_position(sl);
    loudness_slot(e, sl, path);
    sl->busy = 1;
    memset(&sw, 0, sizeof sw);
    sw.kind = SEL_MSG_CMD;
    sw.id = SEL_RING_SWAP;
    sw.argc = 2;
    sw.args[0].type = SEL_ARG_UINT;
    sw.args[0].v.u = idx;
    sw.args[1].type = SEL_ARG_UINT;
    sw.args[1].v.u = queued; /* 0: switch now, 1: keep as the next song, 2: drop the next song */
    if (!sel_spsc_push(&e->swap_q, &sw)) {
        close_slot(e, sl);
        sel_engine_report_error(e, "start_failed", err_detail);
        return 0;
    }
    return 1;
}

static void cancel_next(sel_engine* e);

static const sel_play_meta* play_meta_find(const sel_engine* e, const char* path) {
    uint32_t i;
    for (i = 0; path != NULL && i < SEL_PLAY_META_N; i++) {
        if (e->pm[i].valid && strcmp(e->pm[i].path, path) == 0) return &e->pm[i];
    }
    return NULL;
}

/* I906g: runs on the read thread. */
static void play_meta_free_module(sel_engine* e, sel_play_meta* m);

/* A replayer that needs the whole file (not SEL_RP_STREAMING) gets the finished download from the read thread: prepare_slot's own drain
 * of a live stream would hold the pump (and the UI) for as long as the download takes. Radio/endless streams fail the drain as before. */
static void net_live_whole(sel_engine* e, sel_play_meta* m) {
    sel_net_read* r = &m->net;
    const sel_tag* hooks;
    size_t whole = 0;
    uint8_t* all;

    if (r->live == NULL || r->data == NULL) return;
    hooks = find_replayer(e, r->data, r->size, m->path);
    if (hooks != NULL && sel_tag_find(hooks, SEL_RP_STREAMING, 0) != 0) return;
    if (r->station) sel_live_mark_station(r->live); /* the drain refuses a radio stream only once it is marked */
    e->op_phase = SEL_OPEN_DOWNLOADING;
    all = sel_live_drain(r->live, &whole);
    if (all == NULL) {
        r->cancelled = SEL_ATOMIC_LOAD_ACQ(&e->cancel_gen) != SEL_ATOMIC_LOAD_ACQ(&e->cancel_served) || e->open_cancel != e->pm_cancel_start;
        r->fail = 1;
        r->status = sel_live_status(r->live);
    }
    sel_live_close(r->live);
    r->live = NULL;
    e->host->mem_free(e->host, r->data);
    r->data = all;
    r->size = whole;
}

static void play_meta_run(sel_engine* e) {
    sel_play_meta* m = &e->pm_job;
    char key[SEL_DEFERRED_PATH_MAX + 8];
    memset(m, 0, sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", e->pm_want);
    m->has_best = sel_library_best_source(e->lib, m->path, m->best, sizeof m->best); /* 2: the file is gone, best = its origin (I285n2j) */
    sel_library_song_config_get(e->lib, m->path, m->cfg, sizeof m->cfg);
    song_key(m->path, key, sizeof key);
    if (key[0] != '\0') m->loud_ok = sel_library_loudness_get_ex(e->lib, key, &m->cdb, &m->provisional) != 0;
    if (key[0] != '\0') m->has_lengths = sel_library_sticker_get(e->lib, key, "lengths_ms", m->lengths, sizeof m->lengths) != 0;
    {
        /* I1225: the remote download (whole file plus companions into the cache) runs here, on the read thread, so the
         * pump never waits on the network for a song start. read_song takes the answer from the entry. */
        const char* target = m->has_best ? m->best : m->path;
        if (sel_cache_is_remote(target) && strlen(target) < sizeof m->fetch_key) {
            snprintf(m->fetch_key, sizeof m->fetch_key, "%s", target);
            sel_net_set_cancel(&e->open_cancel, e->pm_cancel_start); /* I1415: CANCEL_OPEN or a newer OPEN ends this download */
            m->fetch_rc = sel_library_fetch_ex(e->lib, target, e->pm_rules, m->cached, sizeof m->cached, &m->files, &e->op_watch);
            sel_net_set_cancel(NULL, 0);
            if (m->fetch_rc <= 0) {
                m->fetch_status = sel_library_fetch_status(e->lib);
            } else {
                m->banks_missing = sel_library_fetch_banks_missing(e->lib);
            }
            m->fetched = 1;
        }
        if (!m->fetched && !sel_cache_watch_cancelled(&e->op_watch)) {
            /* I1416a: a station URL, a .pls/.m3u resolve, the live open and its head, or a whole stream read run here too; STOP, CANCEL_OPEN
             * and a newer OPEN bump open_cancel, which ends these waits. A live stream is cancelled against cancel_gen from `pm_served`. */
            sel_net_set_cancel(&e->open_cancel, e->pm_cancel_start);
            net_station(e, target, &m->net, e->pm_start_ms);
            if (!m->net.fail && m->net.station && sel_cache_is_remote(m->net.path) && strlen(m->net.path) < sizeof m->fetch_key) {
                /* I1416b: a station that resolves to a library key is fetched here, so read_song never fetches on the pump */
                snprintf(m->fetch_key, sizeof m->fetch_key, "%s", m->net.path);
                m->fetch_rc = sel_library_fetch_ex(e->lib, m->net.path, e->pm_rules, m->cached, sizeof m->cached, &m->files, &e->op_watch);
                if (m->fetch_rc <= 0) m->fetch_status = sel_library_fetch_status(e->lib);
                else m->banks_missing = sel_library_fetch_banks_missing(e->lib);
                m->fetched = 1;
            } else if (!m->net.fail && !(m->net.station && sel_cache_is_remote(m->net.path))) {
                net_stream(e, m->net.station ? m->net.path : target, 1, e->pm_served, 1, &m->net);
                net_live_whole(e, m);
            }
            sel_net_set_cancel(NULL, 0);
            m->net_done = 1;
        }
        /* I1415: a folder archive is unpacked here too, so the pump only starts the replayer. */
        if (!sel_cache_watch_cancelled(&e->op_watch) && (m->fetched ? m->fetch_rc > 0 : !m->net.station && !m->net.fail && !sel_cache_is_remote(target) && !sel_stream_is_url(target))) {
            size_t fsz = 0;
            const char* src = m->fetched ? m->cached : target;
            uint8_t* file = read_whole_file(e, src, &fsz);

            if (file != NULL) {
                if (sel_archive_is_folder(sel_archive_kind(file, fsz))) e->op_phase = SEL_OPEN_UNPACKING;
                m->module = archive_pick_module(e, file, fsz, &e->op_watch, m->member, &m->module_size);
                if (m->module == NULL && strlen(src) < sizeof m->file_src) {
                    m->file = file; /* I1416c: read_song takes it instead of reading the file again on the pump */
                    m->file_size = fsz;
                    snprintf(m->file_src, sizeof m->file_src, "%s", src);
                } else {
                    e->host->mem_free(e->host, file);
                }
            }
        }
    }
    m->valid = !sel_cache_watch_cancelled(&e->op_watch); /* I1415: a cancelled run publishes nothing, so no song starts late */
    if (!m->valid) play_meta_free_module(e, m);
}

/* 1 when the start of `path` may run now. Otherwise posts the read (one at a time) and returns 0: the caller retries on the next pump. */
static int play_meta_ready(sel_engine* e, const char* path, uint32_t start_ms) {
    if (e->lib == NULL || play_meta_find(e, path) != NULL) return 1;
    if (lib_read_idle(&e->rd_play) && strlen(path) < sizeof e->pm_want) {
        snprintf(e->pm_want, sizeof e->pm_want, "%s", path);
        e->pm_start_ms = start_ms;
        e->pm_cancel_start = e->open_cancel;
        e->pm_served = SEL_ATOMIC_LOAD_ACQ(&e->cancel_served);
        memset(&e->op_watch, 0, sizeof e->op_watch); /* I1415: the read thread is idle, so the counters restart here */
        e->op_watch.gen = &e->open_cancel;
        e->op_watch.start = e->open_cancel;
        sel_companion_rules(e->registry_count, e->registry_get, e->pm_rules, sizeof e->pm_rules);
        lib_read_post(e, &e->rd_play, play_meta_run);
    }
    return 0;
}

static void play_meta_free_module(sel_engine* e, sel_play_meta* m) {
    if (m->module != NULL) e->host->mem_free(e->host, m->module);
    m->module = NULL;
    if (m->file != NULL) e->host->mem_free(e->host, m->file);
    m->file = NULL;
    if (m->net.data != NULL) e->host->mem_free(e->host, m->net.data);
    if (m->net.live != NULL) sel_live_close(m->net.live);
    m->net.data = NULL;
    m->net.live = NULL;
}

static void play_meta_publish(sel_engine* e) {
    play_meta_free_module(e, &e->pm[e->pm_next % SEL_PLAY_META_N]);
    e->pm[e->pm_next % SEL_PLAY_META_N] = e->pm_job;
    if (e->pm_job.fetched) e->open_fetch_reads++;
    if (e->pm_job.module != NULL) e->open_unpack_reads++;
    e->pm_job.module = NULL; /* the entry owns it now */
    e->pm_job.file = NULL;
    e->pm_job.net.data = NULL;
    e->pm_job.net.live = NULL;
    e->pm_next++;
    e->play_meta_reads++;
}

static void play_meta_drop(sel_engine* e, const char* path) {
    uint32_t i;
    for (i = 0; i < SEL_PLAY_META_N; i++) {
        if (e->pm[i].valid && strcmp(e->pm[i].path, path) == 0) {
            e->pm[i].valid = 0;
            play_meta_free_module(e, &e->pm[i]);
        }
    }
}

static int begin_song_run(sel_engine* e, uint32_t kind, const char* path, uint32_t subsong, uint32_t seek_to);

/* I1415: tracks the open in progress around begin_song_run and lets a newer OPEN end the download of an older one. */
static int begin_song(sel_engine* e, uint32_t kind, const char* path, uint32_t subsong, uint32_t seek_to) {
    int r;

    if (kind == SEL_BEGIN_OPEN && path != NULL) {
        const char* p = strncmp(path, "local:", 6) == 0 ? path + 6 : path;
        const char* o = strncmp(e->op_path, "local:", 6) == 0 ? e->op_path + 6 : e->op_path;

        if (!e->op_active || strcmp(p, o) != 0) {
            if (!lib_read_idle(&e->rd_fetch)) SEL_ATOMIC_INC_REL(&e->fetch_cancel); /* I1416b */
            if (!lib_read_idle(&e->rd_play) && strcmp(e->pm_want, p) != 0) {
                SEL_ATOMIC_INC_REL(&e->open_cancel); /* the click on another song ends the old download at once */
            }
            snprintf(e->op_path, sizeof e->op_path, "%s", path);
            e->op_start_ms = e->host->clock_ms(e->host);
            e->op_phase = SEL_OPEN_CONNECTING;
            e->op_active = 1;
        }
    }
    r = begin_song_run(e, kind, path, subsong, seek_to);
    if (kind == SEL_BEGIN_OPEN && !(r && e->deferred)) {
        e->op_active = 0;
    }
    return r;
}

/* One song change (SEL_BEGIN_*). Both slots busy means the audio thread has
 * not yet returned the old one: the request waits for the next pump. Returns
 * 0 when the song could not be started (an ERROR was reported). */
static int begin_song_run(sel_engine* e, uint32_t kind, const char* path, uint32_t subsong, uint32_t seek_to) {
    uint32_t idx;
    sel_message ev;

    if (kind == SEL_BEGIN_OPEN) e->sf_wait = -1; /* I710ga4: prepare_slot sets it again when this open waits for a system file */
    if (path != NULL && strncmp(path, "local:", 6) == 0) path += 6; /* a library key (I211): the file is the part after "local:" */
    const char* detail = kind == SEL_BEGIN_OPEN     ? path
                         : kind == SEL_BEGIN_SUBSONG ? "SUBSONG"
                         : kind == SEL_BEGIN_SEEK    ? "SEEK"
                                                     : "PREV";
    cancel_next(e);
    reclaim_slots(e);
    if (!find_free_slot(e, &idx)) {
        size_t n = strlen(path);
        if (n >= SEL_DEFERRED_PATH_MAX) {
            sel_engine_report_error(e, "open_failed", detail);
            return 0;
        }
        memcpy(e->deferred_path, path, n + 1u);
        e->deferred = kind;
        e->deferred_subsong = subsong;
        e->deferred_seek = seek_to;
        e->song_over = 0;
        return 1;
    }
    if (!play_meta_ready(e, path, kind == SEL_BEGIN_SEEK || kind == SEL_BEGIN_OPEN ? seek_to : 0)) {
        size_t n = strlen(path);
        if (n >= SEL_DEFERRED_PATH_MAX) {
            sel_engine_report_error(e, "open_failed", detail);
            return 0;
        }
        memcpy(e->deferred_path, path, n + 1u); /* I906g: the start waits for its library read like it waits for a free slot */
        e->deferred = kind;
        e->deferred_subsong = subsong;
        e->deferred_seek = seek_to;
        e->song_over = 0;
        e->pm_wait = 1;
        return 1;
    }
    if (kind == SEL_BEGIN_OPEN && e->op_active && e->op_phase != SEL_OPEN_STARTING) {
        const sel_play_meta* got = play_meta_find(e, path);

        if (got != NULL && got->fetched && strlen(path) < sizeof e->deferred_path) {
            e->op_phase = SEL_OPEN_STARTING; /* I1415: one pump shows "Starting" before the replayer open blocks it */
            memcpy(e->deferred_path, path, strlen(path) + 1u);
            e->deferred = kind;
            e->deferred_subsong = subsong;
            e->deferred_seek = seek_to;
            e->pm_wait = 0;
            return 1;
        }
    }
    e->pm_wait = 0;
    e->deferred = 0;
    if (kind == SEL_BEGIN_OPEN) {
        song_config_load(e, path);
    }
    {
        uint32_t t0 = e->host->clock_ms(e->host);
        int ok = prepare_slot(e, idx, path, subsong, kind == SEL_BEGIN_SEEK || kind == SEL_BEGIN_OPEN ? seek_to : 0, detail, 0);
        t0 = e->host->clock_ms(e->host) - t0;
        if (t0 > e->open_prepare_ms_max) e->open_prepare_ms_max = t0;
        if (!ok) {
            play_meta_drop(e, path);
            return 0;
        }
    }
    play_meta_drop(e, path);
    e->cur = idx;
    e->song_over = 0;
    if (e->flush != NULL) {
        e->flush(e->flush_ctx); /* I1039: audio the output queued ahead belongs to the old position */
    }
    if (kind == SEL_BEGIN_OPEN) {
        hist_end(e, 1); /* a song still open here was replaced by the user */
        hist_begin(e, path);
        e->songs_opened++;
        evt_init(&ev, SEL_EVT_SONG_OPENED);
        evt_tags(&ev, slot_meta(&e->slot[idx]));
        emit(e, &ev);
        meta_fill_writeback(e, &e->slot[idx]);
        if (seek_to > 0) { /* a share link with t=<ms> opens at that position (I180) */
            evt_init(&ev, SEL_EVT_SEEKED);
            evt_uint(&ev, e->slot[idx].song_frames);
            emit(e, &ev);
        }
    } else if (kind == SEL_BEGIN_RESTART) {
        evt_init(&ev, SEL_EVT_SEEKED);
        evt_uint(&ev, 0);
        emit(e, &ev);
    } else if (kind == SEL_BEGIN_SEEK) {
        evt_init(&ev, SEL_EVT_SEEKED);
        evt_uint(&ev, e->slot[idx].song_frames);
        emit(e, &ev);
    }
    emit_position(e, &e->slot[idx]);
    return 1;
}

static int open_share_link(sel_engine* e, const char* text);

/* I406b: pins `key` into the library when it is a hit of the finished search (key `source:path`). The hit is copied into
 * the library's ring and written on the library job thread, so the command thread never waits (I782). Called by every
 * action that commits to a hit: OPEN, queue insert, playlist add and SOURCE_PIN. A key that is no hit does nothing; while
 * a search runs the table is being rewritten, so nothing is matched. Returns 1 when the key was a hit. */
/* I906f2: the pin is a queued write. s[0] source, s[1] path, s[2] title; res holds artist and format (NUL separated). */
/* I1231b/I1305f: the writer thread drops the cached searches of the switched-off sources (s[0] is the sources_off list). */
static void wq_cache_drop_run(sel_library* lib, sel_wq_op* op) {
    (void)sel_library_search_cache_drop(lib, op->s[0]);
}

/* op->res holds u2 records of six NUL-terminated strings: source, path, title, artist, format, length in ms ("0" = unknown). One op pins a
 * whole play context (YT-IDS-D4F7: a pin op per hit filled the 64-op ring, so hits past the 32nd got no songs row and the queue showed
 * youtube:<id>). */
static void wq_pin_run(sel_library* lib, sel_wq_op* op) {
    const char* p = (const char*)op->res;
    uint32_t r;

    for (r = 0; r < op->u2; r++) {
        const char* f[6];
        char key[SEL_DEFERRED_PATH_MAX];
        int k;

        for (k = 0; k < 6; k++, p += strlen(p) + 1u) f[k] = p;
        sel_library_pin(lib, f[0], f[1], f[2], f[3], f[4]);
        if (strcmp(f[5], "0") != 0 && snprintf(key, sizeof key, "%s:%s", f[0], f[1]) < (int)sizeof key) { /* I285y: the length outlives the search table, so a replay from the library can scrub */
            sel_library_sticker_set(lib, key, "lengths_ms", f[5]);
        }
    }
}

static void wq_pin_done(sel_engine* e, sel_wq_op* op) {
    e->source_pins += op->u2;
}

/* I1019a: the hits of the current query as one list, bucket by bucket in registry order (only finished buckets hold hits). */
/* I1091: the hits a bucket publishes: its finished answer, or the previous answer held while the same query re-runs (search_refresh). */
static uint32_t search_bucket_shown(const struct sel_search_bucket* bk) {
    return bk->state == SEARCH_DONE || bk->held ? bk->n : 0u;
}

static uint32_t search_total(const sel_engine* e) {
    uint32_t b, n = 0;

    for (b = 0; b < e->search_buckets; b++) {
        n += search_bucket_shown(&e->search_bucket[b]);
    }
    return n;
}

/* YT-IDS-D4F7: a bucket that published hits takes the next land order once per query, so the hit list keeps its first landing's place. */
static void search_bucket_landed(sel_engine* e, struct sel_search_bucket* bk) {
    if (bk->n > 0u && bk->land == 0u) bk->land = ++e->search_land_seq;
}

/* Hit `idx` of the list the UIs show (list=hits): buckets in land order, not registry order, because the UIs append the hit events as
 * they arrive (YT-IDS-D4F7: a double click on row k played the neighbour when the sources landed out of registry order). */
static const sel_search_hit* search_hit_at(const sel_engine* e, uint32_t idx, const char** source) {
    uint32_t b, prev = 0u;

    for (;;) {
        uint32_t best = e->search_buckets, n;

        for (b = 0; b < e->search_buckets; b++) {
            const struct sel_search_bucket* bk = &e->search_bucket[b];

            if (bk->land > prev && search_bucket_shown(bk) > 0u && (best == e->search_buckets || bk->land < e->search_bucket[best].land)) best = b;
        }
        if (best == e->search_buckets) return NULL;
        n = search_bucket_shown(&e->search_bucket[best]);
        if (idx < n) {
            if (source != NULL) *source = e->search_bucket[best].id;
            return &e->search_bucket[best].hit[idx];
        }
        idx -= n;
        prev = e->search_bucket[best].land;
    }
}

/* 1 while a search is rewriting the hit table behind the UI. Serial build: the worker fills the table in place. Threaded build:
 * job threads fill private buffers and the pump copies them in on landing (search_serial moves then), so the landed sections stay readable. */
static int search_table_busy(const sel_engine* e) {
#if defined(SEL_LI_THREAD)
    (void)e;
    return 0;
#else
    return e->search_running;
#endif
}

static const sel_search_hit* search_find(sel_engine* e, const char* key, const char** source) {
    uint32_t b, i;

    if (e->lib == NULL || search_table_busy(e) || key == NULL) return NULL;
    for (b = 0; b < e->search_buckets; b++) { /* order does not matter here: walk the table, not the land-ordered list */
        const struct sel_search_bucket* bk = &e->search_bucket[b];
        uint32_t n = search_bucket_shown(bk);

        for (i = 0; i < n; i++) {
            if (strcmp(bk->hit[i].key, key) == 0) {
                if (source != NULL) *source = bk->id;
                return &bk->hit[i];
            }
        }
    }
    return NULL;
}

/* I285k step 2: a playlist hit (source expand hook) becomes a Selecta playlist named after it, built on the writer thread (the helper
 * blocks); `start` plays it from track 1 once it exists. 1 when `key` was a playlist hit (handled, never pinned as a song). */
static void wq_expand_run(sel_library* lib, sel_wq_op* op) {
    op->u1 = 0u;
    op->rc = sel_library_import_expand(lib, op->s[0], op->s[1], op->s[2], &op->u1);
}

static void wq_expand_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) {
        sel_engine_report_error(e, "not_found", "PLAYLIST_IMPORT");
        return;
    }
    folders_reload_posted(e);
    e->expand_id = op->u1; /* I285v: the UIs open the new playlist so its songs are listed */
    e->expand_runs++;
    if (op->u2) playlist_play(e, op->u1, "PLAYLIST_IMPORT");
}

static int expand_hit(sel_engine* e, const char* key, int start) {
    const char* source = "";
    const sel_search_hit* hit = search_find(e, key, &source);
    sel_wq_op* op;

    if (hit == NULL || !hit->playlist) return 0;
    op = wq_new(e, wq_expand_run, wq_expand_done, source, key + strlen(source) + 1u, hit->title);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_IMPORT");
        return 1;
    }
    op->u2 = start != 0;
    wq_submit(e);
    return 1;
}

/* I285z2b: opens the pipe of a streams source's song early (YouTube: its resolve takes 4-19 s), so a later OPEN of the same song adopts it.
 * Called where a search hit is selected into the queue and for the next queue entry; sel_live_prewarm dedups by pipe command. */
static void pw_run(sel_engine* e) {
    sel_net_read r;

    if (e->pw_job_cancel[0] != '\0') {
        memset(&r, 0, sizeof r);
        net_station(e, e->pw_job_cancel, &r, 0u);
        if (!r.fail && r.station) sel_live_prewarm_cancel(r.path);
    }
    if (e->pw_job_want[0] != '\0') {
        memset(&r, 0, sizeof r);
        net_station(e, e->pw_job_want, &r, 0u);
        if (!r.fail && r.station) sel_live_prewarm(e->host, r.path, e->host->clock_ms(e->host));
    }
}

/* I1549b: hands the pending keys to rd_pw when it is idle; the pump's take of rd_pw calls this again for keys that came meanwhile. */
static void pw_post(sel_engine* e) {
    if ((e->pw_want[0] == '\0' && e->pw_cancel[0] == '\0') || !lib_read_idle(&e->rd_pw)) return;
    memcpy(e->pw_job_want, e->pw_want, sizeof e->pw_want);
    memcpy(e->pw_job_cancel, e->pw_cancel, sizeof e->pw_cancel);
    e->pw_want[0] = e->pw_cancel[0] = '\0';
    lib_read_post(e, &e->rd_pw, pw_run);
}

static void stream_prewarm(sel_engine* e, const char* key) {
    snprintf(e->pw_want, sizeof e->pw_want, "%s", key);
    pw_post(e);
}

/* One pin record (see wq_pin_run) of `hit` into w, or only its size when w is NULL. */
static size_t pin_record(const sel_search_hit* hit, const char* source, const char* key, char* w) {
    char ms[16];
    const char* f[6];
    size_t n = 0, l;
    int k;

    snprintf(ms, sizeof ms, "%u", (unsigned)(hit->duration * 1000u));
    f[0] = source;
    f[1] = key + strlen(source) + 1u;
    f[2] = hit->title;
    f[3] = hit->artist;
    f[4] = hit->format;
    f[5] = ms;
    for (k = 0; k < 6; k++) {
        l = strlen(f[k]) + 1u;
        if (w != NULL) memcpy(w + n, f[k], l);
        n += l;
    }
    return n;
}

/* Pins the hits among keys[0..n-1] in ONE writer op (non-hits are skipped); returns the hits pinned. keys[0]'s length is kept for
 * the song start (I285l: shortcut: one hit's length, the one that plays first). prewarm 0: the caller starts the song itself (OPEN)
 * or adds many hits at once (a play context), where each prewarm would kill the last. */
static uint32_t search_pin_keys(sel_engine* e, const char* const* keys, uint32_t n, int prewarm, const char* verb) {
    uint32_t i, hits = 0;
    size_t total = 0;
    char* res;
    sel_wq_op* op;

    if (e->lib == NULL || search_table_busy(e) || search_total(e) == 0u) return 0u;
    for (i = 0; i < n; i++) {
        const char* source = "";
        const sel_search_hit* hit = search_find(e, keys[i], &source);

        if (hit == NULL) continue;
        if (hits == 0u && hit->duration > 0u && strlen(keys[i]) < sizeof e->hit_len_key) {
            memcpy(e->hit_len_key, keys[i], strlen(keys[i]) + 1u);
            e->hit_len_ms = hit->duration * 1000u;
        }
        total += pin_record(hit, source, keys[i], NULL);
        hits++;
    }
    if (hits == 0u) return 0u;
    res = (char*)e->host->mem_alloc(e->host, total, SEL_MEM_FAST);
    op = res != NULL ? wq_new(e, wq_pin_run, wq_pin_done, NULL, NULL, NULL) : NULL;
    if (op == NULL) {
        if (res != NULL) e->host->mem_free(e->host, res);
        sel_engine_report_error(e, "library_busy", verb);
        return hits;
    }
    for (total = 0, i = 0; i < n; i++) {
        const char* source = "";
        const sel_search_hit* hit = search_find(e, keys[i], &source);

        if (hit != NULL) total += pin_record(hit, source, keys[i], res + total);
    }
    op->res = res;
    op->u2 = hits;
    wq_submit(e);
    if (prewarm) stream_prewarm(e, keys[0]);
    return hits;
}

static int search_pin(sel_engine* e, const char* key, int prewarm) {
    return key != NULL && search_pin_keys(e, &key, 1u, prewarm, "SOURCE_PIN") > 0u;
}

static void cmd_SOURCE_PIN(sel_engine* e, const sel_message* m) {
    if (!search_pin(e, m->args[0].v.s, 1)) {
        sel_engine_report_error(e, "not_a_hit", "SOURCE_PIN");
    }
}

/* I710ga4: a system file landed (download or SYSFILE_INSTALL): announce it and re-open the song that waited for it. */
static void sf_landed(sel_engine* e, uint32_t i) {
    sel_message ev;
    sel_sf_entry* en = &e->sf[i];
    char path[SEL_DEFERRED_PATH_MAX];
    uint32_t sub;
    int waiting = e->sf_wait == (int)i;

    en->state = SEL_SF_DONE;
    e->sf_installed++;
    evt_init(&ev, SEL_EVT_SYSFILE_READY);
    evt_str(&ev, en->decl.label);
    emit(e, &ev);
    if (!waiting) return;
    copy_str(path, sizeof path, e->sf_wait_path);
    sub = e->sf_wait_sub;
    if (begin_song(e, SEL_BEGIN_OPEN, path, sub, 0)) {
        e->sf_reopens++;
        set_play(e, SEL_PLAYING);
    }
}

static void sf_failed(sel_engine* e, uint32_t i, const char* reason) {
    sel_message ev;

    e->sf[i].state = SEL_SYSF_ST_FAILED;
    evt_init(&ev, SEL_EVT_SYSFILE_FAILED);
    evt_str(&ev, e->sf[i].decl.label);
    evt_str(&ev, reason);
    emit(e, &ev);
}

static void sf_poll(sel_engine* e) {
    uint32_t i;

    if (e->lib == NULL) return;
    for (i = 0; i < e->sf_n; i++) {
        if (e->sf[i].state != SEL_SYSF_ST_FETCHING) continue;
        switch (sel_library_sysfile_poll(e->lib, e->sf[i].name)) {
        case SEL_SYSF_RUNNING: break;
        case SEL_SYSF_OK:
            {
                char found[320];
                if (sel_sysfile_resolve(e->config_dir, &e->sf[i].decl, found, sizeof found)) {
                    copy_str(e->sf[i].path, sizeof e->sf[i].path, found);
                    sf_landed(e, i);
                } else {
                    sf_failed(e, i, "install_not_found");
                }
            }
            break;
        case SEL_SYSF_NO_MATCH: sf_failed(e, i, "no_match"); break;
        default: sf_failed(e, i, "all_urls_failed"); break;
        }
    }
}

static sel_sf_entry* sf_find(sel_engine* e, const char* name, uint32_t* idx) {
    uint32_t i;

    for (i = 0; i < e->sf_n; i++) {
        if (strcmp(e->sf[i].name, name) == 0) {
            *idx = i;
            return &e->sf[i];
        }
    }
    return NULL;
}

static void cmd_SYSFILE_INSTALL(sel_engine* e, const sel_message* m) {
    uint32_t i;
    sel_sf_entry* en = sf_find(e, m->args[0].v.s, &i);

    if (en == NULL) {
        sel_engine_report_error(e, "unknown_sysfile", m->args[0].v.s);
        return;
    }
    if (!sel_sysfile_install(e->config_dir, &en->decl, m->args[1].v.s, e->sf_err, sizeof e->sf_err)) {
        sf_failed(e, i, e->sf_err);
        return;
    }
    if (!sel_sysfile_resolve(e->config_dir, &en->decl, en->path, sizeof en->path)) {
        sf_failed(e, i, "install_not_found");
        return;
    }
    sf_landed(e, i);
}

static void cmd_SYSFILE_RETRY(sel_engine* e, const sel_message* m) {
    uint32_t i;
    sel_sf_entry* en = sf_find(e, m->args[0].v.s, &i);

    if (en == NULL) {
        sel_engine_report_error(e, "unknown_sysfile", m->args[0].v.s);
        return;
    }
    if (en->state != SEL_SYSF_ST_FAILED) return;
    if (e->lib != NULL && sel_library_sysfile_request(e->lib, e->config_dir, &en->decl)) {
        en->state = SEL_SYSF_ST_FETCHING;
        e->sf_fetches++;
    }
}

static void support_run(sel_engine* e) {
    sel_support_result worst = SEL_SUPPORT_OK;
    e->sup_have = sel_support_get_plugin(e->sup_cache, e->sup_plugin, e->sup_consent, &e->sup_total, &worst);
    e->sup_result = (int)worst;
    __atomic_store_n(&e->sup_state, 2, __ATOMIC_RELEASE);
}

#if defined(SEL_LI_THREAD)
static void* support_job(void* arg) {
    support_run((sel_engine*)arg);
    return NULL;
}
#endif

/* I1223f: mode "get" downloads the plugin's missing files when the pref library.support_downloads is on (no request
 * otherwise); mode "count" never requests, it only counts what the cache holds. One run at a time. */
static void cmd_SUPPORT_GET(sel_engine* e, const sel_message* m) {
    sel_cache cache;
    if (__atomic_load_n(&e->sup_state, __ATOMIC_ACQUIRE) != 0) return;
    sel_cache_init(&cache, NULL, 0);
    if (snprintf(e->sup_cache, sizeof e->sup_cache, "%s", cache.dir) >= (int)sizeof e->sup_cache ||
        snprintf(e->sup_plugin, sizeof e->sup_plugin, "%s", m->args[0].v.s) >= (int)sizeof e->sup_plugin) {
        sel_engine_report_error(e, "unknown_support", m->args[0].v.s);
        return;
    }
    e->sup_consent = strcmp(m->args[1].v.s, "get") == 0 && strcmp(e->prefs.value[SEL_PREF_LIBRARY_SUPPORT], "on") == 0;
#if defined(SEL_LI_THREAD)
    __atomic_store_n(&e->sup_state, 1, __ATOMIC_RELEASE);
    if (pthread_create(&e->sup_thread, NULL, support_job, e) == 0) return;
#endif
    support_run(e); /* no thread (Amiga, or creation failed): answered in this call */
}

/* The pump takes a finished run and publishes it in sel_state. */
static void support_take(sel_engine* e) {
    if (__atomic_load_n(&e->sup_state, __ATOMIC_ACQUIRE) != 2) return;
#if defined(SEL_LI_THREAD)
    (void)pthread_join(e->sup_thread, NULL);
#endif
    e->state.support_have = e->sup_have;
    e->state.support_total = e->sup_total;
    e->state.support_result = (uint32_t)e->sup_result;
    e->state.support_serial++;
    __atomic_store_n(&e->sup_state, 0, __ATOMIC_RELEASE);
}

static void pi_find_run(sel_engine* e) {
    memset(&e->pi_found, 0, sizeof e->pi_found);
    e->pi_result = sel_pi_find(&e->pi_found, SEL_PI_FIND_WAIT_MS);
    __atomic_store_n(&e->pi_state, 2, __ATOMIC_RELEASE);
}

#if defined(SEL_LI_THREAD)
static void* pi_find_job(void* arg) {
    pi_find_run((sel_engine*)arg);
    return NULL;
}
#endif

/* I1530c (plan 2026-11-25-pi-offload.md B2): one broadcast and a 1 s window. A found helper fills pi.address and pi.port.
 * shortcut: the Amiga has no thread here, so the pump blocks up to 1 s on a Find the user asked for; move it to a task
 * if that pause is heard. */
static void cmd_PI_FIND(sel_engine* e, const sel_message* m) {
    (void)m;
    if (__atomic_load_n(&e->pi_state, __ATOMIC_ACQUIRE) != 0) return;
#if defined(SEL_LI_THREAD)
    __atomic_store_n(&e->pi_state, 1, __ATOMIC_RELEASE);
    if (pthread_create(&e->pi_thread, NULL, pi_find_job, e) == 0) return;
#endif
    pi_find_run(e);
}

static void pi_find_take(sel_engine* e) {
    char port[8];
    if (__atomic_load_n(&e->pi_state, __ATOMIC_ACQUIRE) != 2) return;
#if defined(SEL_LI_THREAD)
    (void)pthread_join(e->pi_thread, NULL);
#endif
    if (e->pi_result == SEL_PI_FIND_FOUND) {
        snprintf(port, sizeof port, "%u", e->pi_found.port);
        (void)sel_prefs_set(&e->prefs, "pi.address", e->pi_found.addr);
        (void)sel_prefs_set(&e->prefs, "pi.port", port);
        if (e->config_dir[0] != '\0' && !sel_prefs_save(&e->prefs, e->config_dir)) {
            sel_engine_report_error(e, "prefs_save_failed", e->config_dir);
        }
        sel_pi_health_reset();
        apply_pi_tls_prefs(e); /* I1530e: the found address takes the https route when pi.tls is on */
        snprintf(e->state.pi_status, sizeof e->state.pi_status, "Found %s at %s:%u", e->pi_found.name, e->pi_found.addr, e->pi_found.port);
    } else {
        snprintf(e->state.pi_status, sizeof e->state.pi_status, "%s",
                 e->pi_result == SEL_PI_FIND_NONE ? "No Raspberry Pi helper answered" : "Find failed: no network");
    }
    e->state.pi_serial++;
    __atomic_store_n(&e->pi_state, 0, __ATOMIC_RELEASE);
}

/* I285b: a pasted youtube.com link becomes youtube:<id> (written to buf); only a streams source's key replaces the URL (a modland
 * URL still streams as given). Returns buf or ref. OPEN and the queue adders share it. */
static const char* stream_key_of_url(const char* ref, char* buf, size_t n) {
    char src[SEL_SOURCE_ID_MAX], path[SEL_DEFERRED_PATH_MAX];

    return sel_song_key_of_url(ref, buf, n) && sel_song_key_split(buf, src, sizeof src, path, sizeof path) && sel_source_is_stream(src) ? buf
                                                                                                                                  : ref;
}

static void cmd_OPEN(sel_engine* e, const sel_message* m) {
    if (sel_share_is_link(m->args[0].v.s)) {
        open_share_link(e, m->args[0].v.s);
        return;
    }
    if (playlist_key_play(e, m->args[0].v.s, "OPEN", 1)) return; /* I1389: never hand a .prg playlist to the replayer lookup */
    char url_key[SEL_DEFERRED_PATH_MAX];
    const char* arg = stream_key_of_url(m->args[0].v.s, url_key, sizeof url_key);

    if (expand_hit(e, arg, 1)) return; /* I285k step 2: a playlist hit imports and starts at track 1 */
    search_pin(e, arg, 0); /* I1549b: the OPEN starts the pipe itself */
    e->q_playing = 0;
    e->open_failed = !begin_song(e, SEL_BEGIN_OPEN, arg, SEL_SUBSONG_DEFAULT, 0);
}

/* Starts the open song's file again in the idle slot: SUBSONG (n) or
 * PREV's restart. The path lives in the slot that reclaim may close, so it
 * is copied first. 0: no song open. */
static int reopen_current(sel_engine* e, uint32_t kind, uint32_t subsong, uint32_t seek_to, const char* who) {
    sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    if (cur == NULL || cur->rp_state == NULL) {
        sel_engine_report_error(e, "no_song", who);
        return 0;
    }
    if (strlen(cur->path) >= SEL_DEFERRED_PATH_MAX) {
        sel_engine_report_error(e, "start_failed", who);
        return 0;
    }
    memcpy(e->subsong_path, cur->path, strlen(cur->path) + 1u);
    return begin_song(e, kind, e->subsong_path, subsong == SEL_SUBSONG_DEFAULT ? cur->subsong : subsong,
                      seek_to);
}

static void cmd_SUBSONG(sel_engine* e, const sel_message* m) {
    uint32_t n = m->args[0].v.u;
    sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    if (cur != NULL && cur->rp_state != NULL && n >= cur->rp_info.subsong_count) {
        sel_engine_report_error(e, "range", "SUBSONG");
        return;
    }
    reopen_current(e, SEL_BEGIN_SUBSONG, n, 0, "SUBSONG");
}

/* SEEK "ms" | "+ms" | "-ms": absolute or relative to the playing position,
 * clamped at 0. The target stays in ms; prepare_slot converts it to a frame once. */
static void cmd_SEEK(sel_engine* e, const sel_message* m) {
    const char* a = m->args[0].v.s;
    const sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    int64_t ms = 0;
    int rel = 0, neg = 0;
    if (cur == NULL || cur->rp_state == NULL) {
        sel_engine_report_error(e, "no_song", "SEEK");
        return;
    }
    if (a != NULL && (*a == '+' || *a == '-')) {
        rel = 1;
        neg = *a == '-';
        a++;
    }
    if (a == NULL || *a == '\0') {
        sel_engine_report_error(e, "range", "SEEK");
        return;
    }
    for (; *a != '\0'; a++) {
        if (*a < '0' || *a > '9' || ms > 4000000000000LL) {
            sel_engine_report_error(e, "range", "SEEK");
            return;
        }
        ms = ms * 10 + (*a - '0');
    }
    if (rel) {
        int64_t now = (int64_t)((uint64_t)cur->song_frames * 1000u / e->rate);
        ms = neg ? now - ms : now + ms;
        if (ms < 0) {
            ms = 0;
        }
    }
    if (ms > 4000000) { /* far beyond any song; keeps ms * rate inside 32 bits */
        ms = 4000000;
    }
    reopen_current(e, SEL_BEGIN_SEEK, SEL_SUBSONG_DEFAULT, (uint32_t)ms, "SEEK");
}

/* I285o3 (design 2026-11-24-i285o section 2): chapter moves are plain seeks to a chapter start. NEXT goes to the first chapter
 * after the position; PREV to the current chapter's start when more than 3 s in, else to the chapter before it. */
static void chapter_seek(sel_engine* e, int next, const char* who) {
    const sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    uint32_t now, i, at = 0;

    if (cur == NULL || cur->rp_state == NULL) {
        sel_engine_report_error(e, "no_song", who);
        return;
    }
    if (e->chap_count == 0) {
        sel_engine_report_error(e, "no_chapters", who);
        return;
    }
    now = (uint32_t)((uint64_t)cur->song_frames * 1000u / e->rate);
    for (i = 0; i + 1u < e->chap_count && e->chap[i + 1u].start_ms <= now; i++) {
    }
    if (e->chap[i].start_ms > now) { /* before the first chapter */
        at = next ? e->chap[i].start_ms : 0u;
    } else if (next) {
        if (i + 1u >= e->chap_count) {
            sel_engine_report_error(e, "range", who);
            return;
        }
        at = e->chap[i + 1u].start_ms;
    } else {
        at = now - e->chap[i].start_ms > 3000u || i == 0 ? e->chap[i].start_ms : e->chap[i - 1u].start_ms;
    }
    reopen_current(e, SEL_BEGIN_SEEK, SEL_SUBSONG_DEFAULT, at, who);
}

static void cmd_CHAPTER_NEXT(sel_engine* e, const sel_message* m) {
    (void)m;
    chapter_seek(e, 1, "CHAPTER_NEXT");
}

static void cmd_CHAPTER_PREV(sel_engine* e, const sel_message* m) {
    (void)m;
    chapter_seek(e, 0, "CHAPTER_PREV");
}

/* ---- queue ----------------------------------------------------------- */

static void emit_queue_changed(sel_engine* e) {
    sel_message m;
    evt_init(&m, SEL_EVT_QUEUE_CHANGED);
    evt_uint(&m, e->queue.version);
    emit(e, &m);
    evt_init(&m, SEL_EVT_QUEUE_HISTORY);
    evt_uint(&m, e->history.undo_count);
    evt_uint(&m, e->history.redo_count);
    emit(e, &m);
}

/* The album of a queue entry is the directory of its path. */
static int same_album(const sel_queue* q, uint32_t a, uint32_t b) {
    const char* pa = sel_queue_path(q, a);
    const char* pb = sel_queue_path(q, b);
    const char* sa = strrchr(pa, '/');
    const char* sb = strrchr(pb, '/');
    size_t la = sa ? (size_t)(sa - pa) : 0;
    size_t lb = sb ? (size_t)(sb - pb) : 0;
    return la == lb && memcmp(pa, pb, la) == 0;
}

/* First position of the album that holds position `idx`. */
static uint32_t album_first(const sel_queue* q, uint32_t idx) {
    while (idx > 0 && same_album(q, idx - 1u, idx)) {
        idx--;
    }
    return idx;
}

static int random_on(const sel_engine* e) {
    return strcmp(e->state.options[SEL_OPT_RANDOM], "on") == 0;
}

static int row_is_divider(const sel_queue* q, uint32_t idx) {
    return (q->entries[idx].flags & SEL_QUEUE_FLAG_DIVIDER) != 0;
}

/* First position at or after idx that is not a divider row. */
static uint32_t skip_dividers(const sel_queue* q, uint32_t idx) {
    while (idx < q->count && row_is_divider(q, idx)) {
        idx++;
    }
    return idx;
}

/* ---- random play order ------------------------------------------------ */

/* Starts a new round: nothing played, except the song that plays now. */
static void order_reset(sel_engine* e) {
    e->order_n = 0;
    e->order_done = 0;
    if (e->q_playing && e->order != NULL) {
        e->order[0] = e->q_playing;
        e->order_n = 1;
        e->order_done = 1;
    }
    e->order_fixed = 0;
    e->order_qver = 0xFFFFFFFFu; /* never equal to a queue version: rebuild on first use */
}

/* I906g: order_ensure runs on the pump and must not call the library per row. It reads skip flags from a cache (skc_*). A row the cache has
 * not seen is a candidate for now; flags_post looks the unseen rows up on the rd_flags read, flags_publish stores the verdicts on the pump
 * and, when a row turned out skip-flagged, marks the order stale so the next use rebuilds it without that row (I171). FLAG skip updates the
 * cache itself (wq_flag_done). The cache lives as long as the engine; a flag set by another process shows after a restart. */
static uint64_t skc_hash(const char* s) {
    uint64_t h = 1469598103934665603ull;

    for (; *s != '\0'; s++) {
        h = (h ^ (uint8_t)*s) * 1099511628211ull;
    }
    h &= ~(uint64_t)1;
    return h == 0 ? 2u : h;
}

/* The cache is keyed by the canonical song key (I211), the key FLAG writes under, so a queue path is mapped first. */
static uint64_t skc_hash_path(const char* path) {
    char key[SEL_DEFERRED_PATH_MAX];

    song_key(path, key, sizeof key);
    return skc_hash(key[0] != '\0' ? key : path);
}

/* -1 unseen, 0 not flagged, 1 skip-flagged. */
static int skc_get(const sel_engine* e, uint64_t h) {
    uint32_t i;

    if (e->skc_cap == 0) return -1;
    for (i = (uint32_t)h & (e->skc_cap - 1u); e->skc_tab[i] != 0; i = (i + 1u) & (e->skc_cap - 1u)) {
        if ((e->skc_tab[i] & ~(uint64_t)1) == h) return (int)(e->skc_tab[i] & 1u);
    }
    return -1;
}

static int skc_put(sel_engine* e, uint64_t h, int skipped, int overwrite) {
    uint32_t i;

    if ((e->skc_n + 1u) * 2u > e->skc_cap) {
        uint32_t ncap = e->skc_cap == 0 ? 64u : e->skc_cap * 2u, k;
        uint64_t* nt = (uint64_t*)calloc(ncap, sizeof *nt);

        if (nt == NULL) return 0;
        for (k = 0; k < e->skc_cap; k++) {
            if (e->skc_tab[k] != 0) {
                uint32_t j = (uint32_t)(e->skc_tab[k] & ~(uint64_t)1) & (ncap - 1u);

                while (nt[j] != 0) j = (j + 1u) & (ncap - 1u);
                nt[j] = e->skc_tab[k];
            }
        }
        free(e->skc_tab);
        e->skc_tab = nt;
        e->skc_cap = ncap;
    }
    for (i = (uint32_t)h & (e->skc_cap - 1u); e->skc_tab[i] != 0; i = (i + 1u) & (e->skc_cap - 1u)) {
        if ((e->skc_tab[i] & ~(uint64_t)1) == h) {
            if (overwrite) e->skc_tab[i] = h | (uint64_t)(skipped != 0);
            return 1;
        }
    }
    e->skc_tab[i] = h | (uint64_t)(skipped != 0);
    e->skc_n++;
    return 1;
}

static void flags_run(sel_engine* e) {
    const char* p = e->fl_buf;
    uint32_t i;

    for (i = 0; i < e->fl_n; i++) {
        e->fl_res[i] = (uint8_t)(sel_library_flag_skipped(e->lib, p) != 0);
        p += strlen(p) + 1u;
    }
}

/* Posts one read for every queue row the cache has not seen; no-op while a flags read runs (its publish scans again). */
static void flags_post(sel_engine* e) {
    const sel_queue* q = &e->queue;
    uint32_t i, n = 0, bytes = 0;
    char* w;

    if (e->lib == NULL || e->fl_failed || !lib_read_idle(&e->rd_flags)) return;
    for (i = 0; i < q->count; i++) {
        if (!row_is_divider(q, i) && skc_get(e, skc_hash_path(sel_queue_path(q, i))) < 0) {
            n++;
            bytes += (uint32_t)strlen(sel_queue_path(q, i)) + 1u;
        }
    }
    if (n == 0) return;
    e->fl_buf = (char*)malloc(bytes);
    e->fl_res = (uint8_t*)calloc(n, 1);
    if (e->fl_buf == NULL || e->fl_res == NULL) {
        free(e->fl_buf);
        free(e->fl_res);
        e->fl_buf = NULL;
        e->fl_res = NULL;
        e->fl_failed = 1;
        return;
    }
    w = e->fl_buf;
    for (i = 0; i < q->count; i++) {
        if (!row_is_divider(q, i) && skc_get(e, skc_hash_path(sel_queue_path(q, i))) < 0) {
            size_t len = strlen(sel_queue_path(q, i)) + 1u;

            memcpy(w, sel_queue_path(q, i), len);
            w += len;
        }
    }
    e->fl_n = n;
    e->fl_bytes = bytes;
    lib_read_post(e, &e->rd_flags, flags_run);
}

static void order_ensure(sel_engine* e);

static void flags_publish(sel_engine* e) {
    const char* p = e->fl_buf;
    uint32_t i;
    int found = 0;

    for (i = 0; i < e->fl_n; i++) {
        if (!skc_put(e, skc_hash_path(p), e->fl_res[i], 0)) e->fl_failed = 1;
        found |= e->fl_res[i];
        p += strlen(p) + 1u;
    }
    free(e->fl_buf);
    free(e->fl_res);
    e->fl_buf = NULL;
    e->fl_res = NULL;
    e->fl_n = 0;
    if (found) {
        e->order_qver = 0xFFFFFFFFu; /* a candidate turned out skip-flagged: rebuild without it now */
        order_ensure(e);
    }
    flags_post(e); /* rows added while the read ran */
}

/* Brings the order in line with the queue: played ids that are still queued
 * stay played; every other playable row is shuffled behind them. */
static void order_ensure(sel_engine* e) {
    const sel_queue* q = &e->queue;
    uint32_t i, k, kept = 0, start, pass;
    int unseen = 0, has_ctx = 0;
    if (e->order == NULL || e->order_qver == q->version) {
        return;
    }
    memset(e->order_seen, 0, q->count);
    for (i = 0; i < e->order_done; i++) {
        uint32_t at = sel_queue_index_of(q, e->order[i]);
        if (at != SEL_QUEUE_NONE) {
            e->order[kept++] = e->order[i];
            e->order_seen[at] = 1;
        }
    }
    e->order_done = kept;
    for (i = 0; i < q->count; i++) {
        has_ctx |= (q->entries[i].flags & SEL_QUEUE_FLAG_CONTEXT) != 0u;
    }
    /* D3: when a play context is queued, the hand-added songs come first in queue order (starting after the playing one), then the
     * context rows shuffled. Without a context the whole unplayed set is shuffled as before. */
    start = e->q_playing ? sel_queue_index_of(q, e->q_playing) : SEL_QUEUE_NONE;
    start = !has_ctx || start == SEL_QUEUE_NONE ? 0u : start + 1u; /* no context: plain queue order, so a seed gives the same permutation as before */
    e->order_fixed = 0;
    for (pass = 0; pass < (has_ctx ? 2u : 1u); pass++) {
        for (k = 0; k < q->count; k++) {
            i = (start + k) % q->count;
            if (!e->order_seen[i] && !row_is_divider(q, i) &&
                (!has_ctx || (pass == 0u) == ((q->entries[i].flags & SEL_QUEUE_FLAG_CONTEXT) == 0u))) {
                /* The one place the random candidate set is built: a skip-flagged song is never a candidate (I171). */
                int flag = e->lib != NULL ? skc_get(e, skc_hash_path(sel_queue_path(q, i))) : 0;

                if (flag > 0) {
                    if (pass == 0u) e->skip_excluded++;
                    continue;
                }
                unseen |= flag < 0;
                e->order[kept++] = q->entries[i].id;
            }
        }
        if (has_ctx && pass == 0u) e->order_fixed = kept - e->order_done;
    }
    e->order_n = kept;
    e->rng = sel_shuffle_ids(e->order + e->order_done + e->order_fixed, kept - e->order_done - e->order_fixed, e->rng);
    e->order_qver = q->version;
    if (unseen) flags_post(e);
}

/* Marks the entry at queue position idx as the one that plays now. */
static void order_mark(sel_engine* e, uint32_t idx) {
    uint32_t id = e->queue.entries[idx].id;
    uint32_t k;
    order_ensure(e);
    for (k = 0; k < e->order_n && e->order[k] != id; k++) {
    }
    if (k == e->order_n) {
        return;
    }
    if (k >= e->order_done) {
        uint32_t t = e->order[e->order_done];
        e->order[e->order_done] = id;
        e->order[k] = t;
        e->order_done++;
    } else {
        e->order_done = k + 1u;
    }
}

/* Position of the next unplayed entry in the order that the scope allows;
 * `from` is the playing position, SEL_QUEUE_NONE when nothing plays. */
static uint32_t order_next(sel_engine* e, uint32_t from) {
    uint32_t k;
    int album = from != SEL_QUEUE_NONE && strcmp(e->state.options[SEL_OPT_SCOPE], "album") == 0;
    order_ensure(e);
    for (k = e->order_done; k < e->order_n; k++) {
        uint32_t at = sel_queue_index_of(&e->queue, e->order[k]);
        if (at != SEL_QUEUE_NONE && (!album || same_album(&e->queue, from, at))) {
            return at;
        }
    }
    return SEL_QUEUE_NONE;
}

/* Position of the entry that played before the playing one in the order. */
static uint32_t order_prev(sel_engine* e) {
    uint32_t k;
    order_ensure(e);
    for (k = 0; k < e->order_n && e->order[k] != e->q_playing; k++) {
    }
    return (k > 0 && k < e->order_n) ? sel_queue_index_of(&e->queue, e->order[k - 1u]) : SEL_QUEUE_NONE;
}

/* Position NEXT and PLAY start from while nothing plays. */
static uint32_t start_index(sel_engine* e) {
    if (random_on(e)) {
        if (e->song_over) {
            order_reset(e);
        }
        return order_next(e, SEL_QUEUE_NONE);
    }
    return skip_dividers(&e->queue, e->q_hint);
}

/* Plays the entry at `idx` through the one song-change path. A stopped
 * transport starts; paused stays paused. 0: the entry could not start. */
static void radio_fill(sel_engine* e);

static int queue_start(sel_engine* e, uint32_t idx) {
    if (random_on(e)) {
        order_mark(e, idx);
    }
    e->q_playing = e->queue.entries[idx].id;
    e->q_hint = idx;
    if (!begin_song(e, SEL_BEGIN_OPEN, sel_queue_path(&e->queue, idx),
                    e->queue.entries[idx].subsong_plus1 ? e->queue.entries[idx].subsong_plus1 - 1u : SEL_SUBSONG_DEFAULT, 0)) {
        e->q_playing = 0;
        return 0;
    }
    radio_fill(e);
    if (e->state.play == SEL_STOPPED) {
        set_play(e, SEL_PLAYING);
    }
    return 1;
}

/* The queue ran out: the transport stops and the next NEXT or PLAY starts over. */
static void queue_finish(sel_engine* e) {
    e->q_playing = 0;
    e->q_hint = 0;
    e->song_over = 1;
    set_play(e, SEL_STOPPED);
}

static void cmd_PLAY(sel_engine* e, const sel_message* m) {
    (void)m;
    if (e->open_failed) {
        /* The PLAY of an OPEN+PLAY pair (desk_play_path) whose OPEN failed and reported its error: starting the queue
         * here would open a song nobody asked for, or the same failing one a second time (I695e). */
        e->open_failed = 0;
        return;
    }
    if (e->q_playing == 0 && e->queue.count > 0 && (e->cur == SEL_SLOT_NONE || e->song_over)) {
        uint32_t idx;
        if (!random_on(e) && e->q_hint >= e->queue.count) {
            e->q_hint = 0;
        }
        idx = start_index(e);
        if (idx < e->queue.count) {
            queue_start(e, idx);
        }
        return;
    }
    if (e->cur == SEL_SLOT_NONE && e->deferred) { /* I980b: the OPEN before this PLAY waits for its library read (I906g) or a free slot; the song is coming, so play it */
        if (e->state.play == SEL_STOPPED) {
            set_play(e, SEL_PLAYING);
        }
        return;
    }
    if (e->cur == SEL_SLOT_NONE) { /* I726: nothing is open and nothing is queued; Playing with no song is a lie (label "Playing", clock "--:--") */
        sel_engine_report_error(e, "no_song", "PLAY");
        return;
    }
    set_play(e, SEL_PLAYING);
}

/* D4: repeat all with a play context wraps to the row the context started at, not to the top of the queue (played rows of older
 * contexts and hand-added history are not replayed). No context start left in the queue: the first row, as before. */
static uint32_t repeat_wrap_start(const sel_engine* e) {
    uint32_t at = e->ctx_start_id ? sel_queue_index_of(&e->queue, e->ctx_start_id) : SEL_QUEUE_NONE;
    return at == SEL_QUEUE_NONE ? 0u : at;
}

/* Position that follows the playing one, honouring the scope option;
 * SEL_QUEUE_NONE when the queue (or the album under scope album) ends. */
static uint32_t queue_next_index(sel_engine* e) {
    uint32_t cur, next;
    if (e->q_playing == 0) {
        return SEL_QUEUE_NONE;
    }
    cur = sel_queue_index_of(&e->queue, e->q_playing);
    if (random_on(e)) {
        return order_next(e, cur);
    }
    next = skip_dividers(&e->queue, cur + 1u);
    if (next >= e->queue.count) {
        if (e->repeat != 2u || strcmp(e->state.options[SEL_OPT_SCOPE], "album") == 0) {
            return SEL_QUEUE_NONE;
        }
        next = skip_dividers(&e->queue, repeat_wrap_start(e));
        if (next >= e->queue.count || strcmp(e->state.options[SEL_OPT_STOP_AFTER_QUEUE], "on") == 0) {
            return SEL_QUEUE_NONE;
        }
        return next;
    }
    if (strcmp(e->state.options[SEL_OPT_SCOPE], "album") == 0 && !same_album(&e->queue, cur, next)) {
        return SEL_QUEUE_NONE;
    }
    return next;
}

/* Early prepare (plan M1.3 I95): drops the prepared next song. The audio thread returns
 * its slot; when it already switched to it the song simply plays on. */
static void cancel_next(sel_engine* e) {
    if (e->nx_slot == SEL_SLOT_NONE) {
        e->nx_id = 0;
        return;
    }
    if (e->audio_slot != e->nx_slot && e->slot[e->nx_slot].busy) {
        sel_message sw;
        memset(&sw, 0, sizeof sw);
        sw.kind = SEL_MSG_CMD;
        sw.id = SEL_RING_SWAP;
        sw.argc = 2;
        sw.args[0].type = SEL_ARG_UINT;
        sw.args[0].v.u = e->nx_slot;
        sw.args[1].type = SEL_ARG_UINT;
        sw.args[1].v.u = 2u;
        sel_spsc_push(&e->swap_q, &sw);
    }
    e->nx_slot = SEL_SLOT_NONE;
    e->nx_id = 0;
}

/* The audio thread switched to the prepared song: the old one ended, the new one opens. */
static void radio_fill(sel_engine* e);

static void commit_next(sel_engine* e) {
    sel_message ev;
    uint32_t idx = sel_queue_index_of(&e->queue, e->nx_id);
    sel_slot* sl = &e->slot[e->nx_slot];
    evt_init(&ev, SEL_EVT_SONG_ENDED);
    evt_str(&ev, k_end_reason_names[e->xf_reason < 5u ? e->xf_reason : (uint32_t)SEL_END_END]);
    emit(e, &ev);
    hist_end(e, 0);
    if (idx < e->queue.count) {
        hist_begin(e, sel_queue_path(&e->queue, idx));
    }
    if (random_on(e) && idx < e->queue.count) {
        order_mark(e, idx);
    }
    e->q_playing = e->nx_id;
    if (idx < e->queue.count) {
        e->q_hint = idx;
    }
    radio_fill(e);
    e->cur = e->nx_slot;
    e->nx_slot = SEL_SLOT_NONE;
    e->nx_id = 0;
    e->songs_opened++;
    e->song_over = 0;
    evt_init(&ev, SEL_EVT_SONG_OPENED);
    evt_tags(&ev, slot_meta(sl));
    emit(e, &ev);
    meta_fill_writeback(e, sl);
    emit_position(e, sl);
}

/* Prefetch (I168): while a song plays, the next queue entry, when remote, is fetched into the cache on the
 * library's prefetch thread (sel_library_prefetch, which reuses sel_library_fetch's cache code). One request
 * at a time; a change of the queue or of the next entry replaces or cancels the pending one. */
static int pref_is_on(const sel_engine* e, int id) {
    return strcmp(e->prefs.value[id], "on") == 0;
}

/* Smart downloads (I169, F34): once per (queue version, playing entry, prefs generation) the library plans the songs of
 * the smart playlist and the history that are not cached; its thread fetches them behind the prefetch. */
static void wq_smart_run(sel_library* lib, sel_wq_op* op) {
    (void)sel_library_smart(lib, op->s[0], op->u1, op->s[1]);
}

static void smart_sync(sel_engine* e, int allowed) {
    uint32_t key;

    if (!allowed || !pref_is_on(e, SEL_PREF_LIBRARY_SMART) || e->state.play != SEL_PLAYING) {
        if (e->sm_key != 0) {
            e->sm_key = 0;
            sel_library_prefetch_cancel(e->lib);
        }
        return;
    }
    if (e->cur == SEL_SLOT_NONE) {
        return; /* I990: Playing but the song is still being opened (I980b defers the OPEN): its foreground fetch comes first and preempts smart downloads */
    }
    key = (e->queue.version * 31u + e->q_playing) * 31u + e->prefs.generation + 1u;
    if (key != e->sm_key) {
        char rules[512];
        e->sm_key = key;
        sel_wq_op* op;
        sel_companion_rules(e->registry_count, e->registry_get, rules, sizeof rules);
        /* I906g: the plan searches the saved view and reads the most played keys, so it is a write-queue op (writer thread), not a UI-thread wait */
        op = wq_new(e, wq_smart_run, NULL, e->prefs.value[SEL_PREF_LIBRARY_SMART_VIEW], rules, NULL);
        if (op != NULL) {
            op->u1 = (uint32_t)strtoul(e->prefs.value[SEL_PREF_LIBRARY_SMART_TOP], NULL, 10);
            wq_submit(e);
        } else {
            e->sm_key = 0; /* queue full: plan again on the next sync */
        }
    }
}

/* I285m: the next queue entry's stream (YouTube: yt-dlp resolve plus first bytes) is opened once, PREWARM_LEAD_MS before the
 * current song ends (at once when the end is unknown), and its parked helper is stopped when the next entry changes (skip,
 * queue edit). The lead stays under the 150 s park limit in stream_open.c, so the parked stream is still fresh at the switch.
 * shortcut: a pause longer than 150 s lets the parked stream age out and it is not reopened (cold start); reopen on resume if that matters. */
#define PREWARM_LEAD_MS 90000u
static void pw_sync(sel_engine* e, uint32_t next) {
    const char* want;
    uint32_t end;
    /* e->deferred: an OPEN waits a pump (I906g library read, I1415 Starting) with q_playing already on the new entry, so `next`
     * is the entry after it; syncing now would stop the parked stream that very OPEN is about to adopt. */
    if (e->state.play != SEL_PLAYING || e->cur == SEL_SLOT_NONE || e->deferred) {
        return; /* paused, stopped or opening: leave the parked stream for the OPEN that adopts it */
    }
    want = next < e->queue.count ? sel_queue_path(&e->queue, next) : NULL;
    if (e->pw_key[0] != '\0' && (want == NULL || strcmp(e->pw_key, want) != 0)) {
        snprintf(e->pw_cancel, sizeof e->pw_cancel, "%s", e->pw_key); /* I1549b: on rd_pw */
        if (strcmp(e->pw_want, e->pw_key) == 0) e->pw_want[0] = '\0';
        pw_post(e);
        e->pw_key[0] = '\0';
    }
    if (want == NULL || e->pw_key[0] != '\0') {
        return;
    }
    end = e->state.song.duration_ms;
    if (e->max_song_ms != 0u && (end == 0u || e->max_song_ms < end)) end = e->max_song_ms;
    if (end != 0u && e->state.song.position_ms + PREWARM_LEAD_MS < end) {
        return;
    }
    stream_prewarm(e, want); /* a non-stream key is a no-op there; pw_key still records it so the call is made once */
    snprintf(e->pw_key, sizeof e->pw_key, "%s", want);
}

static void prefetch_sync(sel_engine* e) {
    uint32_t next = SEL_QUEUE_NONE;
    int allowed;
    if (e->lib == NULL) {
        return;
    }
    /* library.prefetch=off or library.metered=on: no background transfer at all (I169) */
    allowed = pref_is_on(e, SEL_PREF_LIBRARY_PREFETCH) && !pref_is_on(e, SEL_PREF_LIBRARY_METERED);
    smart_sync(e, allowed);
    if (!allowed) {
        if (e->pf_id != 0) {
            e->pf_id = 0;
            sel_library_prefetch_cancel(e->lib);
        }
        return;
    }
    if (e->state.play == SEL_PLAYING && e->cur != SEL_SLOT_NONE && e->q_playing != 0 && e->repeat != 1u) {
        next = queue_next_index(e);
    }
    pw_sync(e, next);
    if (next < e->queue.count && sel_cache_is_remote(sel_queue_path(&e->queue, next))) {
        if (e->pf_id != e->queue.entries[next].id || e->pf_qver != e->queue.version) {
            char rules[512];
            sel_companion_rules(e->registry_count, e->registry_get, rules, sizeof rules);
            e->pf_id = e->queue.entries[next].id;
            e->pf_qver = e->queue.version;
            sel_library_prefetch(e->lib, sel_queue_path(&e->queue, next), rules);
        }
    } else if (e->pf_id != 0) {
        e->pf_id = 0;
        sel_library_prefetch_cancel(e->lib);
    }
}

/* Prepares the next queue entry into the idle slot shortly before the current song ends
 * (end of the fade, or of max_song_ms), so the switch is gapless or crossfaded. A song
 * with no known end is prepared at once: no duration is used (plan Q20). */
static void prepare_next(sel_engine* e) {
    const sel_slot* sl;
    uint32_t next, idx;
    if (e->nx_slot != SEL_SLOT_NONE) {
        if (e->queue.version != e->nx_qver || e->state.play == SEL_STOPPED || e->repeat == 1u || e->q_playing == 0 ||
            strcmp(e->state.options[SEL_OPT_STOP_AFTER_CURRENT], "on") == 0) {
            cancel_next(e);
        }
        return;
    }
    if (e->state.play != SEL_PLAYING || e->cur == SEL_SLOT_NONE || e->q_playing == 0 || e->repeat == 1u ||
        e->audio_slot != e->cur || strcmp(e->state.options[SEL_OPT_STOP_AFTER_CURRENT], "on") == 0) {
        return;
    }
    sl = &e->slot[e->cur];
    /* A HW-kind song owns the hardware on its own clock (I219a): starting any next song early would take the
     * hardware from it or reopen the output under it, so its successor starts only after it ended. */
    if (sl->ended || e->deferred || sl->hw) {
        return;
    }
    {
        uint64_t lead = (uint64_t)(e->crossfade_ms + 2000u) * e->rate / 1000u;
        uint64_t remain = ~(uint64_t)0;
        if (sl->pol.fade_on) {
            remain = sl->pol.fade_total - sl->pol.fade_pos;
        } else if (e->max_song_ms != 0u) {
            uint64_t end = (uint64_t)e->max_song_ms * e->rate / 1000u + (uint64_t)e->fade_ms * e->rate / 1000u;
            remain = end > sl->song_frames ? end - sl->song_frames : 0u;
        }
        if (remain == ~(uint64_t)0 || remain > lead) { /* end unknown (no duration is used, Q20): no early prepare */
            return;
        }
    }
    next = queue_next_index(e);
    if (next >= e->queue.count || !find_free_slot(e, &idx)) {
        return;
    }
    if (e->nx_id == e->queue.entries[next].id && e->nx_qver == e->queue.version) {
        return; /* this attempt failed already */
    }
    if (!play_meta_ready(e, sel_queue_path(&e->queue, next), 0)) return; /* I906g: asked again on the next pump */
    e->nx_id = e->queue.entries[next].id;
    e->nx_qver = e->queue.version;
    if (prepare_slot(e, idx, sel_queue_path(&e->queue, next),
                     e->queue.entries[next].subsong_plus1 ? e->queue.entries[next].subsong_plus1 - 1u : SEL_SUBSONG_DEFAULT, 0,
                     sel_queue_path(&e->queue, next), 1u)) {
        e->nx_slot = idx;
    }
    play_meta_drop(e, sel_queue_path(&e->queue, next));
}

static void cmd_NEXT(sel_engine* e, const sel_message* m) {
    uint32_t idx = e->q_playing ? queue_next_index(e) : start_index(e);
    (void)m;
    if (idx >= e->queue.count) {
        queue_finish(e);
        return;
    }
    queue_start(e, idx);
}

static void cmd_NEXT_ALBUM(sel_engine* e, const sel_message* m) {
    uint32_t cur = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) : e->q_hint;
    uint32_t idx = cur;
    (void)m;
    if (cur >= e->queue.count) {
        queue_finish(e);
        return;
    }
    while (idx < e->queue.count && same_album(&e->queue, cur, idx)) {
        idx++;
    }
    if (idx >= e->queue.count) {
        queue_finish(e);
        return;
    }
    queue_start(e, idx);
}

/* Plays the first song of the album before the current one; in the first
 * album it plays that album's first song. */
static void cmd_PREV_ALBUM(sel_engine* e, const sel_message* m) {
    uint32_t cur = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) : e->q_hint;
    uint32_t first;
    (void)m;
    if (cur >= e->queue.count) {
        sel_engine_report_error(e, "no_song", "PREV_ALBUM");
        return;
    }
    first = album_first(&e->queue, cur);
    if (first > 0) {
        first = album_first(&e->queue, first - 1u);
    }
    queue_start(e, first);
}

static void cmd_SCOPE(sel_engine* e, const sel_message* m) {
    const char* v = m->args[0].v.s;
    if (strcmp(v, "library") != 0 && strcmp(v, "album") != 0 && strcmp(v, "playlist") != 0) {
        sel_engine_report_error(e, "range", "SCOPE");
        return;
    }
    set_option(e, SEL_OPT_SCOPE, v);
}

static void cmd_PREV(sel_engine* e, const sel_message* m) {
    const sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    uint32_t idx = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) : 0;
    (void)m;
    if (cur == NULL || cur->rp_state == NULL) {
        sel_engine_report_error(e, "no_song", "PREV");
        return;
    }
    uint32_t prev = SEL_QUEUE_NONE;
    if (random_on(e)) {
        prev = order_prev(e);
    } else {
        while (idx > 0 && prev == SEL_QUEUE_NONE) {
            idx--;
            if (!row_is_divider(&e->queue, idx)) {
                prev = idx;
            }
        }
    }
    if (prev == SEL_QUEUE_NONE || (uint64_t)cur->song_frames * 1000u / e->rate >= SEL_PREV_RESTART_MS) {
        reopen_current(e, SEL_BEGIN_RESTART, SEL_SUBSONG_DEFAULT, 0, "PREV");
        return;
    }
    queue_start(e, prev);
}

/* I1373-2: the play queue starts small and grows (doubling) when full; every pool sized by it (history, play order, playlist
 * scratch) grows first, so they are never smaller than the queue. A queue_capacity / queue_text_bytes in the config is a hard cap. */
static int grow_buf(const sel_host* host, void** p, size_t old, size_t want) {
    void* n = host->mem_alloc(host, want, SEL_MEM_FAST);
    if (n == NULL) return 0;
    memcpy(n, *p, old);
    host->mem_free(host, *p);
    *p = n;
    return 1;
}

/* Grow the playlist scratch to at least entries / bytes. Contents are per call, so a grown
 * buffer is not copied; the old one is freed only after the new one exists. */
static int pl_scratch_reserve(sel_engine* e, size_t entries, size_t bytes) {
    if (entries > e->pl_entries_cap) {
        sel_pl_entry* n = e->host->mem_alloc(e->host, entries * sizeof *n, SEL_MEM_FAST);
        if (n == NULL) return 0;
        e->host->mem_free(e->host, e->pl_entries);
        e->pl_entries = n;
        e->pl_entries_cap = entries;
    }
    if (bytes + 16u > e->pl_text_cap) {
        char* n = e->host->mem_alloc(e->host, bytes + 16u, SEL_MEM_FAST);
        if (n == NULL) return 0;
        e->host->mem_free(e->host, e->pl_text);
        e->pl_text = n;
        e->pl_text_cap = bytes + 16u;
    }
    if (bytes + 16u > e->pl_file_cap) {
        char* n = e->host->mem_alloc(e->host, bytes + 16u, SEL_MEM_FAST);
        if (n == NULL) return 0;
        e->host->mem_free(e->host, e->pl_file);
        e->pl_file = n;
        e->pl_file_cap = bytes + 16u;
    }
    return 1;
}

static int queue_reserve(sel_engine* e, uint32_t add, uint32_t add_text) {
    sel_queue* q = &e->queue;
    uint32_t cap = q->capacity, tb = q->text_bytes, old_cap = q->capacity;
    uint32_t need_e = q->count + add, need_t = q->text_used + add_text;
    if (e->queue_fixed || (need_e <= cap && need_t <= tb)) return 1;
    while (cap < need_e) cap = cap > 0x7FFFFFFFu / 2u ? need_e : cap * 2u;
    while (tb < need_t) tb = tb > 0x7FFFFFFFu / 2u ? need_t : tb * 2u;
    if (!grow_buf(e->host, (void**)&e->order, (size_t)old_cap * sizeof *e->order, (size_t)cap * sizeof *e->order) ||
        !grow_buf(e->host, (void**)&e->order_seen, old_cap, cap) ||
        !pl_scratch_reserve(e, cap, tb) ||
        !sel_history_grow(&e->history, e->host, cap, tb) || !sel_queue_grow(q, e->host, cap, tb)) {
        return 0; /* whatever grew stays: every pool is still at least as big as the queue */
    }
    return 1;
}

/* sel_queue_insert into the engine's play queue, growing it first; other queues (the query view) have fixed pools. */
static int engine_queue_insert(sel_engine* e, sel_queue* q, uint32_t at, const char* path, uint32_t* id) {
    if (q == &e->queue && !queue_reserve(e, 1u, (uint32_t)strlen(path) + 1u)) return 0;
    return sel_queue_insert(q, at, path, id);
}

static void queue_insert(sel_engine* e, uint32_t at, const char* path, const char* who) {
    uint32_t id;
    char url_key[SEL_DEFERRED_PATH_MAX];
    path = stream_key_of_url(path, url_key, sizeof url_key); /* a queued youtu.be link plays as youtube:<id>, as OPEN does */
    /* I1389: a playlist row expands to its songs on the worker; the activating callers start the first one, the adders do not.
     * shortcut: the songs are appended at the end, not at `at`; upgrade when a play-next of a HippoPlayer row must keep its place. */
    if (playlist_key_play(e, path, who, strcmp(who, "VIEW_ACTIVATE") == 0 || strcmp(who, "PLAY_QUERY") == 0)) return;
    if (expand_hit(e, path, strcmp(who, "VIEW_ACTIVATE") == 0 || strcmp(who, "PLAY_QUERY") == 0)) return; /* I285k step 2 */
    sel_history_record(&e->history, &e->queue);
    if (!engine_queue_insert(e, &e->queue, at, path, &id)) {
        sel_history_forget(&e->history);
        sel_engine_report_error(e, "queue_full", who);
        return;
    }
    search_pin(e, path, 1);
    emit_queue_changed(e);
}

/* I994: where a hand-added song goes: after the playing entry's hand-added block, before the play context's rows. */
static uint32_t queue_handadd_end(const sel_engine* e) {
    uint32_t i = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) + 1u : e->q_hint;
    for (; i < e->queue.count; i++) {
        if ((e->queue.entries[i].flags & SEL_QUEUE_FLAG_CONTEXT) != 0u) return i;
    }
    return e->queue.count;
}

static void cmd_QUEUE_ADD(sel_engine* e, const sel_message* m) {
    queue_insert(e, queue_handadd_end(e), m->args[0].v.s, "QUEUE_ADD");
}

/* ---- playlist files --------------------------------------------------- */

/* A key is resolved against the playlist's directory unless it is already
 * absolute: a URL (scheme://), a Unix path, or an Amiga volume path (Work:x).
 * The result is false when it does not fit. */
static int playlist_resolve(char* out, size_t cap, const char* plpath, const char* key) {
    size_t dirlen = 0, i, klen = strlen(key);
    int absolute = key[0] == '/' || strstr(key, "://") != NULL;
    for (i = 0; key[i] != '\0' && key[i] != '/' && !absolute; i++) {
        if (key[i] == ':') {
            absolute = 1;
        }
    }
    if (!absolute) {
        for (i = 0; plpath[i] != '\0'; i++) {
            if (plpath[i] == '/' || plpath[i] == ':') {
                dirlen = i + 1u;
            }
        }
    }
    if (dirlen + klen + 1u > cap) {
        return 0;
    }
    memcpy(out, plpath, dirlen);
    memcpy(out + dirlen, key, klen + 1u);
    return 1;
}

static void playlist_warn(void* ctx, const char* msg) {
    emit_log((sel_engine*)ctx, "playlist", msg);
}

/* Reads and parses the playlist file at `path` into `pl` (backed by the engine's playlist buffers); reports the error
 * against `cmd` and returns 0 when it cannot be opened, does not fit the buffer, or does not parse. */
static int playlist_file_parse(sel_engine* e, const char* path, sel_playlist* pl, const char* cmd) {
    FILE* f = fopen(path, "rb");
    long size;
    size_t n, i, lines = 1;
    int rc;
    if (f == NULL) {
        sel_engine_report_error(e, "open_failed", cmd);
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        sel_engine_report_error(e, "open_failed", cmd);
        return 0;
    }
    /* size the scratch from the file: the file itself, its text (never longer) and one entry per line */
    if (!pl_scratch_reserve(e, 0, (size_t)size)) {
        fclose(f);
        sel_engine_report_error(e, "queue_full", cmd);
        return 0;
    }
    n = fread(e->pl_file, 1, (size_t)size, f);
    fclose(f);
    for (i = 0; i < n; i++) {
        if (e->pl_file[i] == '\n') lines++;
    }
    if (!pl_scratch_reserve(e, lines, (size_t)size)) {
        sel_engine_report_error(e, "queue_full", cmd);
        return 0;
    }
    sel_playlist_init(pl, e->pl_entries, e->pl_entries_cap, e->pl_text, e->pl_text_cap);
    rc = sel_playlist_read(sel_playlist_format_from_name(path), e->pl_file, n, pl, playlist_warn, e);
    if (rc != SEL_PL_OK) {
        sel_engine_report_error(e, rc == SEL_PL_RANGE ? "queue_full" : "bad_format", cmd);
        return 0;
    }
    return 1;
}

static void cmd_PLAYLIST_LOAD(sel_engine* e, const sel_message* m) {
    const char* path = m->args[0].v.s;
    int replace = 0;
    sel_playlist pl;
    uint32_t i;
    char full[SEL_DEFERRED_PATH_MAX];

    if (m->argc > 1) {
        if (strcmp(m->args[1].v.s, "replace") == 0) {
            replace = 1;
        } else if (strcmp(m->args[1].v.s, "append") != 0) {
            sel_engine_report_error(e, "range", "PLAYLIST_LOAD");
            return;
        }
    }
    if (!playlist_file_parse(e, path, &pl, "PLAYLIST_LOAD")) {
        return;
    }
    sel_history_record(&e->history, &e->queue);
    if (replace) {
        sel_history_bury(&e->history, &e->queue, SEL_QUEUE_NONE);
        sel_queue_clear(&e->queue);
        e->q_playing = 0;
        e->q_hint = 0;
    }
    for (i = 0; i < pl.count; i++) {
        const sel_pl_entry* pe = &pl.entries[i];
        const char* key = sel_playlist_str(&pl, pe->key);
        const char* shown = pe->kind == SEL_PL_DIVIDER ? sel_playlist_str(&pl, pe->name) : full;
        uint32_t id, at;
        if (pe->kind != SEL_PL_DIVIDER && !playlist_resolve(full, sizeof full, path, key)) {
            sel_engine_report_error(e, "range", "PLAYLIST_LOAD");
            break;
        }
        if (!engine_queue_insert(e, &e->queue, e->queue.count, shown, &id)) {
            sel_engine_report_error(e, "queue_full", "PLAYLIST_LOAD");
            break;
        }
        at = sel_queue_index_of(&e->queue, id);
        e->queue.entries[at].subsong_plus1 = pe->subsong;
        e->queue.entries[at].flags = pe->kind == SEL_PL_DIVIDER ? SEL_QUEUE_FLAG_DIVIDER
                                     : pe->kind == SEL_PL_STEALTH ? SEL_QUEUE_FLAG_HIDDEN
                                                                  : 0u;
    }
    emit_queue_changed(e);
}

static int playlist_sink(void* ctx, const char* bytes, uint32_t len) {
    return fwrite(bytes, 1, len, (FILE*)ctx) == len;
}

static void cmd_PLAYLIST_SAVE(sel_engine* e, const sel_message* m) {
    const char* path = m->args[0].v.s;
    sel_playlist pl;
    sel_pl_format fmt = sel_playlist_format_from_name(path);
    uint32_t i;
    FILE* f;
    int rc;

    if (fmt == SEL_PL_AUTO) {
        sel_engine_report_error(e, "bad_format", "PLAYLIST_SAVE");
        return;
    }
    sel_playlist_init(&pl, e->pl_entries, e->queue.capacity, e->pl_text, e->queue.text_bytes + 16u);
    for (i = 0; i < e->queue.count; i++) {
        const sel_queue_entry* en = &e->queue.entries[i];
        const char* text = sel_queue_path(&e->queue, i);
        size_t len = strlen(text);
        int divider = (en->flags & SEL_QUEUE_FLAG_DIVIDER) != 0;
        sel_pl_kind kind = divider ? SEL_PL_DIVIDER : (en->flags & SEL_QUEUE_FLAG_HIDDEN) ? SEL_PL_STEALTH : SEL_PL_SONG;
        uint8_t sub = en->subsong_plus1 > 255u ? 255u : (uint8_t)en->subsong_plus1;
        if (sel_playlist_add(&pl, kind, divider ? NULL : text, divider ? 0 : len, divider ? text : NULL, divider ? len : 0, sub,
                             0) != 0) {
            sel_engine_report_error(e, "queue_full", "PLAYLIST_SAVE");
            return;
        }
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        sel_engine_report_error(e, "open_failed", "PLAYLIST_SAVE");
        return;
    }
    rc = sel_playlist_write(fmt, &pl, playlist_sink, f, playlist_warn, e);
    if (fclose(f) != 0 && rc == SEL_PL_OK) {
        rc = SEL_PL_SINK;
    }
    if (rc != SEL_PL_OK) {
        sel_engine_report_error(e, "open_failed", "PLAYLIST_SAVE");
    }
}

/* PLAYLIST_PUBLISH <title> <author> <genre> <filename> (I164): exports the queue as a Hippo `.prg` into the
 * playlist scratch buffer, refuses more than SEL_HIPPO_PUBLISH_MAX bytes (ERROR too_large, no request), POSTs it
 * and reports the parsed reply as LOG lines `publish posts=N id=..` and `publish_url <filename> <url>`. */
typedef struct pl_mem {
    char* buf;
    size_t cap, len;
    int over;
} pl_mem;

static int playlist_mem_sink(void* ctx, const char* bytes, uint32_t len) {
    pl_mem* m = (pl_mem*)ctx;
    if (len > m->cap - m->len) {
        m->over = 1;
        return 0;
    }
    memcpy(m->buf + m->len, bytes, len);
    m->len += len;
    return 1;
}

static void cmd_PLAYLIST_PUBLISH(sel_engine* e, const sel_message* m) {
    sel_playlist pl;
    pl_mem out;
    sel_hippo_publish_reply rep;
    char detail[SEL_LOG_LINE_MAX];
    uint32_t i;
    int rc;

    sel_playlist_init(&pl, e->pl_entries, e->queue.capacity, e->pl_text, e->queue.text_bytes + 16u);
    for (i = 0; i < e->queue.count; i++) {
        const sel_queue_entry* en = &e->queue.entries[i];
        const char* text = sel_queue_path(&e->queue, i);
        size_t len = strlen(text);
        int divider = (en->flags & SEL_QUEUE_FLAG_DIVIDER) != 0;
        sel_pl_kind kind = divider ? SEL_PL_DIVIDER : (en->flags & SEL_QUEUE_FLAG_HIDDEN) ? SEL_PL_STEALTH : SEL_PL_SONG;
        uint8_t sub = en->subsong_plus1 > 255u ? 255u : (uint8_t)en->subsong_plus1;
        if (sel_playlist_add(&pl, kind, divider ? NULL : text, divider ? 0 : len, divider ? text : NULL, divider ? len : 0, sub,
                             0) != 0) {
            sel_engine_report_error(e, "queue_full", "PLAYLIST_PUBLISH");
            return;
        }
    }
    out.buf = e->pl_file;
    out.cap = (size_t)e->queue.text_bytes + 16u;
    out.len = 0;
    out.over = 0;
    rc = sel_playlist_write(SEL_PL_HIPPO, &pl, playlist_mem_sink, &out, playlist_warn, e);
    if (out.over) {
        sel_engine_report_error(e, "too_large", "PLAYLIST_PUBLISH"); /* does not fit the export buffer either */
        return;
    }
    if (rc != SEL_PL_OK) {
        sel_engine_report_error(e, "bad_format", "PLAYLIST_PUBLISH");
        return;
    }
    rc = sel_hippo_publish(out.buf, out.len, m->args[0].v.s, m->args[1].v.s, m->args[2].v.s, m->args[3].v.s, &rep);
    switch (rc) {
    case SEL_HIPPO_PUB_OK:
        snprintf(detail, sizeof detail, "posts=%u id=%s", sel_hippo_publish_posts(), rep.id);
        emit_log(e, "publish", detail);
        if (snprintf(detail, sizeof detail, "%s %s", rep.filename, rep.url) >= (int)sizeof detail) detail[sizeof detail - 2u] = '~'; /* log line: mark a cut url */
        emit_log(e, "publish_url", detail);
        break;
    case SEL_HIPPO_PUB_TOO_LARGE:
        sel_engine_report_error(e, "too_large", "PLAYLIST_PUBLISH");
        break;
    case SEL_HIPPO_PUB_ARGS:
        sel_engine_report_error(e, "range", "PLAYLIST_PUBLISH");
        break;
    case SEL_HIPPO_PUB_NET:
        sel_engine_report_error(e, "net_failed", "PLAYLIST_PUBLISH");
        break;
    case SEL_HIPPO_PUB_STATUS:
        sel_engine_report_error(e, "publish_rejected", "PLAYLIST_PUBLISH");
        break;
    default:
        sel_engine_report_error(e, "bad_reply", "PLAYLIST_PUBLISH");
        break;
    }
}

/* SAMPLE_LIST / SAMPLE_EXPORT (I98): the replayer's optional RP_SAMPLE_GET hook
 * supplies the sample table; the writers live in src/library/export. The hook
 * runs on the command thread. */
static const sel_slot* sample_slot(sel_engine* e, const char* verb) {
    const sel_slot* sl = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    if (sl == NULL || sl->rp_state == NULL || sl->rp_sample_get == NULL) {
        sel_engine_report_error(e, "unsupported", verb);
        return NULL;
    }
    return sl;
}

static void cmd_SAMPLE_LIST(sel_engine* e, const sel_message* m) {
    const sel_slot* sl = sample_slot(e, "SAMPLE_LIST");
    sel_rp_sample smp;
    uint32_t n = 1, count = 1;
    (void)m;
    if (sl == NULL) {
        return;
    }
    while (n <= count) {
        memset(&smp, 0, sizeof smp);
        if (sl->rp_sample_get(sl->rp_state, n, &smp) && smp.name != NULL) {
            sel_message ev;
            evt_init(&ev, SEL_EVT_SAMPLE);
            evt_uint(&ev, n);
            evt_uint(&ev, smp.length);
            evt_uint(&ev, smp.loop_start);
            evt_uint(&ev, smp.loop_length);
            evt_uint(&ev, smp.rate);
            evt_str(&ev, smp.name);
            emit(e, &ev);
        }
        count = smp.count;
        n++;
    }
}

/* SAMPLE_PLAY n (DUI-P4-12): audition sample slot n once. The command only validates the slot and hands it to the audio
 * thread (sample_mix), which mixes the sample over the song. */
static void cmd_SAMPLE_PLAY(sel_engine* e, const sel_message* m) {
    const sel_slot* sl = sample_slot(e, "SAMPLE_PLAY");
    sel_rp_sample smp;
    if (sl == NULL) {
        return;
    }
    memset(&smp, 0, sizeof smp);
    if (!sl->rp_sample_get(sl->rp_state, m->args[0].v.u, &smp) || smp.data == NULL || smp.length == 0u) {
        sel_engine_report_error(e, "range", "SAMPLE_PLAY");
        return;
    }
    e->smp_want = m->args[0].v.u;
    e->smp_gen++;
    e->sample_plays++;
}

int sel_engine_sample_get(const sel_engine* e, uint32_t n, sel_rp_sample* out) {
    const sel_slot* sl = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    memset(out, 0, sizeof *out);
    if (sl == NULL || sl->rp_state == NULL || sl->rp_sample_get == NULL) {
        return 0;
    }
    return sl->rp_sample_get(sl->rp_state, n, out);
}

static int sample_sink(void* ctx, const void* bytes, uint32_t len) {
    return fwrite(bytes, 1, len, (FILE*)ctx) == len;
}

static int path_has_ext(const char* path, const char* ext) {
    size_t a = strlen(path), b = strlen(ext);
    size_t i;
    if (a < b) {
        return 0;
    }
    for (i = 0; i < b; i++) {
        char c = path[a - b + i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c + 32);
        }
        if (c != ext[i]) {
            return 0;
        }
    }
    return 1;
}

static void cmd_SAMPLE_EXPORT(sel_engine* e, const sel_message* m) {
    const sel_slot* sl = sample_slot(e, "SAMPLE_EXPORT");
    const char* path = m->args[1].v.s;
    sel_rp_sample smp;
    int svx = path_has_ext(path, ".8svx");
    FILE* f;
    int ok;
    if (sl == NULL) {
        return;
    }
    memset(&smp, 0, sizeof smp);
    if ((!svx && !path_has_ext(path, ".wav")) || !sl->rp_sample_get(sl->rp_state, m->args[0].v.u, &smp)) {
        sel_engine_report_error(e, "range", "SAMPLE_EXPORT");
        return;
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        sel_engine_report_error(e, "open_failed", "SAMPLE_EXPORT");
        return;
    }
    ok = svx ? sel_export_svx(&smp, sample_sink, f) : sel_export_wav(&smp, sample_sink, f);
    if (fclose(f) != 0) {
        ok = 0;
    }
    if (!ok) {
        sel_engine_report_error(e, "open_failed", "SAMPLE_EXPORT");
    }
}

static void cmd_QUEUE_PLAY_NEXT(sel_engine* e, const sel_message* m) {
    uint32_t at = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) + 1u : e->q_hint;
    queue_insert(e, at, m->args[0].v.s, "QUEUE_PLAY_NEXT");
}

/* Takes one entry out of the queue (no history snapshot, no event: the caller owns both). Returns its former position or
 * SEL_QUEUE_NONE. The playing song keeps playing; the entry now at its position is next. */
static uint32_t queue_take(sel_engine* e, uint32_t id) {
    uint32_t at = sel_queue_index_of(&e->queue, id);
    if (at == SEL_QUEUE_NONE) return SEL_QUEUE_NONE;
    sel_history_bury(&e->history, &e->queue, at);
    sel_queue_remove(&e->queue, id);
    if (id == e->q_playing) {
        e->q_playing = 0;
        e->q_hint = at;
    } else if (e->q_playing == 0 && at < e->q_hint) {
        e->q_hint--;
    }
    return at;
}

static void cmd_QUEUE_REMOVE(sel_engine* e, const sel_message* m) {
    uint32_t id = m->args[0].v.u;
    if (sel_queue_index_of(&e->queue, id) == SEL_QUEUE_NONE) {
        sel_engine_report_error(e, "range", "QUEUE_REMOVE");
        return;
    }
    sel_history_record(&e->history, &e->queue);
    queue_take(e, id);
    emit_queue_changed(e);
}

static void cmd_QUEUE_CLEAR(sel_engine* e, const sel_message* m) {
    (void)m;
    sel_history_record(&e->history, &e->queue);
    sel_history_bury(&e->history, &e->queue, SEL_QUEUE_NONE);
    sel_queue_clear(&e->queue);
    e->q_playing = 0;
    e->q_hint = 0;
    e->ctx_name[0] = '\0';
    e->ctx_start_id = 0;
    emit_queue_changed(e);
}

/* The playing entry may be gone after a rewrite of the order: the song keeps
 * playing and the hint points at the position it had. */
static void queue_after_rewrite(sel_engine* e, uint32_t old_index) {
    if (e->q_playing && sel_queue_index_of(&e->queue, e->q_playing) == SEL_QUEUE_NONE) {
        e->q_playing = 0;
        e->q_hint = old_index;
    }
    if (e->q_hint > e->queue.count) {
        e->q_hint = e->queue.count;
    }
}

static void cmd_QUEUE_MOVE(sel_engine* e, const sel_message* m) {
    sel_history_record(&e->history, &e->queue);
    if (!sel_queue_move(&e->queue, m->args[0].v.u, m->args[1].v.u)) {
        sel_history_forget(&e->history);
        sel_engine_report_error(e, "range", "QUEUE_MOVE");
        return;
    }
    {
        /* I994: a row moved into the hand-added block stops being context, one moved into the context block becomes it. Rows at or
         * before the playing entry are history and keep their flag. */
        uint32_t at = sel_queue_index_of(&e->queue, m->args[0].v.u);
        uint32_t playing = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) : SEL_QUEUE_NONE;
        if (at != SEL_QUEUE_NONE && (playing == SEL_QUEUE_NONE || at > playing)) {
            const sel_queue_entry* nb = at + 1u < e->queue.count ? &e->queue.entries[at + 1u] : NULL;
            int ctx = nb != NULL ? (nb->flags & SEL_QUEUE_FLAG_CONTEXT) != 0u
                                 : at > 0u && (e->queue.entries[at - 1u].flags & SEL_QUEUE_FLAG_CONTEXT) != 0u;
            if (ctx) e->queue.entries[at].flags |= SEL_QUEUE_FLAG_CONTEXT;
            else e->queue.entries[at].flags &= ~SEL_QUEUE_FLAG_CONTEXT;
        }
    }
    emit_queue_changed(e);
}

static void cmd_QUEUE_SWAP(sel_engine* e, const sel_message* m) {
    sel_history_record(&e->history, &e->queue);
    if (!sel_queue_swap(&e->queue, m->args[0].v.u, m->args[1].v.u)) {
        sel_history_forget(&e->history);
        sel_engine_report_error(e, "range", "QUEUE_SWAP");
        return;
    }
    emit_queue_changed(e);
}

/* Shuffles the rows after the playing one (all rows when nothing plays). */
static void queue_shuffle_rows(sel_engine* e, uint32_t seed) {
    uint32_t first = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) + 1u : 0;
    sel_history_record(&e->history, &e->queue);
    e->rng = sel_queue_shuffle(&e->queue, first, seed);
    emit_queue_changed(e);
}

static void cmd_QUEUE_SHUFFLE(sel_engine* e, const sel_message* m) {
    uint32_t seed = 0;
    const char* p = m->argc ? m->args[0].v.s : NULL;
    if (p != NULL) {
        for (; *p >= '0' && *p <= '9'; p++) {
            seed = seed * 10u + (uint32_t)(*p - '0');
        }
        if (p == m->args[0].v.s || *p != '\0') {
            sel_engine_report_error(e, "range", "QUEUE_SHUFFLE");
            return;
        }
    } else {
        seed = e->host->clock_ms(e->host) ^ e->rng;
    }
    queue_shuffle_rows(e, seed);
}

static void cmd_RESHUFFLE(sel_engine* e, const sel_message* m) {
    (void)m;
    if (random_on(e)) {
        /* rows stay; the unplayed part of the play order is permuted again */
        order_ensure(e);
        uint32_t fixed = e->order_fixed < e->order_n - e->order_done ? e->order_fixed : e->order_n - e->order_done;
        e->rng = sel_shuffle_ids(e->order + e->order_done + fixed, e->order_n - e->order_done - fixed,
                                 sel_xorshift32(sel_shuffle_seed(e->rng)));
        return;
    }
    queue_shuffle_rows(e, sel_xorshift32(sel_shuffle_seed(e->rng)));
}

static void cmd_SHUFFLE(sel_engine* e, const sel_message* m) {
    const char* v = m->argc ? m->args[0].v.s : "on";
    if (strcmp(v, "on") != 0 && strcmp(v, "off") != 0) {
        sel_engine_report_error(e, "range", "SHUFFLE");
        return;
    }
    if (m->argc > 1) {
        uint32_t seed = 0;
        const char* p = m->args[1].v.s;
        for (; *p >= '0' && *p <= '9'; p++) {
            seed = seed * 10u + (uint32_t)(*p - '0');
        }
        if (p == m->args[1].v.s || *p != '\0') {
            sel_engine_report_error(e, "range", "SHUFFLE");
            return;
        }
        e->rng = seed;
    } else if (strcmp(v, "on") == 0) {
        e->rng = e->host->clock_ms(e->host) ^ e->rng;
    }
    set_option(e, SEL_OPT_RANDOM, v);
}

static void queue_step(sel_engine* e, int undo, const char* who) {
    uint32_t old_index = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) : e->q_hint;
    if (!(undo ? sel_history_undo(&e->history, &e->queue) : sel_history_redo(&e->history, &e->queue))) {
        sel_engine_report_error(e, "nothing_to_do", who);
        return;
    }
    queue_after_rewrite(e, old_index);
    emit_queue_changed(e);
}

static void cmd_UNDO(sel_engine* e, const sel_message* m) {
    (void)m;
    queue_step(e, 1, "UNDO");
}

static void cmd_REDO(sel_engine* e, const sel_message* m) {
    (void)m;
    queue_step(e, 0, "REDO");
}

/* ---- library --------------------------------------------------------- */

static void emit_library_result(sel_engine* e) {
    sel_message m;
    uint32_t slot = e->lib_slot++ & 3u;
    sel_tag* t = e->lib_tags[slot];
    memcpy(e->lib_path[slot], e->browse.path, strlen(e->browse.path) + 1u);
    t[0].tag = SEL_SRC_PATH;
    t[0].value = (uintptr_t)e->lib_path[slot];
    t[1].tag = SEL_SRC_COUNT;
    t[1].value = e->browse.count;
    t[2].tag = SEL_TAG_END;
    t[2].value = 0;
    t[3].tag = SEL_TAG_END;
    t[3].value = 0;
    evt_init(&m, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&m, t);
    emit(e, &m);
}

/* Lists `path` into the browse buffer and reports it. 0: the directory
 * could not be read (ERROR browse_failed). */
static int browse_to(sel_engine* e, const char* path, const char* who) {
    if (!sel_browse_list(&e->browse, path)) {
        sel_engine_report_error(e, "browse_failed", who);
        return 0;
    }
    if (e->browse.truncated) {
        char n[16];
        snprintf(n, sizeof n, "%u", (unsigned)e->browse.truncated);
        emit_log(e, "browse_truncated", n);
    }
    emit_library_result(e);
    return 1;
}

static void cmd_LIBRARY_BROWSE(sel_engine* e, const sel_message* m) {
    browse_to(e, m->args[0].v.s, "LIBRARY_BROWSE");
}

/* ---- library queries (plan M3 Phase 2, I149 and I150) ------------------ */

/* The event keeps the code pointer, so a code that is not a literal is copied into a ring first. */
static void report_library_error(sel_engine* e, const char* code, const char* who) {
    char* slot = e->lib_err[e->lib_err_slot++ & 3u];
    copy_str(slot, sizeof e->lib_err[0], code);
    sel_engine_report_error(e, slot, who);
}

/* ---- I829: posted library reads (the command thread never waits on the library worker) ---- */
#if defined(SEL_LI_THREAD)
static void* lib_read_main(void* arg) {
    sel_lib_read* r = (sel_lib_read*)arg;

    r->run(r->e);
    __atomic_store_n(&r->state, 2, __ATOMIC_RELEASE);
    return NULL;
}
#endif

/* Starts `run` unless a read of this kind is in flight (then marks `again`). Without a thread (Amiga, or creation failed) the read
 * runs in this call and the pump takes it on its next pass. */
static void lib_read_post(sel_engine* e, sel_lib_read* r, void (*run)(sel_engine* e)) {
    if (__atomic_load_n(&r->state, __ATOMIC_ACQUIRE) != 0) {
        r->again = 1;
        return;
    }
    r->again = 0;
    r->e = e;
    r->run = run;
#if defined(SEL_LI_THREAD)
    __atomic_store_n(&r->state, 1, __ATOMIC_RELEASE);
    if (pthread_create(&r->th, NULL, lib_read_main, r) == 0) return;
#endif
    run(e);
    __atomic_store_n(&r->state, 2, __ATOMIC_RELEASE);
}

static int lib_read_idle(const sel_lib_read* r) {
    return __atomic_load_n(&r->state, __ATOMIC_ACQUIRE) == 0;
}

/* 1 when the read landed: its answer fields are the pump's until the next post. */
static int lib_read_take(sel_lib_read* r) {
    if (__atomic_load_n(&r->state, __ATOMIC_ACQUIRE) != 2) return 0;
#if defined(SEL_LI_THREAD)
    (void)pthread_join(r->th, NULL);
#endif
    __atomic_store_n(&r->state, 0, __ATOMIC_RELEASE);
    return 1;
}

/* engine destroy: waits for a read in flight (it uses the library, which closes after the engine). */
static void lib_read_end(sel_lib_read* r) {
#if defined(SEL_LI_THREAD)
    while (__atomic_load_n(&r->state, __ATOMIC_ACQUIRE) == 1) {
        sched_yield();
    }
#endif
    (void)lib_read_take(r);
}

/* I906f: queues a write (see sel_wq_op). NULL when the queue is full or out of memory: the caller reports "library_busy". The op becomes
 * visible to the writer thread at wq_submit, so the caller can set id/u1/u2/n1 first. */
static sel_wq_op* wq_new4(sel_engine* e, void (*run)(sel_library*, sel_wq_op*), void (*done)(sel_engine*, sel_wq_op*), const char* s1,
                         const char* s2, const char* s3, const char* s4) {
    const char* in[4];
    size_t len[4], total = 0;
    sel_wq_op* op;
    char* w;
    int i;

    if (e->wq_tail - e->wq_head >= SEL_WQ_N) return NULL;
    in[0] = s1 != NULL ? s1 : "";
    in[1] = s2 != NULL ? s2 : "";
    in[2] = s3 != NULL ? s3 : "";
    in[3] = s4 != NULL ? s4 : "";
    for (i = 0; i < 4; i++) {
        len[i] = strlen(in[i]) + 1u;
        total += len[i];
    }
    op = &e->wq[e->wq_tail % SEL_WQ_N];
    memset(op, 0, sizeof *op);
    op->buf = (char*)e->host->mem_alloc(e->host, total, SEL_MEM_FAST);
    if (op->buf == NULL) return NULL;
    for (w = op->buf, i = 0; i < 4; i++) {
        memcpy(w, in[i], len[i]);
        op->s[i] = w;
        w += len[i];
    }
    op->run = run;
    op->done = done;
    return op;
}

static sel_wq_op* wq_new(sel_engine* e, void (*run)(sel_library*, sel_wq_op*), void (*done)(sel_engine*, sel_wq_op*), const char* s1,
                        const char* s2, const char* s3) {
    return wq_new4(e, run, done, s1, s2, s3, NULL);
}

/* The writer thread: runs the queued ops in order until none is left. */
static void wq_drain(sel_engine* e) {
    for (;;) {
        uint32_t i = __atomic_load_n(&e->wq_run, __ATOMIC_RELAXED);
        sel_wq_op* op;

        if (i == __atomic_load_n(&e->wq_tail, __ATOMIC_ACQUIRE)) break;
        op = &e->wq[i % SEL_WQ_N];
        op->run(e->lib, op);
        __atomic_store_n(&op->fin, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&e->wq_run, i + 1u, __ATOMIC_RELEASE);
    }
}

static void wq_op_free(sel_engine* e, sel_wq_op* op) {
    if (op->res != NULL) e->host->mem_free(e->host, op->res);
    op->res = NULL;
    e->host->mem_free(e->host, op->buf);
    op->buf = NULL;
}

/* Pump side: runs the done callback of every finished op, in queue order. */
static void wq_collect(sel_engine* e) {
    while (e->wq_head != e->wq_tail) {
        sel_wq_op* op = &e->wq[e->wq_head % SEL_WQ_N];

        if (!__atomic_load_n(&op->fin, __ATOMIC_ACQUIRE)) break;
        e->wq_head++;
        e->wq_writes++;
        if (op->done != NULL) op->done(e, op);
        wq_op_free(e, op);
    }
}

static void wq_submit(sel_engine* e) {
    __atomic_store_n(&e->wq_tail, e->wq_tail + 1u, __ATOMIC_RELEASE);
    lib_read_post(e, &e->rd_wq, wq_drain);
#if !defined(SEL_LI_THREAD)
    wq_collect(e); /* no writer thread: the op ran inside the post, the handler finishes as it always did */
#endif
}

static void search_job_init(sel_engine* e, sel_lib_job* job, const char* text, char* out, char* meta) {
    memset(job, 0, sizeof *job);
    job->text = text;
    job->now = (long long)time(NULL);
    job->out = out;
    job->out_cap = e->pool_text;
    job->scan_max = e->pool_cap; /* a per-row scan returns at most as many keys as the queue holds (I198e) */
    job->meta = meta;
    job->meta_cap = e->pool_text;
}

/* Takes a finished search job (ran: sel_library_run succeeded) into res_count; on failure the ERROR event is raised. */
static int search_finish(sel_engine* e, const sel_lib_job* job, int ran, const char* who, uint32_t* fts) {
    if (!ran) {
        sel_engine_report_error(e, "library_failed", who);
        return 0;
    }
    e->searches++;
    e->fts_queries += job->used_fts;
    if (job->error[0] != '\0') {
        report_library_error(e, job->error, who);
        return 0;
    }
    if (job->truncated) {
        char n[16];
        snprintf(n, sizeof n, "%u", (unsigned)job->truncated);
        emit_log(e, "result_truncated", n);
    }
    e->res_count = job->count;
    e->res_truncated = job->truncated != 0;
    e->res_meta_used = job->meta_used;
    *fts = job->used_fts;
    return 1;
}

/* I906g: a search whose result the command acts on in the same turn (QUEUE_ADD_QUERY, PLAY_QUERY, VIEW_ACTIVATE on a query row) is a queued
 * write-queue op. `res` holds the job and its two buffers in one block; `run` searches on the writer thread; `done` takes the answer into
 * res_text/res_meta on the pump (as the LIBRARY_SEARCH collect does) and then acts. u1 = what to do, s[0] = query text, s[1] = command name. */
enum { RS_QUEUE_ADD, RS_PLAY, RS_VIEW };

typedef struct run_search_res {
    sel_lib_job job;
} run_search_res;

static void wq_search_run(sel_library* lib, sel_wq_op* op) {
    run_search_res* r = (run_search_res*)op->res;

    op->rc = sel_library_run(lib, SEL_LIB_REQ_SEARCH, &r->job);
}

static void search_act_queue_add(sel_engine* e) {
    uint32_t i;
    const char* key;

    for (i = 0, key = e->res_text; i < e->res_count; i++, key += strlen(key) + 1u) { /* I959: in-order walk, not O(n^2) result_key(i) */
        queue_insert(e, e->queue.count, key, "QUEUE_ADD_QUERY");
    }
}

static void search_act_play(sel_engine* e) {
    uint32_t i;
    const char* key;

    sel_history_record(&e->history, &e->queue);
    sel_history_bury(&e->history, &e->queue, SEL_QUEUE_NONE);
    sel_queue_clear(&e->queue);
    e->q_playing = 0;
    e->q_hint = 0;
    for (i = 0, key = e->res_text; i < e->res_count; i++, key += strlen(key) + 1u) { /* I959: in-order walk */
        queue_insert(e, e->queue.count, key, "PLAY_QUERY");
    }
    emit_queue_changed(e);
    if (e->queue.count > 0) {
        queue_start(e, 0);
    }
}

static void view_source_apply(sel_engine* e, const sel_message* m);

static void wq_search_done(sel_engine* e, sel_wq_op* op) {
    run_search_res* r = (run_search_res*)op->res;
    uint32_t fts = 0, i;
    const char* k;

    e->res_count = 0;
    if (!search_finish(e, &r->job, op->rc, op->s[1], &fts)) return;
    for (i = 0, k = r->job.out; i < e->res_count; i++) k += strlen(k) + 1u;
    memcpy(e->res_text, r->job.out, (size_t)(k - r->job.out));
    memcpy(e->res_meta, r->job.meta, r->job.meta_used);
    if (op->u1 == RS_QUEUE_ADD) {
        search_act_queue_add(e);
    } else if (op->u1 == RS_PLAY) {
        search_act_play(e);
    } else {
        sel_message q;
        memset(&q, 0, sizeof q);
        q.argc = 1;
        q.args[0].v.s = "query";
        view_source_apply(e, &q); /* the result is this turn's search, not a posted LIBRARY_SEARCH one */
    }
}

/* Posts `text` on the write queue; `what` (RS_*) runs when the answer lands. On failure the ERROR event is raised. */
static void run_search_post(sel_engine* e, const char* text, const char* who, int what) {
    sel_wq_op* op;
    run_search_res* r;
    char* out;

    e->res_count = 0;
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", who);
        return;
    }
    r = (run_search_res*)e->host->mem_alloc(e->host, sizeof *r + 2u * (size_t)e->pool_text, SEL_MEM_FAST);
    op = r != NULL ? wq_new(e, wq_search_run, wq_search_done, text, who, NULL) : NULL;
    if (op == NULL) {
        if (r != NULL) e->host->mem_free(e->host, r);
        sel_engine_report_error(e, "library_busy", who);
        return;
    }
    out = (char*)(r + 1);
    op->res = r;
    op->u1 = (uint32_t)what;
    /* the query text lives in op->buf (s[0]) until the op is freed */
    search_job_init(e, &r->job, op->s[0], out, out + e->pool_text);
    wq_submit(e);
}

/* The search thread: rd_q into its own buffers (rd_res_*, or res_* without a thread, where nothing else runs meanwhile). */
static void search_read_run(sel_engine* e) {
    search_job_init(e, &e->rd_job, e->rd_q, e->rd_res_text != NULL ? e->rd_res_text : e->res_text,
                    e->rd_res_meta != NULL ? e->rd_res_meta : e->res_meta);
    e->rd_search_ok = sel_library_run(e->lib, SEL_LIB_REQ_SEARCH, &e->rd_job);
}

const char* sel_engine_result_key(const sel_engine* e, uint32_t i) {
    const char* p = e->res_text;
    if (p == NULL || i >= e->res_count) {
        return NULL;
    }
    while (i-- > 0) {
        p += strlen(p) + 1u;
    }
    return p;
}

static void emit_search_result(sel_engine* e, const char* text, uint32_t fts) {
    sel_message ev;
    uint32_t slot;
    sel_tag* t;

    slot = e->lib_slot++ & 3u;
    t = e->lib_tags[slot];
    snprintf(e->lib_path[slot], sizeof e->lib_path[slot], "%s", text);
    t[0].tag = SEL_SRC_PATH;
    t[0].value = (uintptr_t)e->lib_path[slot];
    t[1].tag = SEL_SRC_COUNT;
    t[1].value = e->res_count;
    t[2].tag = SEL_SRC_FTS;
    t[2].value = fts;
    t[3].tag = SEL_TAG_END;
    t[3].value = 0;
    evt_init(&ev, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&ev, t);
    emit(e, &ev);
}

/* I829: LIBRARY_SEARCH posts the query and returns; the answer arrives as LIBRARY_RESULT from lib_reads_collect. A query typed
 * while one runs replaces the waiting one, so a burst of keystrokes costs at most one more read. */
static void cmd_LIBRARY_SEARCH(sel_engine* e, const sel_message* m) {
    if (e->lib == NULL) {
        e->res_count = 0;
        sel_engine_report_error(e, "no_library", "LIBRARY_SEARCH");
        return;
    }
    copy_str(e->rd_q_next, sizeof e->rd_q_next, m->args[0].v.s);
    if (lib_read_idle(&e->rd_search)) copy_str(e->rd_q, sizeof e->rd_q, e->rd_q_next);
    lib_read_post(e, &e->rd_search, search_read_run);
}

static void cmd_QUEUE_ADD_QUERY(sel_engine* e, const sel_message* m) {
    run_search_post(e, m->args[0].v.s, "QUEUE_ADD_QUERY", RS_QUEUE_ADD);
}

static void cmd_PLAY_QUERY(sel_engine* e, const sel_message* m) {
    run_search_post(e, m->args[0].v.s, "PLAY_QUERY", RS_PLAY);
}

/* I906f2d: the view save is a queued write (it ran on the pump and waited on the library call lock). `run` fills the 24-byte error code
 * in op->res, `done` reports it on the pump. */
static void wq_view_save_run(sel_library* lib, sel_wq_op* op) {
    sel_lib_job job;

    memset(&job, 0, sizeof job);
    job.text = op->s[0];
    job.text2 = op->s[1];
    job.now = op->n1;
    op->rc = sel_library_run(lib, SEL_LIB_REQ_SAVE_VIEW, &job);
    memcpy(op->res, job.error, sizeof job.error);
}

static void wq_view_save_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) {
        sel_engine_report_error(e, "library_failed", "VIEW_SAVE");
    } else if (((const char*)op->res)[0] != '\0') {
        report_library_error(e, (const char*)op->res, "VIEW_SAVE");
    }
}

static void cmd_VIEW_SAVE(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    char* res;

    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "VIEW_SAVE");
        return;
    }
    res = (char*)e->host->mem_alloc(e->host, sizeof(((sel_lib_job*)0)->error), SEL_MEM_FAST);
    op = res != NULL ? wq_new(e, wq_view_save_run, wq_view_save_done, m->args[0].v.s, m->args[1].v.s, NULL) : NULL;
    if (op == NULL) {
        if (res != NULL) e->host->mem_free(e->host, res);
        sel_engine_report_error(e, "library_busy", "VIEW_SAVE");
        return;
    }
    res[0] = '\0';
    op->res = res;
    op->n1 = (int64_t)time(NULL);
    wq_submit(e);
}

/* I1077c: the publish is lib_gen_poll's; a task that ends, or a catalogue op, only asks for it now (no rate limit, not a pins-only change). */
static void lib_gen_flush(sel_engine* e) {
    e->gen_pending = 1;
    e->gen_flush = 1;
    e->gen_pins_only = 0;
    e->gen_touch_only = 0;
}

/* Emit a LIBRARY_RESULT with a path and a count from the library hooks (scan and fetch). */
static void emit_library_path(sel_engine* e, const char* path, uint32_t count) {
    uint32_t slot = e->lib_slot++ & 3u;
    sel_tag* t = e->lib_tags[slot];
    lib_gen_flush(e); /* I348: a scan, sync or fetch finished: lib_gen_poll publishes the serial now, whatever the rate limit */
    sel_message r;
    size_t n = strlen(path);

    if (n >= sizeof e->lib_path[slot]) n = sizeof e->lib_path[slot] - 1u;
    memcpy(e->lib_path[slot], path, n);
    e->lib_path[slot][n] = '\0';
    t[0].tag = SEL_SRC_PATH;
    t[0].value = (uintptr_t)e->lib_path[slot];
    t[1].tag = SEL_SRC_COUNT;
    t[1].value = count;
    t[2].tag = SEL_TAG_END;
    t[2].value = 0;
    evt_init(&r, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&r, t);
    emit(e, &r);
}

static void scan_progress_set(sel_engine* e, uint32_t active, const char* path, uint32_t done, uint32_t total) {
    e->scan_seq++; /* odd: writing */
    e->scan_active = active;
    e->scan_done = done;
    e->scan_total = total;
    if (path != NULL) {
        snprintf(e->scan_file, sizeof e->scan_file, "%s", path);
    }
    e->scan_seq++;
}

static void scan_progress_cb(void* ctx, const char* path, uint32_t done, uint32_t total) {
    sel_engine* e = ctx;

#if defined(__unix__) || defined(__APPLE__)
    if (e->scan_delay_ms > 0u) {
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = (long)e->scan_delay_ms * 1000000L;
        nanosleep(&ts, NULL);
    }
#endif
    scan_progress_set(e, 1u, path, done, total);
}

void sel_engine_scan_progress(const sel_engine* e, sel_scan_progress* out) {
    uint32_t a;
    do {
        a = e->scan_seq;
        out->active = e->scan_active;
        out->done = e->scan_done;
        out->total = e->scan_total;
        memcpy(out->file, e->scan_file, sizeof out->file);
    } while ((a & 1u) != 0u || a != e->scan_seq);
}

static void open_progress_live(const sel_engine* e, sel_open_progress* out) {
    memset(out, 0, sizeof *out);
    if (!e->op_active) return;
    out->active = 1;
    out->phase = e->op_phase == SEL_OPEN_CONNECTING && e->op_watch.body ? SEL_OPEN_DOWNLOADING : e->op_phase;
    out->done = e->op_watch.done;
    out->total = e->op_watch.total;
    out->file = e->op_watch.file;
    out->files = e->op_watch.files;
    out->elapsed_ms = e->host->clock_ms(e->host) - e->op_start_ms;
    snprintf(out->path, sizeof out->path, "%s", e->op_path);
}

static void sync_progress_live(const sel_engine* e, sel_sync_progress* out) {
    memset(out, 0, sizeof *out);
    out->active = (uint32_t)(e->sync_running != 0);
    if (out->active) {
        out->rows = e->sync_ctx.rows_done;
        out->done = e->sync_ctx.prog_done;
        out->total = e->sync_ctx.prog_total;
        snprintf(out->source, sizeof out->source, "%s", e->sync_id);
    }
    out->queued = (uint32_t)e->sync_next_n;
}

void sel_engine_sync_cancel(sel_engine* e) {
    if (e->sync_running) {
        sel_library_task_cancel_request(e->lib);
    }
}

void sel_engine_set_search_timeout_ms(sel_engine* e, uint32_t ms) {
    e->search_timeout_ms = ms;
}

void sel_engine_set_search_one_timeout_ms(sel_engine* e, uint32_t ms) {
    e->search_timeout_one_ms = ms;
}

int sel_engine_scan_busy(const sel_engine* e) {
    /* Idle test: a threaded search holds no library slot but still counts as busy here (tests and quit wait on it). */
    return e->scan_running || e->sync_running || e->search_running || search_queued(e); /* the scan and the sync share the one library task slot (I527) */
}

/* 8C4F-REGRESS-12: the song's album id comes from the I906d art cache (a miss queues the rd_art read and answers 0 until it lands), so
 * an album-pass GET of the playing song's album spins it with no library call on the UI thread. Pump/UI thread only, like view_art_id. */
static uint32_t view_art_id(void* ctx, const char* path);
int sel_engine_cover_fetching(sel_engine* e, const char* ref) {
    return e != NULL && ref != NULL && sel_library_cover_fetching(e->lib, ref, e->lib != NULL ? view_art_id(e, ref) : 0u);
}

static int scan_cancelled_cb(void* ctx) {
    return sel_library_task_cancelled(((sel_engine*)ctx)->lib);
}

static void folder_report(sel_engine* e, int code, const char* who);
static void folders_reload_posted(sel_engine* e);

/* I652d: the scan reports every module it recognised; the paths pile up in addf_buf for addf_finish. Scan thread. */
static void addf_collect(void* ctx, const char* path) {
    sel_engine* e = ctx;
    size_t n = strlen(path) + 1u;
    if (e->addf_oom) return;
    if (e->addf_len + n > e->addf_cap) {
        size_t cap = e->addf_cap != 0u ? e->addf_cap * 2u : 8192u;
        char* grown;
        while (cap < e->addf_len + n) cap *= 2u;
        grown = e->host->mem_alloc(e->host, cap, SEL_MEM_FAST);
        if (grown == NULL) {
            e->addf_oom = 1;
            return;
        }
        if (e->addf_len != 0u) memcpy(grown, e->addf_buf, e->addf_len);
        if (e->addf_buf != NULL) e->host->mem_free(e->host, e->addf_buf);
        e->addf_buf = grown;
        e->addf_cap = cap;
    }
    memcpy(e->addf_buf + e->addf_len, path, n);
    e->addf_len += n;
    e->addf_count++;
}

/* I652e: a playlist import or add-folder failed; the UI reads the counter and reason instead of a "0 songs added" count. */
static void playlist_fail(sel_engine* e, uint32_t reason) {
    e->pl_fail_runs++;
    e->pl_fail_reason = reason;
}

static int addf_path_cmp(const void* a, const void* b) {
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}

/* I906f2: the appends of a finished add-folder scan run on the writer thread as one op. res holds the sorted paths (NUL separated, u1 of
 * them), id the playlist; rc is the first failing SEL_FOLDER code (stops the run), u2 the songs appended. */
static void wq_addf_run(sel_library* lib, sel_wq_op* op) {
    const char* p = (const char*)op->res;
    uint32_t i;

    op->rc = SEL_FOLDER_OK;
    op->u2 = 0u;
    for (i = 0; i < op->u1; i++) {
        int rc = sel_library_playlist_add_song(lib, op->id, p);

        if (rc != SEL_FOLDER_OK) {
            op->rc = rc;
            break;
        }
        op->u2++;
        p += strlen(p) + 1u;
    }
}

/* The run counters and the folders reload the old synchronous addf_finish did after its loop. The reload is posted (I985): this runs on the
 * pump, and the old synchronous folders reload was a library request. */
static void addf_done(sel_engine* e, uint32_t added) {
    e->addf_runs++;
    e->addf_added = added;
    folders_reload_posted(e);
}

static void wq_addf_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "PLAYLIST_ADD_FOLDER");
        playlist_fail(e, SEL_PLFAIL_OTHER);
    }
    addf_done(e, op->u2);
}

/* I652d: the folder scan ended: append the collected module paths, in path order, to the playlist. Pump thread; the appends are a queued
 * write (I906f2) and the run counters move in its done callback. */
static void addf_finish(sel_engine* e, int scan_ok) {
    const char** list = NULL;
    uint32_t i;
    size_t off;
    int queued = 0;

    e->addf_active = 0;
    if (!scan_ok || e->addf_oom) {
        sel_engine_report_error(e, "scan_failed", "PLAYLIST_ADD_FOLDER");
        playlist_fail(e, SEL_PLFAIL_UNREADABLE);
    } else if (e->addf_count != 0u) {
        list = e->host->mem_alloc(e->host, (size_t)e->addf_count * sizeof *list, SEL_MEM_FAST);
        if (list == NULL) {
            sel_engine_report_error(e, "no_memory", "PLAYLIST_ADD_FOLDER");
            playlist_fail(e, SEL_PLFAIL_OTHER);
        } else {
            char* res = (char*)e->host->mem_alloc(e->host, e->addf_len, SEL_MEM_FAST);
            sel_wq_op* op = res != NULL ? wq_new(e, wq_addf_run, wq_addf_done, NULL, NULL, NULL) : NULL;

            if (op == NULL) {
                if (res != NULL) e->host->mem_free(e->host, res);
                sel_engine_report_error(e, "library_busy", "PLAYLIST_ADD_FOLDER");
                playlist_fail(e, SEL_PLFAIL_OTHER);
            } else {
                char* w = res;

                for (i = 0, off = 0; i < e->addf_count; i++) {
                    list[i] = e->addf_buf + off;
                    off += strlen(list[i]) + 1u;
                }
                qsort(list, e->addf_count, sizeof *list, addf_path_cmp);
                for (i = 0; i < e->addf_count; i++) {
                    size_t n = strlen(list[i]) + 1u;

                    memcpy(w, list[i], n);
                    w += n;
                }
                op->res = res;
                op->id = e->addf_id;
                op->u1 = e->addf_count;
                queued = 1;
            }
            e->host->mem_free(e->host, (void*)list);
        }
    }
    if (e->addf_buf != NULL) e->host->mem_free(e->host, e->addf_buf);
    e->addf_buf = NULL;
    e->addf_len = e->addf_cap = 0u;
    e->addf_count = 0u;
    e->addf_oom = 0;
    if (queued) {
        wq_submit(e); /* without a writer thread this runs the op and its done callback right here */
    } else {
        addf_done(e, 0u);
    }
}

/* The scan itself, on the library job thread (I336); the only writer of the scan progress while it runs. */
static void scan_task(void* ctx) {
    sel_engine* e = ctx;

    e->scan_ok = sel_local_scan(&e->scan_cfg, e->scan_root, &e->scan_stats);
}

/* Starts the scan of root on the library job thread (I336); scan_running must be 0. */
static void scan_start(sel_engine* e, const char* root) {
    memset(&e->scan_cfg, 0, sizeof e->scan_cfg);
    memset(&e->scan_stats, 0, sizeof e->scan_stats);
    e->scan_cfg.host = e->host;
    e->scan_cfg.lib = e->lib;
    e->scan_cfg.registry_count = e->registry_count;
    e->scan_cfg.registry_get = e->registry_get;
    e->scan_cfg.now = (int64_t)time(NULL);
    e->scan_cfg.progress = scan_progress_cb;
    e->scan_cfg.progress_ctx = e;
    e->scan_cfg.cancelled = scan_cancelled_cb;
    e->scan_cfg.cancelled_ctx = e;
    if (e->addf_active) {
        e->scan_cfg.song = addf_collect;
        e->scan_cfg.song_ctx = e;
    }
    snprintf(e->scan_root, sizeof e->scan_root, "%s", root);
    e->scan_ok = 0;
    {
        const char* delay = getenv("SELECTA_SCAN_DELAY_MS");
        e->scan_delay_ms = delay != NULL ? (uint32_t)strtoul(delay, NULL, 10) : 0u;
    }
    scan_progress_set(e, 1u, "", 0u, 0u);
    e->scan_mod_mark = sel_plugin_load_mark();
    e->scan_running = 1;
    if (!sel_library_task_start(e->lib, scan_task, e)) {
        e->scan_running = 0;
        scan_progress_set(e, 0u, NULL, 0u, 0u);
        sel_engine_report_error(e, "scan_failed", e->scan_root);
    }
}

/* Starts a scan of root now, or queues it behind the running scan or sync (I506; shared with SOURCE_SAVE, I285n). */
static void scan_request(sel_engine* e, const char* root) {
    if (!e->scan_running && !e->sync_running) {
        scan_start(e, root);
        return;
    }
    if (e->scan_next_n >= SEL_SCAN_QUEUE) {
        sel_engine_report_error(e, "scan_busy", root);
        return;
    }
    snprintf(e->scan_next[e->scan_next_n], sizeof e->scan_next[0], "%s", root);
    e->scan_next_n++;
}

/* LIBRARY_SCAN <dir>: scans the directory tree (and the archives in it) on the library job thread (I158, I158a, I159,
 * I336). The shell loop never waits for it: scan_collect answers with a LIBRARY_RESULT carrying the scanned path and the
 * file count once the task ended. A LIBRARY_SCAN while one runs waits in scan_next and starts when the running one ends,
 * so every folder of a multi-folder drop is scanned (I506); only a full queue answers ERROR scan_busy. */
static void cmd_LIBRARY_SCAN(sel_engine* e, const sel_message* m) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "LIBRARY_SCAN");
        return;
    }
    scan_request(e, m->args[0].v.s);
}

/* I285n: SOURCE_SAVE <key> [dir] saves a YouTube song into the library as a local file. The key resolves through
 * net_station to the same `pipe:` yt-dlp command playback uses (I285h); the record sink of the live download
 * (sel_live_open_record, as `selecta-cli record`) writes the bytes to <dir>/<id>.part, the file is renamed after its
 * magic, and dir is scanned (scan_request) so the song shows as a normal local library row. dir defaults to
 * $HOME/Music/Selecta. Amiga: no pipe/fork source there (YouTube reaches it through the host relay), so the command
 * answers save_failed. */
#if !defined(__amigaos__) && !defined(AMIGA)
#include <sys/stat.h>
#include <unistd.h>

/* The file extension the saved bytes need for the scan to pick a replayer. */
static const char* save_ext(const char* path) {
    unsigned char h[1084];
    size_t n = 0;
    FILE* f = fopen(path, "rb");

    memset(h, 0, sizeof h);
    if (f != NULL) {
        n = fread(h, 1, sizeof h, f);
        fclose(f);
    }
    if (n >= 4 && memcmp(h, "fLaC", 4) == 0) return "flac"; /* ffmpeg present: the pipe transcodes to FLAC */
    if (n >= 8 && memcmp(h + 4, "ftyp", 4) == 0) return "m4a";
    if (n >= 3 && (memcmp(h, "ID3", 3) == 0 || (h[0] == 0xFFu && (h[1] & 0xE0u) == 0xE0u))) return "mp3";
    if (n >= 1084 && memcmp(h + 1080, "M.K.", 4) == 0) return "mod";
    if (n >= 12 && memcmp(h, "FORM", 4) == 0 && memcmp(h + 8, "MODL", 4) == 0) return "mod"; /* ProTracker 3.6 IFF (the test fixture) */
    /* shortcut: raw yt-dlp output without ffmpeg is webm/opus and Selecta has no Opus decoder, so that row will not play;
     * upgrade when an Opus replayer lands or when the save pipe forces ffmpeg. */
    return "webm";
}

/* rd_save thread (I1540-HANG; was the writer thread, which held every library write back for the download time): drains the pipe into
 * the record file until yt-dlp ends (the loop of apps/selecta-cli/record.c) and names the file after its magic. 1: saved as `fin`. */
static int save_download(const char* pipe, const char* dir, const char* id, char* fin, size_t fin_n) {
    char part[1024];
    sel_live* live;
    int failed;
    unsigned long bytes;

    (void)mkdir(dir, 0755); /* one level: the parent ($HOME/Music) exists on a desktop */
    snprintf(part, sizeof part, "%s/%s.part", dir, id);
    live = sel_live_open_record(sel_host_default(), pipe, NULL, 0, part, 0);
    if (live == NULL) return 0;
    for (;;) {
        sel_live_discard(live, 65536u); /* no decoder reads the ring: keep the pipe flowing */
        if (sel_live_finished(live)) break;
        usleep(2000);
    }
    failed = sel_live_failed(live);
    bytes = sel_live_recorded(live);
    sel_live_close(live);
    if (failed || bytes == 0) {
        remove(part);
        return 0;
    }
    snprintf(fin, fin_n, "%s/%s.%s", dir, id, save_ext(part));
    return rename(part, fin) == 0;
}

/* rd_save thread: the job in save_*[0]. net_station builds the yt-dlp pipe (and starts the resolver) here, off the pump. */
static void save_run(sel_engine* e) {
    sel_net_read r;

    memset(&r, 0, sizeof r);
    e->save_fin[0] = '\0';
    net_station(e, e->save_key[0], &r, 0u);
    e->save_rc = r.fail || !r.station ? -1 : save_download(r.path, e->save_dir[0], e->save_id[0], e->save_fin, sizeof e->save_fin);
}

static void save_post(sel_engine* e) {
    if (e->save_n > 0u && lib_read_idle(&e->rd_save)) lib_read_post(e, &e->rd_save, save_run);
}

/* Writer thread: the persistent link (I285n2c) of the saved file s[0] to its origin key s[3]. A sticker needs no songs row, so it is
 * safe before the scan adds the file; a failed write only skips the merge. */
static void wq_save_run(sel_library* lib, sel_wq_op* op) {
    char key[1024 + 8];

    snprintf(key, sizeof key, "local:%s", op->s[0]);
    (void)sel_library_sticker_set(lib, key, "origin", op->s[3]);
    op->rc = 1;
    if (op->res != NULL && snprintf((char*)op->res, SEL_OPEN_PATH_MAX, "%s", key) >= (int)SEL_OPEN_PATH_MAX) ((char*)op->res)[0] = '\0'; /* a cut key names another file: return none */
}

static void wq_save_done(sel_engine* e, sel_wq_op* op);

/* Pump: a finished download links through the writer (wq_save_done counts it and scans its folder); then the next queued save starts. */
static void save_take(sel_engine* e) {
    sel_wq_op* op;

    if (e->save_rc < 0) {
        sel_engine_report_error(e, "not_a_stream", "SOURCE_SAVE");
    } else if (e->save_rc == 0) {
        sel_engine_report_error(e, "save_failed", "SOURCE_SAVE");
    } else if ((op = wq_new4(e, wq_save_run, wq_save_done, e->save_fin, e->save_dir[0], e->save_id[0], e->save_key[0])) == NULL) {
        sel_engine_report_error(e, "library_busy", "SOURCE_SAVE"); /* the file is saved; the next scan of its folder still adds it */
    } else {
        op->res = e->host->mem_alloc(e->host, SEL_OPEN_PATH_MAX, SEL_MEM_FAST); /* run reports the final file key here */
        if (op->res != NULL) ((char*)op->res)[0] = '\0';
        wq_submit(e);
    }
    e->save_n--;
    memmove(e->save_key[0], e->save_key[1], (size_t)e->save_n * sizeof e->save_key[0]);
    memmove(e->save_dir[0], e->save_dir[1], (size_t)e->save_n * sizeof e->save_dir[0]);
    memmove(e->save_id[0], e->save_id[1], (size_t)e->save_n * sizeof e->save_id[0]);
    save_post(e);
}

/* Pump: count the save and scan its folder so the file becomes a library row. */
static void wq_save_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) {
        sel_engine_report_error(e, "save_failed", "SOURCE_SAVE");
        return;
    }
    e->source_saves++;
    if (op->res != NULL && ((const char*)op->res)[0] != '\0') {
        /* I285n2f (design D5): the save pipe wrote yt-dlp's info JSON to the spool like a first play; its chapters stay with the
         * file as sticker `chapters` (<start_ms>\t<title> lines), since a local key has no extras hook and the spool goes away */
        static sel_song_extras ex;
        static char text[SEL_EXTRAS_CHAPTERS_MAX * (SEL_EXTRAS_TITLE_MAX + 12u)];
        size_t n = 0;
        uint32_t i;
        sel_wq_op* st;

        if (song_extras_of(e, op->s[3], &ex) && ex.chapter_count > 0u) {
            for (i = 0; i < ex.chapter_count && i < SEL_EXTRAS_CHAPTERS_MAX; i++) {
                size_t pre = (size_t)snprintf(text + n, sizeof text - n, "%lu\t", (unsigned long)ex.chapters[i].start_ms);
                char* t = text + n + pre;
                n += pre; /* keep the start_ms prefix; the title goes after it */
                n += (size_t)snprintf(text + n, sizeof text - n, "%s\n", ex.chapters[i].title);
                for (; *t != '\0'; t++) {
                    if (*t == '\t' || (*t == '\n' && t[1] != '\0')) *t = ' '; /* a title tab or newline would break the line format */
                }
            }
            if ((st = wq_new(e, wq_sticker_set_run, NULL, (const char*)op->res, "chapters", text)) != NULL) wq_submit(e);
        }
    }
    if (op->res != NULL && ((const char*)op->res)[0] != '\0' && e->save_pairs < 4u) {
        snprintf(e->save_origin[e->save_pairs], sizeof e->save_origin[0], "%s", op->s[3]);
        snprintf(e->save_file[e->save_pairs], sizeof e->save_file[0], "%s", (const char*)op->res);
        e->save_pairs++;
    }
    scan_request(e, op->s[1]);
}
#endif

/* Writer side of the merge: folds every online row that has a saved file into the file row (I285n2b), idempotent. rc: 0 failed, 1 nothing merged, 1+n merged. */
static void wq_merge_origin_run(sel_library* lib, sel_wq_op* op) {
    sel_message reply;
    sel_merge_origin_out out;
    out.text = (char*)op->res; /* I285n2j3: the re-keyed "<file key>\t<origin key>\n" pairs */
    out.cap = SEL_MERGE_REKEY_MAX;
    memset(&reply, 0, sizeof reply);
    op->rc = sel_library_request(lib, SEL_LIB_REQ_MERGE_ORIGIN, &out, &reply) && reply.args[1].v.i == 0 ? 1 + (int)reply.args[0].v.i : 0;
}

/* Pump side: queue keys that named an online row now name its file, and one log line (the shells' toast) says so. */
static void wq_merge_origin_done(sel_engine* e, sel_wq_op* op) {
    uint32_t i, k;
    int moved = 0;
    if (op->rc <= 1) return;
    if (op->res != NULL) { /* I285n2j3: queue entries naming a re-keyed missing file (its key or plain path) now name the origin key */
        char* line = (char*)op->res;
        char* tab;
        char* nl;
        while ((tab = strchr(line, '\t')) != NULL && (nl = strchr(tab, '\n')) != NULL) {
            const char* file = line;
            const char* plain = strncmp(file, "local:", 6) == 0 ? file + 6 : file;
            *tab = '\0';
            *nl = '\0';
            for (k = 0; k < e->queue.count; k++) {
                const char* q = sel_queue_path(&e->queue, k);
                if ((strcmp(q, file) == 0 || strcmp(q, plain) == 0) && sel_queue_retarget(&e->queue, e->queue.entries[k].id, tab + 1)) moved = 1;
            }
            line = nl + 1;
        }
    }
    for (i = 0; i < e->save_pairs; i++) {
        for (k = 0; k < e->queue.count; k++) {
            if (strcmp(sel_queue_path(&e->queue, k), e->save_origin[i]) == 0) {
                (void)sel_queue_retarget(&e->queue, e->queue.entries[k].id, e->save_file[i]); /* arena full: the key stays online and still plays */
            }
        }
        emit_log(e, "saved_merged", e->save_file[i]);
    }
    if (e->save_pairs > 0u || moved) emit_queue_changed(e);
    e->save_pairs = 0u;
}

/* An online song key of a site that saves and links as a file (YouTube and the I285p sites, I285n2c/g). */
static int origin_site_key(const char* key) { return sel_uim_key_saveable(key); /* I285n2i: one site list, shared with the UI menus */ }

static void cmd_SOURCE_SAVE(sel_engine* e, const sel_message* m) {
#if defined(__amigaos__) || defined(AMIGA)
    (void)m;
    sel_engine_report_error(e, "save_failed", "SOURCE_SAVE");
#else
    const char* key = m->args[0].v.s;
    char dir[1024], id[64];
    size_t n = 0;

    if (e->lib == NULL || !origin_site_key(key)) { /* I285p sites save like YouTube (I285n2c) */
        sel_engine_report_error(e, "not_a_stream", "SOURCE_SAVE"); /* a radio station never ends: YouTube songs only */
        return;
    }
    for (key = strchr(key, ':') + 1; *key != '\0' && n + 1 < sizeof id; key++) { /* the video id names the file: keep it path-safe */
        char c = *key;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') id[n++] = c;
    }
    id[n] = '\0';
    if (n == 0) {
        sel_engine_report_error(e, "not_a_stream", "SOURCE_SAVE");
        return;
    }
    if (m->argc > 1 && m->args[1].v.s != NULL && m->args[1].v.s[0] != '\0') {
        snprintf(dir, sizeof dir, "%s", m->args[1].v.s);
    } else {
        snprintf(dir, sizeof dir, "%s/Music/Selecta", getenv("HOME") != NULL ? getenv("HOME") : ".");
    }
    if (e->save_n >= 4u || strlen(m->args[0].v.s) >= sizeof e->save_key[0]) {
        sel_engine_report_error(e, "library_busy", "SOURCE_SAVE");
        return;
    }
    snprintf(e->save_key[e->save_n], sizeof e->save_key[0], "%s", m->args[0].v.s);
    snprintf(e->save_dir[e->save_n], sizeof e->save_dir[0], "%s", dir);
    snprintf(e->save_id[e->save_n], sizeof e->save_id[0], "%s", id);
    e->save_n++;
    save_post(e);
#endif
}

/* Starts the oldest queued LIBRARY_SCAN root, if any (I506). */
static void scan_start_next(sel_engine* e) {
    char root[SEL_BROWSE_PATH_MAX];
    while (!e->scan_running && !e->sync_running && e->scan_next_n > 0u) { /* a root whose task cannot start reports scan_failed; try the next */
        memcpy(root, e->scan_next[0], sizeof root);
        e->scan_next_n--;
        memmove(e->scan_next[0], e->scan_next[1], (size_t)e->scan_next_n * sizeof e->scan_next[0]);
        scan_start(e, root);
    }
}

/* Pump side of LIBRARY_SCAN: once the task ended, everything the old synchronous command did after the scan runs here, on
 * the shell thread, because events are emitted only from the pump. */
static void sync_start_next(sel_engine* e);
static void search_start_next(sel_engine* e);

/* I285n2c: after a scan every saved file merges with its online row (the sticker `origin` is the persistent link). Runs on Amiga too:
 * a saved row whose file is gone re-keys to its origin there as well (I285n2j). */
static void merge_origin_submit(sel_engine* e) {
    char* res = (char*)e->host->mem_alloc(e->host, SEL_MERGE_REKEY_MAX, SEL_MEM_FAST);
    sel_wq_op* op = wq_new(e, wq_merge_origin_run, wq_merge_origin_done, NULL, NULL, NULL);
    if (op == NULL) {
        if (res != NULL) e->host->mem_free(e->host, res);
        return;
    }
    if (res != NULL) res[0] = '\0'; /* no memory: the merge still runs, only the queue retarget is skipped */
    op->res = res;
    wq_submit(e);
}

static void scan_collect(sel_engine* e) {
    if (!e->scan_running || e->lib == NULL || !sel_library_task_take(e->lib)) {
        return;
    }
    e->scan_running = 0;
    scan_progress_set(e, 0u, NULL, e->scan_done, e->scan_total);
    art_changed(e); /* a failed scan may still have stored albums */
    e->scan_info.scanned_files = e->scan_stats.scanned_files;
    e->scan_info.skipped_files = e->scan_stats.skipped_files;
    e->scan_info.scan_batches = e->scan_stats.scan_batches;
    e->scan_info.probed = e->scan_stats.probed;
    e->scan_info.dirs = e->scan_stats.dirs;
    e->scan_info.archives = e->scan_stats.archives;
    e->scan_info.archive_members = e->scan_stats.archive_members;
    e->scan_info.archive_lzx = e->scan_stats.archive_lzx;
    e->scan_info.depack_pp = e->scan_stats.depack_pp;
    e->scan_info.bytes_read = e->scan_stats.bytes_read;
    e->scan_info.scan_meta_cheap = e->scan_stats.scan_meta_cheap;
    /* I1314b (Johan 2026-11-11, "unload after scan"): the player modules this scan loaded leave memory now; a song
     * that plays one holds it, and the next play of any other loads it from disk again. */
    sel_plugin_unload_since(e->scan_mod_mark);
    if (e->addf_active) {
        addf_finish(e, e->scan_ok);
    }
    if (!e->scan_ok) {
        sel_engine_report_error(e, "scan_failed", e->scan_root);
    } else {
        sel_library_hash_kick(e->lib); /* the new local songs get their md5 in the background (I184a) */
        sel_library_scrape_kick(e->lib); /* covers for the new albums, off the UI thread (I1003a) */
        sel_library_genre_kick(e->lib); /* genres for the new local songs, off the UI thread (I1392b) */
        emit_library_path(e, e->scan_root, e->scan_stats.scanned_files);
        merge_origin_submit(e);
    }
    scan_start_next(e);
    sync_start_next(e);
    search_start_next(e);
}

/* Stores the "new this week" count of a modland sync in the DB meta table, so it survives a restart (I161a). I906f2f: a queued write
 * (sync_collect runs it on the pump, which waited on the library call lock); `run` is the meta set on the worker, a full queue reports
 * library_busy. */
static void wq_new_this_week_run(sel_library* lib, sel_wq_op* op) {
    char text[16];
    sel_meta_op mop;
    sel_message reply;

    snprintf(text, sizeof text, "%u", (unsigned)op->n1);
    mop.key = SEL_MODLAND_META_NEW;
    mop.value = text;
    mop.cap = sizeof text;
    mop.set = 1;
    memset(&reply, 0, sizeof reply);
    op->rc = sel_library_request(lib, SEL_LIB_REQ_META, &mop, &reply);
}

static void persist_new_this_week(sel_engine* e, uint32_t count) {
    sel_wq_op* op = wq_new(e, wq_new_this_week_run, NULL, NULL, NULL, NULL);

    if (op != NULL) {
        op->n1 = (int64_t)count;
        wq_submit(e);
    } else {
        sel_engine_report_error(e, "library_busy", SEL_MODLAND_META_NEW);
    }
}

/* LIBRARY_SYNC <source> <dir> [now]: syncs a network source's catalogue from the listing and changelogs in
 * <dir> (I161, I162; `modland` and `hvsc`). `now` (epoch seconds) fixes the clock of "new this week". The answer
 * is a LIBRARY_RESULT with the directory and the listing row count; the counters are in sync_info. */
/* LIKE and KEEP mark the song being played in the library (I170). KEEP exempts it from the cache trim. */
/* I906f: done callback shared by the folder and playlist writes: the old handler tail (report the failure, else reload the lists). s[2] is the command name. */
static void folders_read_run(sel_engine* e);

/* I906f: a finished folder or playlist write refreshes the lists through the folders read slot, never a library request on the pump. */
static void folders_reload_posted(sel_engine* e) {
    if (e->lib != NULL) lib_read_post(e, &e->rd_folders, folders_read_run);
}

static void wq_folder_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, op->s[2]);
    else folders_reload_posted(e);
}

static void wq_mark_run(sel_library* lib, sel_wq_op* op) {
    op->rc = op->u1 ? sel_library_keep(lib, op->s[0], op->n1) : sel_library_unkeep(lib, op->s[0], op->n1);
}

static void wq_fail_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) sel_engine_report_error(e, "library_failed", op->s[1]);
}

/* I906f: KEEP on or off of the song being played, made on the writer thread. */
static void user_mark(sel_engine* e, const char* who, int on) {
    sel_wq_op* op;

    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", who);
    } else if (e->hist_key[0] == '\0') {
        sel_engine_report_error(e, "no_song", who);
    } else if ((op = wq_new(e, wq_mark_run, wq_fail_done, e->hist_key, who, NULL)) == NULL) {
        sel_engine_report_error(e, "library_busy", who);
    } else {
        op->n1 = (int64_t)time(NULL);
        op->u1 = (uint32_t)on;
        wq_submit(e);
    }
}

/* The song a LIKE or RATE addresses (I306): the canonical key of the optional argument `idx`, else the song being played.
 * 0 with the error reported. */
static int target_key(sel_engine* e, const sel_message* m, uint32_t idx, const char* who, char* key, size_t cap) {
    if (m->argc > idx) {
        if (!sel_song_key_of(m->args[idx].v.s, key, cap)) {
            sel_engine_report_error(e, "range", who);
            return 0;
        }
    } else if (e->deferred == SEL_BEGIN_OPEN) {
        /* I1429: a song open still waiting for its library read or a slot is the song the user means; hist_key names
         * the old song or nothing until the deferred open completes. */
        song_key(e->deferred_path, key, cap);
        if (key[0] == '\0') {
            sel_engine_report_error(e, "no_song", who);
            return 0;
        }
    } else if (e->hist_key[0] == '\0') {
        sel_engine_report_error(e, "no_song", who);
        return 0;
    } else {
        snprintf(key, cap, "%s", e->hist_key);
    }
    return 1;
}

/* KEEP [on|off]: no argument is on. */
static void cmd_KEEP(sel_engine* e, const sel_message* m) {
    int on = 1;
    if (m->argc > 0) {
        const char* a = m->args[0].v.s;
        if (strcmp(a, "off") == 0) {
            on = 0;
        } else if (strcmp(a, "on") != 0) {
            sel_engine_report_error(e, "range", "KEEP");
            return;
        }
    }
    user_mark(e, "KEEP", on);
}

/* FLAG wrong [note] | FLAG skip: flags the song being played (I171). `wrong` keeps the note for
 * sounds-wrong.txt; `skip` keeps the song out of the random order. */
static void wq_flag_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_flag(lib, op->s[0], op->s[1], op->u1 ? op->s[2] : NULL, NULL);
}

static void wq_flag_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) sel_engine_report_error(e, "library_failed", "FLAG");
    else {
        if (strcmp(op->s[1], "skip") == 0 && !skc_put(e, skc_hash(op->s[0]), 1, 1)) e->fl_failed = 1;
        e->order_qver = 0xFFFFFFFFu; /* a skip flag changes the candidates: rebuild the order on next use */
    }
}

static void cmd_FLAG(sel_engine* e, const sel_message* m) {
    const char* kind = m->args[0].v.s;
    int is_wrong = strcmp(kind, "wrong") == 0;
    sel_wq_op* op;
    if (!is_wrong && strcmp(kind, "skip") != 0) {
        sel_engine_report_error(e, "range", "FLAG");
    } else if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "FLAG");
    } else if (e->hist_key[0] == '\0') {
        sel_engine_report_error(e, "no_song", "FLAG");
    } else if ((op = wq_new(e, wq_flag_run, wq_flag_done, e->hist_key, kind, is_wrong && m->argc > 1 ? m->args[1].v.s : "")) == NULL) {
        sel_engine_report_error(e, "library_busy", "FLAG");
    } else {
        op->u1 = is_wrong && m->argc > 1;
        wq_submit(e);
    }
}

/* NOTE [text]: keeps a note for the song being played (I172a); no text removes it. The library also queues the
 * note as a DEViLBOX comment (pending_push), which nothing sends yet. */
static void wq_note_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_note(lib, op->s[0], op->u1 ? op->s[1] : NULL);
}

static void wq_note_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) sel_engine_report_error(e, "library_failed", "NOTE");
}

static void cmd_NOTE(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "NOTE");
    } else if (e->hist_key[0] == '\0') {
        sel_engine_report_error(e, "no_song", "NOTE");
    } else if ((op = wq_new(e, wq_note_run, wq_note_done, e->hist_key, m->argc > 0 ? m->args[0].v.s : "", NULL)) == NULL) {
        sel_engine_report_error(e, "library_busy", "NOTE");
    } else {
        op->u1 = m->argc > 0;
        wq_submit(e);
    }
}

/* RATE <0..5> [key]: rates the song `key`, the one being played without it (I173, I306). 0 removes the rating. A modland or hvsc song is also pushed to
 * DEViLBOX (PUT, DELETE for 0); when that cannot happen now the rating stays in the library as pending and goes
 * out on the next run. A local song is rated in the library only. */
static void wq_rate_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_rating_set(lib, op->s[0], (int)op->u1, op->u2 ? SEL_RATING_QUEUE : SEL_RATING_LOCAL);
}

static void wq_rate_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) {
        e->star_epoch++;
        sel_star_forget(&e->stars, sel_star_hash(op->s[0])); /* I1388L: the lists read the stored value again */
        sel_engine_report_error(e, "library_failed", "RATE");
    } else {
        panel_reload(e);
        if (op->u2) sel_library_rating_push(e->lib); /* the HTTP push runs on the library side, not on this thread (I173c) */
    }
}

/* I906f: the rating is written on the writer thread. */
static void coll_stars_overlay(sel_engine* e);

static void rate_song(sel_engine* e, const sel_message* m, uint32_t stars, uint32_t key_idx, const char* who) {
    char source[16];
    char key[SEL_SONG_KEY_MAX];
    const char* path;
    sel_wq_op* op;

    if (stars > 5u) {
        sel_engine_report_error(e, "range", who);
    } else if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", who);
    } else if (target_key(e, m, key_idx, who, key, sizeof key)) {
        if ((op = wq_new(e, wq_rate_run, wq_rate_done, key, NULL, NULL)) == NULL) {
            sel_engine_report_error(e, "library_busy", who);
        } else {
            op->u1 = stars;
            op->u2 = (uint32_t)sel_devilbox_item(key, source, sizeof source, &path);
            e->star_epoch++; /* I1388L: a list read in flight carries the old value */
            sel_star_fill(&e->stars, sel_star_hash(key), (int)stars);
            coll_stars_overlay(e); /* MAC-RATING-DARK: the published page shows the new rating, so a UI re-read of it keeps the marks */
            wq_submit(e);
        }
    }
}

static void cmd_RATE(sel_engine* e, const sel_message* m) {
    rate_song(e, m, m->args[0].v.u, 1, "RATE");
}

/* LIKE [key]: I1432, ratings replace likes: the same as RATE 5 [key]. */
static void cmd_LIKE(sel_engine* e, const sel_message* m) {
    rate_song(e, m, 5u, 0, "LIKE");
}

/* The device token of the vote service: 128 random bits as 32 hex digits, made once and kept in the pref
 * library.vote_token. The system random source where there is one; elsewhere (Amiga) the host clock, address and time of
 * day mix through xxh32 (never libc clock(): libnix opens timer.device at startup, which vamos cannot run),
 * which is enough for a rate-limit identity that guards nothing. */
static void vote_token_make(const sel_engine* e, char out[33]) {
    static const char hex[] = "0123456789abcdef";
    unsigned char raw[16];
    unsigned i;
    int got = 0;
#if !defined(__amigaos__) && !defined(AMIGA)
    FILE* f = fopen("/dev/urandom", "rb");

    if (f != NULL) {
        got = fread(raw, 1, sizeof raw, f) == sizeof raw;
        fclose(f);
    }
#endif
    if (!got) {
        uint32_t seed[4];

        seed[0] = local_ms(e);
        seed[1] = e->host->clock_ms(e->host);
        seed[2] = (uint32_t)(uintptr_t)out;
        seed[3] = (uint32_t)(uintptr_t)&seed;
        for (i = 0; i < 4; i++) {
            uint32_t h = sel_xxh32(seed, sizeof seed, i + 1u);

            raw[i * 4u] = (unsigned char)(h >> 24);
            raw[i * 4u + 1u] = (unsigned char)(h >> 16);
            raw[i * 4u + 2u] = (unsigned char)(h >> 8);
            raw[i * 4u + 3u] = (unsigned char)h;
        }
    }
    for (i = 0; i < sizeof raw; i++) {
        out[i * 2u] = hex[raw[i] >> 4];
        out[i * 2u + 1u] = hex[raw[i] & 15u];
    }
    out[32] = '\0';
}

/* The device token of the vote service (32 hex) in the prefs, made and saved on first use. 0 when it cannot be stored. */
static int vote_token_ensure(sel_engine* e) {
    if (strlen(e->prefs.value[SEL_PREF_LIBRARY_VOTE_TOKEN]) != 32u) {
        char fresh[33];

        vote_token_make(e, fresh);
        if (sel_prefs_set(&e->prefs, "library.vote_token", fresh) != 0) return 0;
        if (e->config_dir[0] != '\0') (void)sel_prefs_save(&e->prefs, e->config_dir);
    }
    return 1;
}

/* VOTE [0|5] (I174, design doc section 17 "Remote": DEViLBOX votes): votes for (5), withdraws the vote on (0), or with
 * no argument reads the votes of the song being played, through the HippoPlayer service. The song is named by its
 * UADE key (xxh32 of the file, xxh32.h). The request is queued on the library job thread; the answer is read with
 * sel_library_vote_result (script directive @votes). The user's own choice is kept locally as the sticker "vote",
 * so a missing or unreachable service loses nothing. */
static void cmd_VOTE(sel_engine* e, const sel_message* m) {
    const char* arg = m->argc > 0 ? m->args[0].v.s : NULL;
    const sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    char mkey[SEL_UADE_KEY_CHARS + 1u];
    int r = -1;

    if (arg != NULL && strcmp(arg, "5") == 0) {
        r = 5;
    } else if (arg != NULL && strcmp(arg, "0") == 0) {
        r = 0;
    } else if (arg != NULL) {
        sel_engine_report_error(e, "range", "VOTE");
        return;
    }
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "VOTE");
    } else if (cur == NULL || cur->path[0] == '\0' || e->hist_key[0] == '\0') {
        sel_engine_report_error(e, "no_song", "VOTE");
    } else if (!sel_uade_key_file(cur->path, mkey)) {
        sel_engine_report_error(e, "unreadable", "VOTE");
    } else {
        if (!vote_token_ensure(e)) {
            sel_engine_report_error(e, "library_failed", "VOTE");
            return;
        }
        if (r >= 0) { /* I906f: the sticker of the vote is written on the writer thread; a full queue only loses the local mark */
            if (wq_new(e, wq_sticker_set_run, NULL, e->hist_key, "vote", r == 5 ? "5" : "0") != NULL) wq_submit(e);
        }
        snprintf(e->vote_song, sizeof e->vote_song, "%s", e->hist_key);
        snprintf(e->vote_mkey, sizeof e->vote_mkey, "%s", mkey);
        sel_library_vote(e->lib, e->prefs.value[SEL_PREF_LIBRARY_VOTE_TOKEN], mkey, r);
    }
}

/* Position of the open song in ms, the same figure SEEK +n / -n counts from. */
static uint32_t position_ms(const sel_engine* e) {
    const sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    return cur == NULL ? 0u : (uint32_t)((uint64_t)cur->song_frames * 1000u / e->rate);
}

/* ANALYSE <song>: renders the song faster than real time through a private engine (the same replayers and
 * mixer as playback) into the desktop loudness analyser and stores the gain under the song key in the library
 * (I187, design doc 6a). <song> is a "local:<path>" key or a plain path. The Amiga never computes loudness. */
#if !defined(SEL_NO_ANALYSE)
#define SEL_ANALYSE_RATE 44100u
#define SEL_ANALYSE_CHUNK 4096u
#define SEL_ANALYSE_MAX_SECONDS 1800u /* a module that never ends is cut here */
static void analyse_sink(void* ctx, const sel_message* evt) {
    int* state = (int*)ctx;
    if (evt->id == SEL_EVT_ERROR) {
        *state = -1;
    } else if (evt->id == SEL_EVT_SONG_ENDED && *state == 0) {
        *state = 1;
    }
}

/* I906f: the analysed gain is stored on the writer thread; the figures the stats show are published when it landed (op->res, host memory). */
typedef struct analyse_res {
    uint32_t gated, speed;
    int32_t lufs_cdb, gain_cdb, peak_cdb;
} analyse_res;

static void wq_analyse_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_loudness_set(lib, op->s[0], op->s[1], ((const analyse_res*)op->res)->gain_cdb);
}

static void wq_analyse_done(sel_engine* e, sel_wq_op* op) {
    const analyse_res* ar = (const analyse_res*)op->res;

    if (!op->rc) {
        sel_engine_report_error(e, "library_failed", "ANALYSE");
        return;
    }
    e->analyse_jobs++;
    e->analyse_gated = ar->gated;
    e->analyse_lufs_cdb = ar->lufs_cdb;
    e->analyse_gain_cdb = ar->gain_cdb;
    e->analyse_peak_cdb = ar->peak_cdb;
    e->analyse_speed = ar->speed;
}

static void cmd_ANALYSE(sel_engine* e, const sel_message* m) {
    sel_engine_config cfg;
    sel_engine* job;
    sel_message msg;
    sel_loudness* an;
    sel_loudness_result r;
    int16_t buf[2u * SEL_ANALYSE_CHUNK];
    char key[SEL_DEFERRED_PATH_MAX + 8];
    const char* path = m->args[0].v.s;
    uint64_t frames = 0;
    int state = 0;
    clock_t t0;
    double cpu;

    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "ANALYSE");
        return;
    }
    song_key(path, key, sizeof key);
    if (key[0] == '\0') {
        sel_engine_report_error(e, "library_failed", "ANALYSE");
        return;
    }
    if (strncmp(path, "local:", 6) == 0) {
        path += 6; /* the job opens the plain path of a local song */
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.registry_count = e->registry_count;
    cfg.registry_get = e->registry_get;
    job = sel_engine_create(e->host, &cfg);
    an = sel_loudness_new(SEL_ANALYSE_RATE);
    if (job == NULL || an == NULL) {
        sel_loudness_free(an);
        sel_engine_destroy(job);
        sel_engine_report_error(e, "analyse_failed", "alloc");
        return;
    }
    sel_engine_set_mix(job, SEL_ANALYSE_RATE, SEL_MIX_RESAMPLE_LINEAR);
    memset(&msg, 0, sizeof msg);
    msg.kind = SEL_MSG_CMD;
    msg.id = SEL_CMD_OPEN;
    msg.argc = 1;
    msg.args[0].type = SEL_ARG_STR;
    msg.args[0].v.s = path;
    sel_engine_send(job, &msg);
    memset(&msg, 0, sizeof msg);
    msg.kind = SEL_MSG_CMD;
    msg.id = SEL_CMD_PLAY;
    sel_engine_send(job, &msg);
    sel_engine_pump(job, analyse_sink, &state);
    t0 = clock();
    while (state == 0 && frames < (uint64_t)SEL_ANALYSE_MAX_SECONDS * SEL_ANALYSE_RATE) {
        uint32_t n = sel_engine_render(job, buf, SEL_ANALYSE_CHUNK);
        sel_loudness_add_s16(an, buf, n);
        frames += n;
        sel_engine_pump(job, analyse_sink, &state);
    }
    cpu = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
    sel_engine_destroy(job);
    if (state < 0 || frames == 0) {
        sel_loudness_free(an);
        sel_engine_report_error(e, "analyse_failed", path);
        return;
    }
    sel_loudness_result_get(an, &r);
    sel_loudness_free(an);
    {
        double secs = (double)frames / (double)SEL_ANALYSE_RATE;
        double speed = cpu > 1e-6 ? secs / cpu : 1000000.0;
        analyse_res* ar = (analyse_res*)e->host->mem_alloc(e->host, sizeof *ar, SEL_MEM_FAST);
        sel_wq_op* op = ar != NULL ? wq_new(e, wq_analyse_run, wq_analyse_done, key, loudness_path(key), NULL) : NULL;

        if (op == NULL) {
            if (ar != NULL) e->host->mem_free(e->host, ar);
            sel_engine_report_error(e, "library_busy", "ANALYSE");
            return;
        }
        ar->gated = (uint32_t)r.gated;
        ar->lufs_cdb = (int32_t)(r.lufs * 100.0 - (r.lufs < 0 ? 0.5 : -0.5));
        ar->gain_cdb = r.gain_cdb;
        ar->peak_cdb = (int32_t)(r.peak_db * 100.0 - (r.peak_db < 0 ? 0.5 : -0.5));
        ar->speed = speed > 1000000.0 ? 1000000u : (uint32_t)speed;
        op->res = ar;
        wq_submit(e);
    }
}
#else
static void cmd_ANALYSE(sel_engine* e, const sel_message* m) {
    (void)m;
    sel_engine_report_error(e, "no_analyser", "ANALYSE is desktop only");
}
#endif

/* CUE_SET n: stores the playing position as cue n of the song being played (I175, table `cues`). I906f: written on the writer thread. */
static void wq_cue_set_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_cue_set(lib, op->s[0], op->u1, op->u2);
}

static void wq_cue_set_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) sel_engine_report_error(e, "library_failed", "CUE_SET");
    else e->cue_sets++;
}

static void cmd_CUE_SET(sel_engine* e, const sel_message* m) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "CUE_SET");
    } else if (e->hist_key[0] == '\0' || e->cur == SEL_SLOT_NONE) {
        sel_engine_report_error(e, "no_song", "CUE_SET");
    } else {
        sel_wq_op* op = wq_new(e, wq_cue_set_run, wq_cue_set_done, e->hist_key, NULL, NULL);

        if (op == NULL) {
            sel_engine_report_error(e, "library_busy", "CUE_SET");
        } else {
            op->u1 = m->args[0].v.u;
            op->u2 = position_ms(e);
            wq_submit(e);
        }
    }
}

/* CUE_GOTO n: seeks the song being played to cue n through the SEEK path (SEEKED reports the position). */
static void cmd_CUE_GOTO(sel_engine* e, const sel_message* m) {
    uint32_t pos = 0;
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "CUE_GOTO");
    } else if (e->hist_key[0] == '\0' || e->cur == SEL_SLOT_NONE) {
        sel_engine_report_error(e, "no_song", "CUE_GOTO");
    } else if (!sel_library_cue_get(e->lib, e->hist_key, m->args[0].v.u, &pos)) {
        sel_engine_report_error(e, "no_such_cue", "CUE_GOTO");
    } else {
        e->cue_gotos++;
        reopen_current(e, SEL_BEGIN_SEEK, SEL_SUBSONG_DEFAULT, pos > 4000000u ? 4000000u : pos, "CUE_GOTO");
    }
}

/* STICKER_*: per-key name/value pairs in the library (I176, D-M3-17). Answers are LIBRARY_RESULT events with
 * SRC_KEY (song key), SRC_NAME (sticker name), SRC_PATH (value) and SRC_COUNT (rows). */
#define SEL_STICKER_ANSWERS 8u
static void sticker_answer(sel_engine* e, const char* key, const char* name, const char* value, uint32_t count) {
    uint32_t slot = e->st_slot++ % SEL_STICKER_ANSWERS;
    sel_tag* t = e->st_tags[slot];
    sel_message r;
    snprintf(e->st_key[slot], sizeof e->st_key[slot], "%s", key);
    snprintf(e->st_name[slot], sizeof e->st_name[slot], "%s", name);
    snprintf(e->st_value[slot], sizeof e->st_value[slot], "%s", value);
    t[0].tag = SEL_SRC_KEY;
    t[0].value = (uintptr_t)e->st_key[slot];
    t[1].tag = SEL_SRC_NAME;
    t[1].value = (uintptr_t)e->st_name[slot];
    t[2].tag = SEL_SRC_PATH;
    t[2].value = (uintptr_t)e->st_value[slot];
    t[3].tag = SEL_SRC_COUNT;
    t[3].value = count;
    t[4].tag = SEL_TAG_END;
    t[4].value = 0;
    evt_init(&r, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&r, t);
    emit(e, &r);
}

/* Last successful sync of source `id` (I527), kept in the library meta table under "sync.<id>": unix time, 0 never. Read from the
 * writer-kept mirror (I961c): the command thread never asks the worker for it. */
static int64_t sync_time_get(sel_engine* e, const char* id) {
    return e->lib != NULL ? sel_library_source_synced(e->lib, id) : 0;
}

/* I906f2e: the sync time is a queued write (sync_collect runs it on the pump, which waited on the library call lock). `run` is the meta
 * set on the worker; a full queue reports library_busy. */
static void wq_sync_time_run(sel_library* lib, sel_wq_op* op) {
    char text[24];
    sel_meta_op mop;
    sel_message reply;

    snprintf(text, sizeof text, "%lld", (long long)op->n1);
    mop.key = op->s[0];
    mop.value = text;
    mop.cap = sizeof text;
    mop.set = 1;
    memset(&reply, 0, sizeof reply);
    op->rc = sel_library_request(lib, SEL_LIB_REQ_META, &mop, &reply);
}

static void sync_time_set(sel_engine* e, const char* id, int64_t when) {
    char key[64];
    sel_wq_op* op;

    snprintf(key, sizeof key, "sync.%s", id);
    op = wq_new(e, wq_sync_time_run, NULL, key, NULL, NULL);
    if (op != NULL) {
        op->n1 = when;
        wq_submit(e);
    } else {
        sel_engine_report_error(e, "library_busy", id);
    }
}

/* SOURCES: one LIBRARY_RESULT per registered source for the Library page's Sources tab (DUI-P4-3): SRC_KEY id,
 * SRC_KIND local or remote, SRC_NAME, SRC_PATH the home, SRC_ENABLED, SRC_COUNT the songs rows of that source (0
 * without a library). SRC_ENABLED is 0 for an id in the library.sources_off pref (I265). */
typedef struct sources_fill {
    sel_engine* e;
    uint32_t n;
} sources_fill;

static int sync_pending(const sel_engine* e, const char* id);

static void sources_row(void* ctx, const char* id, const char* name, const char* home, int remote) {
    sources_fill* f = (sources_fill*)ctx;
    sel_engine* e = f->e;
    sel_tag* t;
    sel_message r;
    int songs, enabled;
    int64_t synced, snoozed, notice;
    if (f->n >= SEL_SOURCE_MAX) return;
    if (sel_source_find(id) != NULL && (sel_source_find(id)->flags & SEL_SOURCE_PLAYLISTS_ONLY) != 0u) return; /* I1058: a Playlists group, not a Sources row */
    t = e->src_tags[f->n++];
    songs = e->lib != NULL ? sel_library_source_songs(e->lib, id) : 0;
    t[0].tag = SEL_SRC_KEY;
    t[0].value = (uintptr_t)id;
    t[1].tag = SEL_SRC_KIND;
    t[1].value = (uintptr_t)(remote ? "remote" : "local");
    t[2].tag = SEL_SRC_NAME;
    t[2].value = (uintptr_t)name;
    t[3].tag = SEL_SRC_PATH;
    t[3].value = (uintptr_t)(home != NULL ? home : "");
    t[4].tag = SEL_SRC_ENABLED;
    enabled = sel_library_csv_has(e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF], id) ? 0 : 1;
    t[4].value = (uintptr_t)enabled;
    t[5].tag = SEL_SRC_COUNT;
    t[5].value = songs > 0 ? (uintptr_t)songs : 0;
    synced = sync_time_get(e, id);
    t[6].tag = SEL_SRC_SYNCED;
    t[6].value = (uintptr_t)synced;
    t[7].tag = SEL_SRC_DUE; /* I527: only a remote, enabled source of an open library is offered a sync */
    snoozed = sel_source_snooze_at(e->prefs.value[SEL_PREF_LIBRARY_SYNC_SNOOZED], id); /* I582: per source, beside the global Not now */
    notice = strtoll(e->prefs.value[SEL_PREF_LIBRARY_SYNC_NOTICE_AT], NULL, 10);
    t[7].value = (remote && enabled && sel_source_find(id) != NULL && sel_source_find(id)->sync != NULL && /* I814: no sync hook, nothing to offer */ e->lib != NULL &&
                  /* SYNC-AGAIN-D4F7: a source missing its credentials (Jamendo, no client id) fails every sync: not due */
                  (sel_source_find(id)->search_ready == NULL || sel_source_find(id)->search_ready(&e->pl_host)) &&
                  !sync_pending(e, id) && /* SYNC-SPEED-D4F7: a sync that runs or waits is not offered again (it stamps at its end) */
                  sel_source_sync_due_since(synced, snoozed > notice ? snoozed : notice, (int64_t)time(NULL),
                                            (uint32_t)strtoul(e->prefs.value[SEL_PREF_LIBRARY_SYNC_STALE_DAYS], NULL, 10),
                                            (int64_t)sel_tag_find(sel_source_find(id)->tags, SEL_SRC_CATALOGUE_AT, 0)))
                     ? 1u : 0u;
    t[8].tag = SEL_SRC_SNOOZED;
    t[8].value = (uintptr_t)snoozed;
    t[9].tag = SEL_SRC_SEARCHABLE; /* I406a: a source with a search hook can be named in SOURCE_SEARCH */
    t[9].value = sel_source_find(id) != NULL && sel_source_find(id)->search != NULL ? 1u : 0u;
    t[10].tag = SEL_SRC_SYNCABLE; /* I814: the desktop draws Sync only for a source with a sync hook */
    t[10].value = sel_source_find(id) != NULL && sel_source_find(id)->sync != NULL ? 1u : 0u;
    t[11].tag = SEL_SRC_STATE; /* I285c: the helper outcome of a source with a stats hook */
    t[11].value = (uintptr_t)""; /* a tag with no value must still read as a string */
    {
        uint32_t runs = 0;
        const char* st = NULL;
        if (sel_source_stats(id, &runs, &st) && st != NULL) t[11].value = (uintptr_t)st;
        /* I285p-P7: a helper source that is not ready (the Amiga with no sources.ytdlp_relay) words "relay": UIs hide it and name the pref */
        if (st != NULL && sel_source_find(id) != NULL && sel_source_find(id)->search_ready != NULL && !sel_source_find(id)->search_ready(&e->pl_host)) t[11].value = (uintptr_t)"relay";
    }
    t[12].tag = SEL_TAG_END;
    t[12].value = 0;
    evt_init(&r, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&r, t);
    emit(e, &r);
    e->sources_listed++;
}

static void cmd_SOURCES(sel_engine* e, const sel_message* m) {
    sources_fill f;
    (void)m;
    e->sources_asked = 1; /* I1077c: from now on lib_models_follow republishes the rows when the library changes */
    f.e = e;
    f.n = 0;
    (void)sel_source_each(sources_row, &f); /* I961c: song counts and sync times come from the library's mirror, no worker request */
    e->sources_rows = f.n;
}

static int sticker_ready(sel_engine* e, const char* who) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", who);
        return 0;
    }
    e->sticker_ops++;
    return 1;
}

/* RADIO <seed> | RADIO off (I186, D-M3-10): keeps at least SEL_RADIO_AHEAD songs queued after the playing one,
 * each drawn by sel_library_radio_next (genre, composer, rating steering; skip-flagged songs never). The seed
 * is a song key or a queue path; with nothing playing it is queued and started first. */
#define SEL_RADIO_AHEAD 5u

/* I906g: the radio draws on the rd_radio read, never on the pump. radio_fill snapshots the draw state (seed, generator, last pick, how many
 * songs are missing) and posts; the read draws that many songs one after the other (each excludes the one before); radio_publish appends
 * them on the pump. radio_epoch moves with RADIO <seed|off>, so a draw for an old seed is dropped. */
static uint32_t radio_ahead(const sel_engine* e) {
    uint32_t cur = e->q_playing == 0 ? SEL_QUEUE_NONE : sel_queue_index_of(&e->queue, e->q_playing);

    return cur == SEL_QUEUE_NONE ? e->queue.count : e->queue.count - cur - 1u;
}

static void radio_run(sel_engine* e) {
    uint32_t i;

    e->rj_n = 0;
    e->rj_rng = e->rj_rng0;
    for (i = 0; i < e->rj_need; i++) {
        e->rj_rng = sel_xorshift32(e->rj_rng);
        if (!sel_library_radio_next(e->lib, e->rj_seed, e->rj_rng, i == 0 ? e->rj_last : e->rj_pick[i - 1], e->rj_pick[i], sizeof e->rj_pick[i])) {
            break;
        }
        e->rj_n++;
    }
}

static void radio_fill(sel_engine* e) {
    uint32_t ahead;

    if (e->radio_seed[0] == '\0' || e->lib == NULL || !lib_read_idle(&e->rd_radio)) {
        return;
    }
    ahead = radio_ahead(e);
    if (ahead >= SEL_RADIO_AHEAD) {
        return;
    }
    memcpy(e->rj_seed, e->radio_seed, sizeof e->rj_seed);
    memcpy(e->rj_last, e->radio_last, sizeof e->rj_last);
    e->rj_rng0 = e->radio_rng;
    e->rj_need = SEL_RADIO_AHEAD - ahead;
    e->rj_epoch = e->radio_epoch;
    lib_read_post(e, &e->rd_radio, radio_run);
}

static void radio_publish(sel_engine* e) {
    uint32_t i, ahead;
    int full = e->rj_n == e->rj_need;

    if (e->rj_epoch != e->radio_epoch || e->radio_seed[0] == '\0') {
        radio_fill(e); /* RADIO named a new seed while the read ran */
        return;
    }
    e->radio_rng = e->rj_rng;
    ahead = radio_ahead(e);
    for (i = 0; i < e->rj_n && ahead < SEL_RADIO_AHEAD; i++) {
        uint32_t before = e->queue.count;

        queue_insert(e, e->queue.count, e->rj_pick[i], "RADIO");
        if (e->queue.count == before) {
            break;
        }
        strcpy(e->radio_last, e->rj_pick[i]);
        e->radio_appends++;
        ahead++;
    }
    if (ahead < e->radio_min_ahead) {
        e->radio_min_ahead = ahead;
    }
    if (full) {
        radio_fill(e); /* the queue may have shrunk while the read ran; a failed draw waits for the next song change */
    }
}

static void cmd_RADIO(sel_engine* e, const sel_message* m) {
    const char* seed = m->args[0].v.s;
    size_t n = strlen(seed);

    if (strcmp(seed, "off") == 0) {
        e->radio_epoch++;
        e->radio_seed[0] = '\0';
        return;
    }
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "RADIO");
        return;
    }
    if (n == 0 || n >= sizeof e->radio_seed) {
        sel_engine_report_error(e, "range", "RADIO");
        return;
    }
    memcpy(e->radio_seed, seed, n + 1u);
    e->radio_last[0] = '\0';
    e->radio_epoch++;
    e->radio_rng = sel_shuffle_seed(e->rng);
    e->radio_min_ahead = 0xFFFFFFFFu;
    if (e->q_playing == 0) {
        queue_insert(e, e->queue.count, seed, "RADIO");
        if (e->queue.count > 0) {
            queue_start(e, e->queue.count - 1u);
        }
    }
    radio_fill(e);
}

/* Share links (I180, D-M3-11). OPEN <link> parses either form; SHARE song|position|playlist|view writes one. */
static int open_share_link(sel_engine* e, const char* text) {
    sel_share_link l;
    char open_path[SEL_DEFERRED_PATH_MAX];
    sel_message sub;

    if (!sel_share_parse(text, &l)) {
        sel_engine_report_error(e, "bad_link", "OPEN");
        return 0;
    }
    e->links_parsed++;
    memset(&sub, 0, sizeof sub);
    sub.kind = SEL_MSG_CMD;
    sub.argc = 1;
    sub.args[0].type = SEL_ARG_STR;
    if (l.kind == SEL_SHARE_SONG) {
        if (!sel_share_song_open_path(&l, open_path, sizeof open_path)) {
            sel_engine_report_error(e, "bad_link", "OPEN");
            return 0;
        }
        e->q_playing = 0;
        return begin_song(e, SEL_BEGIN_OPEN, open_path, l.has_sub ? l.sub : SEL_SUBSONG_DEFAULT,
                          l.has_t ? (l.t_ms > 4000000u ? 4000000u : l.t_ms) : 0);
    }
    if (l.kind == SEL_SHARE_VIEW) {
        sub.id = SEL_CMD_PLAY_QUERY;
        sub.args[0].v.s = l.path;
        cmd_PLAY_QUERY(e, &sub);
        return 1;
    }
    if (strcmp(l.source, "local") != 0) { /* only local playlist files can be loaded without the library */
        sel_engine_report_error(e, "no_such_playlist", "OPEN");
        return 0;
    }
    sub.id = SEL_CMD_PLAYLIST_LOAD;
    sub.argc = 2;
    sub.args[0].v.s = l.path;
    sub.args[1].type = SEL_ARG_STR;
    sub.args[1].v.s = "replace";
    cmd_PLAYLIST_LOAD(e, &sub);
    return 1;
}

static void share_answer(sel_engine* e, const sel_share_link* l, const char* key) {
    char text[SEL_STICKER_VALUE_MAX], dev[SEL_STICKER_VALUE_MAX];
    if (!sel_share_format(l, text, sizeof text) || !sel_share_format_devilbox(l, dev, sizeof dev)) {
        sel_engine_report_error(e, "range", "SHARE");
        return;
    }
    e->links_made++;
    sticker_answer(e, key, "share", text, 1);
    sticker_answer(e, key, "share_devilbox", dev, 1);
}

static void cmd_SHARE(sel_engine* e, const sel_message* m) {
    const char* what = m->args[0].v.s;
    sel_share_link l;
    const sel_slot* cur = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];

    memset(&l, 0, sizeof l);
    if (strcmp(what, "playlist") == 0 || strcmp(what, "view") == 0) {
        int view = what[0] == 'v';
        if (m->argc < 2 || (!view && !sel_share_key_split(m->args[1].v.s, l.source, sizeof l.source, l.path, sizeof l.path))) {
            sel_engine_report_error(e, "range", "SHARE");
            return;
        }
        l.kind = view ? SEL_SHARE_VIEW : SEL_SHARE_PLAYLIST;
        if (view) snprintf(l.path, sizeof l.path, "%s", m->args[1].v.s);
        share_answer(e, &l, what);
        return;
    }
    if (strcmp(what, "song") != 0 && strcmp(what, "position") != 0) {
        sel_engine_report_error(e, "range", "SHARE");
        return;
    }
    if (cur == NULL || e->hist_key[0] == '\0') {
        sel_engine_report_error(e, "no_song", "SHARE");
        return;
    }
    l.kind = SEL_SHARE_SONG;
    if (!sel_share_key_split(e->hist_key, l.source, sizeof l.source, l.path, sizeof l.path)) {
        sel_engine_report_error(e, "no_song", "SHARE");
        return;
    }
    if (cur->subsong != SEL_SUBSONG_DEFAULT && cur->subsong > 0) {
        l.has_sub = 1;
        l.sub = cur->subsong;
    }
    if (what[0] == 'p' && position_ms(e) > 0) {
        l.has_t = 1;
        l.t_ms = position_ms(e);
    }
    share_answer(e, &l, e->hist_key);
}

/* The sticker key of a command: the canonical song key of its first argument (I211), so a plain path and its
 * "local:" key address the same stickers. 0 (error reported) when the key does not fit. */
static int sticker_key(sel_engine* e, const sel_message* m, const char* cmd, char* key, size_t cap) {
    if (sel_song_key_of(m->args[0].v.s, key, cap)) return 1;
    sel_engine_report_error(e, "range", cmd);
    return 0;
}

/* RADIO-OFFLINE-VISIBLE-8C4F (Johan 2026-12-07): read_song reports each station open here; SEL_OFFLINE_FAILS failed opens in a row list the
 * station as Offline, one working open clears it. Only stream opens count (a URL or a radiobrowser: station key; a fetch dropped for a newer
 * STOP or OPEN does not); a decoder failure after the stream opened is not a dead link. The count is a sticker, written off the pump. */
static void wq_play_result_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_play_result(lib, op->s[0], op->s[1][0] == '1');
}

static void wq_play_result_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc == 2) panel_reload(e); /* the key turned Offline or back: the lists show it */
}

static void play_result_post(sel_engine* e, const char* key, int ok) {
    char k[SEL_STREAM_URL_MAX];
    if (e->lib == NULL || key == NULL || !(sel_stream_is_url(key) || strncmp(key, "radiobrowser:", 13) == 0)) return;
    if (sel_song_key_of(key, k, sizeof k) <= 0) return;
    if (wq_new(e, wq_play_result_run, wq_play_result_done, k, ok ? "1" : "0", NULL) != NULL) wq_submit(e);
}

static void wq_sticker_set_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_sticker_set(lib, op->s[0], op->s[1], op->s[2]);
}

static void wq_sticker_set_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc) panel_reload(e);
    else sel_engine_report_error(e, "library_failed", "STICKER_SET");
}

static void cmd_STICKER_SET(sel_engine* e, const sel_message* m) {
    char key[SEL_DEFERRED_PATH_MAX + 8];
    if (sticker_ready(e, "STICKER_SET") && sticker_key(e, m, "STICKER_SET", key, sizeof key)) {
        if (wq_new(e, wq_sticker_set_run, wq_sticker_set_done, key, m->args[1].v.s, m->args[2].v.s) == NULL) {
            sel_engine_report_error(e, "library_busy", "STICKER_SET");
        } else {
            wq_submit(e);
        }
    }
}

/* I906g: STICKER_GET and STICKER_LIST read on the job thread through the write queue (in order behind earlier sticker writes) and answer
 * from the done callback on the pump; s[2] is a scratch region of the op's own buffer that the read thread fills. */
enum { SEL_STICKER_LIST_BUF = 2048 };

static void wq_sticker_get_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_sticker_get(lib, op->s[0], op->s[1], (char*)op->s[2], SEL_STICKER_VALUE_MAX);
}

static void wq_sticker_get_done(sel_engine* e, sel_wq_op* op) {
    if (!op->rc) sel_engine_report_error(e, "no_such_sticker", op->s[1]);
    else sticker_answer(e, op->s[0], op->s[1], op->s[2], 1);
}

static void cmd_STICKER_GET(sel_engine* e, const sel_message* m) {
    char scratch[SEL_STICKER_VALUE_MAX];
    char key[SEL_DEFERRED_PATH_MAX + 8];
    if (!sticker_ready(e, "STICKER_GET") || !sticker_key(e, m, "STICKER_GET", key, sizeof key)) return;
    memset(scratch, 'x', sizeof scratch - 1u);
    scratch[sizeof scratch - 1u] = '\0';
    if (wq_new(e, wq_sticker_get_run, wq_sticker_get_done, key, m->args[1].v.s, scratch) == NULL) {
        sel_engine_report_error(e, "library_busy", "STICKER_GET");
    } else {
        wq_submit(e);
    }
}

static void wq_sticker_del_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_sticker_del(lib, op->s[0], op->s[1]);
}

static void wq_sticker_del_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc) panel_reload(e);
    else sel_engine_report_error(e, "no_such_sticker", op->s[1]);
}

static void cmd_STICKER_DEL(sel_engine* e, const sel_message* m) {
    char key[SEL_DEFERRED_PATH_MAX + 8];
    if (sticker_ready(e, "STICKER_DEL") && sticker_key(e, m, "STICKER_DEL", key, sizeof key)) {
        if (wq_new(e, wq_sticker_del_run, wq_sticker_del_done, key, m->args[1].v.s, NULL) == NULL) {
            sel_engine_report_error(e, "library_busy", "STICKER_DEL");
        } else {
            wq_submit(e);
        }
    }
}

/* I285n2g: SOURCE_LINK <file key> <url> links a local song with its online song (design 2026-11-25-i285n2 section 6): the URL maps
 * to an online key, sticker `origin` on the file key holds it (the store also drops the cached meta key, so the cover follows the
 * origin), and the merge op folds an existing online row into the file row (file wins). SOURCE_UNLINK <file key> drops the link. */
static void wq_link_run(sel_library* lib, sel_wq_op* op) {
    op->rc = 0;
    if (sel_library_sticker_set(lib, op->s[0], "origin", op->s[1])) wq_merge_origin_run(lib, op);
}

static void wq_link_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc == 0) {
        sel_engine_report_error(e, "link_failed", "SOURCE_LINK");
        return;
    }
    if (op->rc > 1 && e->save_pairs < 4u) { /* merged: queue keys of the online row move to the file like a save (D7) */
        snprintf(e->save_origin[e->save_pairs], sizeof e->save_origin[0], "%s", op->s[1]);
        snprintf(e->save_file[e->save_pairs], sizeof e->save_file[0], "%s", op->s[0]);
        e->save_pairs++;
    }
    wq_merge_origin_done(e, op);
    emit_log(e, "linked", op->s[0]);
    panel_reload(e);
}

static void cmd_SOURCE_LINK(sel_engine* e, const sel_message* m) {
    char key[SEL_DEFERRED_PATH_MAX + 8];
    char online[SEL_DEFERRED_PATH_MAX];
    if (!sticker_ready(e, "SOURCE_LINK") || !sticker_key(e, m, "SOURCE_LINK", key, sizeof key)) return;
    if (strncmp(key, "local:", 6) != 0) {
        sel_engine_report_error(e, "link_failed", "not a local song");
        return;
    }
    if (m->args[1].v.s == NULL || !sel_song_key_of_url(m->args[1].v.s, online, sizeof online) || !origin_site_key(online)) {
        sel_engine_report_error(e, "link_failed", "not an online song URL");
        return;
    }
    if (wq_new(e, wq_link_run, wq_link_done, key, online, NULL) == NULL) {
        sel_engine_report_error(e, "library_busy", "SOURCE_LINK");
    } else {
        wq_submit(e);
    }
}

static void cmd_SOURCE_UNLINK(sel_engine* e, const sel_message* m) {
    char key[SEL_DEFERRED_PATH_MAX + 8];
    if (!sticker_ready(e, "SOURCE_UNLINK") || !sticker_key(e, m, "SOURCE_UNLINK", key, sizeof key)) return;
    if (wq_new(e, wq_sticker_del_run, wq_sticker_del_done, key, "origin", NULL) == NULL) {
        sel_engine_report_error(e, "library_busy", "SOURCE_UNLINK");
    } else {
        wq_submit(e);
    }
}

/* STICKER_LIST key: one answer per sticker in name order (the first SEL_STICKER_ANSWERS of them); SRC_COUNT is
 * the number of stickers the key has. No stickers: no answer. */
static void wq_sticker_list_run(sel_library* lib, sel_wq_op* op) {
    uint32_t rows = 0;
    ((char*)op->s[1])[0] = '\0';
    op->rc = sel_library_sticker_list(lib, op->s[0], (char*)op->s[1], SEL_STICKER_LIST_BUF, &rows);
    op->u1 = rows;
}

static void wq_sticker_list_done(sel_engine* e, sel_wq_op* op) {
    const char* p = op->s[1];
    uint32_t n = 0;
    if (!op->rc) {
        sel_engine_report_error(e, "library_failed", "STICKER_LIST");
        return;
    }
    while (*p != '\0' && n < SEL_STICKER_ANSWERS) {
        const char* value = p + strlen(p) + 1;
        sticker_answer(e, op->s[0], p, value, op->u1);
        p = value + strlen(value) + 1;
        n++;
    }
}

static void cmd_STICKER_LIST(sel_engine* e, const sel_message* m) {
    static char scratch[SEL_STICKER_LIST_BUF]; /* only filler: wq_new copies it into the op's buffer */
    char key[SEL_DEFERRED_PATH_MAX + 8];
    if (!sticker_ready(e, "STICKER_LIST") || !sticker_key(e, m, "STICKER_LIST", key, sizeof key)) return;
    if (scratch[0] == '\0') memset(scratch, 'x', sizeof scratch - 1u);
    if (wq_new(e, wq_sticker_list_run, wq_sticker_list_done, key, scratch, NULL) == NULL) {
        sel_engine_report_error(e, "library_busy", "STICKER_LIST");
    } else {
        wq_submit(e);
    }
}

/* I178 folder tree (design doc 9c): the library answers a refusal with a code; map it to the error text. */
static void folder_report(sel_engine* e, int code, const char* who) {
    static const char* const names[] = {"library_failed", "no_such_folder", "folder_cycle", "folder_not_empty",
                                        "no_such_playlist", "library_failed"};
    sel_engine_report_error(e, names[code >= 0 && code <= SEL_FOLDER_ERR_FAILED ? code : SEL_FOLDER_ERR_FAILED], who);
}

static int folder_ready(sel_engine* e, const char* who) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", who);
        return 0;
    }
    e->folder_ops++;
    return 1;
}

/* I829: VIEW_SOURCE folders and every folder edit post the tree read (folders_reload_posted); never a library request on the pump. */
static void folders_read_run(sel_engine* e) {
    e->rd_fold_text[0] = '\0';
    e->rd_fold_lines = 0;
    if (sel_library_folder_tree(e->lib, e->rd_fold_text, sizeof e->rd_fold_text, &e->rd_fold_lines) != SEL_FOLDER_OK) {
        e->rd_fold_text[0] = '\0';
    }
}

/* I191: rebuilds the rows of the home view source (recently played, jump back in, new this week) from the
 * library. Without a library the home view is empty. */
/* I1440n: the Home shelf "From DeepSID": the newest uploads and one composer among them, from the cached DeepSID list (design
 * 2026-11-16-i1440-deepsid.md 3.4). Empty (no shelf) while the list is not cached or the scrape is off: the list call then answers -1. */
typedef struct ds_home {
    char* text;
    size_t o, cap;
    uint32_t n, seen;
    char author[96];
} ds_home;

static void ds_home_row(void* ctx, const char* const* f) { /* key, name, author, player */
    ds_home* h = (ds_home*)ctx;
    h->seen++;
    if (h->n < 8u && f[0][0] != '\0' && h->o + strlen(f[0]) + strlen(f[1]) + strlen(f[2]) + 8u < h->cap) {
        h->o += (size_t)snprintf(h->text + h->o, h->cap - h->o, "S %s\t%s\x1f%s\n", f[0], f[1][0] != '\0' ? f[1] : f[0], f[2]);
        h->n++;
    }
    /* one random composer: reservoir pick over the authors seen */
    if (f[2][0] != '\0' && rand() % (int)h->seen == 0) snprintf(h->author, sizeof h->author, "%s", f[2]);
}

static void home_deepsid_shelf(sel_engine* e) {
    ds_home h;
    char canon[96];
    size_t len = strlen(e->rd_home_text);
    h.text = e->rd_home_text + len;
    h.cap = SEL_VIEW_HOME_TEXT_MAX - len;
    h.o = 0;
    h.n = h.seen = 0;
    h.author[0] = '\0';
    if (h.cap < 2048u || sel_library_deepsid_list(e->lib, "charts", "new", ds_home_row, &h) <= 0 || h.n == 0u) return;
    h.text[h.o] = '\0';
    {   /* the heading goes first: move the rows up behind it */
        static const char head[] = "H From DeepSID\n";
        if (h.o + sizeof head + 160u >= h.cap) { h.text[0] = '\0'; return; }
        memmove(h.text + sizeof head - 1u, h.text, h.o + 1u);
        memcpy(h.text, head, sizeof head - 1u);
        h.o += sizeof head - 1u;
    }
    if (h.author[0] != '\0' && sel_composer_canon(h.author, canon, sizeof canon) > 0) {
        h.o += (size_t)snprintf(h.text + h.o, h.cap - h.o, "S #%u:%s\t%s\n", (unsigned)SEL_LIB_ITEM_COMPOSER, canon, h.author);
    }
    e->rd_home_lines += h.n + 2u;
}

static void home_read_run(sel_engine* e) {
    e->rd_home_text[0] = '\0';
    e->rd_home_lines = 0;
    if (!sel_library_home_chip(e->lib, e->rd_home_chip, 10, e->rd_home_text, SEL_VIEW_HOME_TEXT_MAX, &e->rd_home_lines)) {
        e->rd_home_text[0] = '\0';
        return;
    }
    home_deepsid_shelf(e);
}

static void home_apply(sel_engine* e, const char* from);

/* I829: posts the home read (the answer lands in home_apply through lib_reads_collect); without a library the view empties now. */
static void home_reload(sel_engine* e) {
    if (e->view.htext == NULL || e->rd_home_text == NULL) {
        return;
    }
    if (e->lib == NULL) {
        home_apply(e, "");
        return;
    }
    if (lib_read_idle(&e->rd_home)) e->rd_home_chip = e->home_chip;
    lib_read_post(e, &e->rd_home, home_read_run);
}

/* The home text `from` becomes the home view source's rows. */
static void home_apply(sel_engine* e, const char* from) {
    char* text = e->view.htext;

    copy_str(text, SEL_VIEW_HOME_TEXT_MAX, from);
    e->home_rows = sel_view_set_home(&e->view, text);
    /* I678j sentinel: item shelves sent (a run of "S #<kind>:" lines under one heading). */
    {
        const char* l = text;
        int prev_item = 0;
        while (*l != '\0') {
            int item = l[0] == 'S' && l[1] == ' ' && l[2] == '#' && l[3] >= '0' && l[3] <= '9' && l[4] == ':';
            if (item && !prev_item) e->home_item_shelves++;
            prev_item = item;
            while (*l != '\0' && *l != '\n') l++;
            if (*l == '\n') l++;
        }
    }
}

/* DUI-P4-6: the search source. The last library search grouped by type (Songs, Albums, Artists) as heading rows
 * with the true distinct count in the heading and the first SEARCH_GROUP_ROWS entries of each group below it. Same
 * text format and rows as the home source. Albums and artists are distinct over the result metadata (title, artist,
 * album, duration per row); the distinct set is a fixed table, so a result with more than SEARCH_DISTINCT_MAX
 * distinct albums or artists counts only that many. */
enum { SEARCH_GROUP_ROWS = 16, SEARCH_DISTINCT_MAX = 256 };

static uint32_t search_hash(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s != '\0'; s++) {
        h = (h ^ (uint8_t)tolower((unsigned char)*s)) * 16777619u; /* I1411c: case folded, so "mortimer Twang" joins "Mortimer Twang" */
    }
    return h;
}

static int drill_format_cmp(const char* a, const char* b);

/* 8C4F: the person key of an artist (sel_person_key), the name itself when it has no letters or digits */
static void search_person(const char* v, char* out, size_t cap) {
    if (!sel_person_key(v, out, cap)) snprintf(out, cap, "%s", v);
}

/* 8C4F: a properly cased spelling: a capital, no '_' or ',' ("Allister Brimble", not "brimble_allister") */
static int search_proper(const char* v) {
    int upper = 0;
    for (; *v != '\0'; v++) {
        if (*v == '_' || *v == ',') return 0;
        if (*v >= 'A' && *v <= 'Z') upper = 1;
    }
    return upper;
}

/* Adds the artist to the set (table of offsets into qmeta, UINT32_MAX empty) by person key (8C4F: "Brimble, Allister" joins
 * "Allister Brimble"); a properly cased spelling replaces one that is not. Returns the slot + 1 when it was new, else 0. */
static uint32_t search_distinct_add(const char* meta, uint32_t* table, uint32_t* used, const char* value) {
    char key[SEL_COMPOSER_MAX], have[SEL_COMPOSER_MAX];
    uint32_t at, probes;
    search_person(value, key, sizeof key);
    at = search_hash(key) % (2u * SEARCH_DISTINCT_MAX);
    for (probes = 0; probes < 2u * SEARCH_DISTINCT_MAX; probes++, at = (at + 1u) % (2u * SEARCH_DISTINCT_MAX)) {
        if (table[at] == UINT32_MAX) {
            if (*used >= SEARCH_DISTINCT_MAX) {
                return 0;
            }
            table[at] = (uint32_t)(value - meta);
            (*used)++;
            return at + 1u;
        }
        search_person(meta + table[at], have, sizeof have);
        if (strcmp(have, key) == 0) {
            if (search_proper(value) && !search_proper(meta + table[at])) table[at] = (uint32_t)(value - meta);
            return 0;
        }
    }
    return 0;
}

/* I473: an album is its name and its artist. Same set as search_distinct_add, but the table holds result row numbers and two
 * rows are the same album when name and artist both match, so same-named albums by different artists stay two rows. */
static void search_row_album(const sel_engine* e, uint32_t i, const char** artist, const char** album) {
    const char* name = e->qmeta + e->qmeta_off[i];
    *artist = name + strlen(name) + 1u;
    *album = *artist + strlen(*artist) + 1u; /* format */
    *album += strlen(*album) + 1u;           /* duration */
    *album += strlen(*album) + 1u;           /* album */
}

static int search_distinct_album_add(const sel_engine* e, uint32_t* table, uint32_t* used, uint32_t row, const char* artist, const char* album) {
    uint32_t at = (search_hash(album) ^ (search_hash(artist) * 31u)) % (2u * SEARCH_DISTINCT_MAX);
    uint32_t probes;
    for (probes = 0; probes < 2u * SEARCH_DISTINCT_MAX; probes++, at = (at + 1u) % (2u * SEARCH_DISTINCT_MAX)) {
        if (table[at] == UINT32_MAX) {
            if (*used >= SEARCH_DISTINCT_MAX) {
                return 0;
            }
            table[at] = row;
            (*used)++;
            return 1;
        } else {
            const char *a, *b;
            search_row_album(e, table[at], &a, &b);
            if (strcmp(b, album) == 0 && strcmp(a, artist) == 0) {
                return 0;
            }
        }
    }
    return 0;
}

/* I807: which result rows the Songs group lists. The result is sorted by key, so its source prefixes come in key order
 * (asma, hippo, hvsc, ..., local, modland, ...); the first SEARCH_GROUP_ROWS rows alone were all of the first sources
 * and a big source later in key order (modland) never showed. The listed rows are taken round-robin over the sources
 * with hits, each source in key order, and returned in result order. Returns how many rows were chosen. */
enum { SEARCH_SOURCES = 16 };

static int search_same_source(const char* a, const char* b) {
    size_t i = 0;
    while (a[i] != '\0' && a[i] != ':' && a[i] == b[i]) {
        i++;
    }
    return (a[i] == ':' || a[i] == '\0') && (b[i] == ':' || b[i] == '\0');
}

static uint32_t search_pick_songs(const sel_engine* e, uint32_t* pick) {
    /* I959: keys are walked in order with pointers; sel_engine_result_key(e, i) rescans from the start of the result, so indexing every row
     * was O(n^2) (62 s on the UI thread for a 200000 song source search). */
    const char* first[SEARCH_SOURCES];
    const char* nextp[SEARCH_SOURCES];
    uint32_t next[SEARCH_SOURCES], ns = 0, n = 0, i, s, j;
    const char* key = e->res_text;
    int more = 1;
    for (i = 0; i < e->res_count && ns < SEARCH_SOURCES; i++, key += strlen(key) + 1u) {
        for (s = 0; s < ns && !search_same_source(first[s], key); s++) {
        }
        if (s == ns) {
            first[ns] = key;
            nextp[ns] = key;
            next[ns] = i;
            ns++;
        }
    }
    while (n < SEARCH_GROUP_ROWS && more) {
        more = 0;
        for (s = 0; s < ns && n < SEARCH_GROUP_ROWS; s++) {
            const char* src = first[s];
            const char* k = nextp[s];
            for (i = next[s]; i < e->res_count && !search_same_source(src, k); i++) {
                k += strlen(k) + 1u;
            }
            if (i >= e->res_count) {
                next[s] = e->res_count;
                continue;
            }
            pick[n++] = i;
            next[s] = i + 1u;
            nextp[s] = k + strlen(k) + 1u;
            more = 1;
        }
    }
    for (i = 1; i < n; i++) { /* result order */
        uint32_t v = pick[i];
        for (j = i; j > 0 && pick[j - 1u] > v; j--) {
            pick[j] = pick[j - 1u];
        }
        pick[j] = v;
    }
    return n;
}

/* I1019b: one "H From <name> (n)" section per source of the current query, after the library groups. The rows are the source's hits
 * as keyed song rows ("S <source:path>\t<title>  <artist>", the key VIEW_ACTIVATE plays and search_pin finds) or one keyless state
 * row: Searching (queued or running), Could not reach <name> (failed), No results (done, no hits). A row that does not fit the text
 * buffer is left out whole. I285d: each source's hit rows get a fair share of the text still free (free / sources left), so 40 long
 * hits from early sources can no longer fill the buffer and drop the heading of a later source (YouTube vanished from the fan-out).
 * The heading keeps the true count. Returns the new text length. */
static size_t search_reload_sources(const sel_engine* e, char* text, size_t o, size_t cap) {
    uint32_t b, i;

    for (b = 0; b < e->search_buckets; b++) {
        size_t lim = o + (cap - o) / (e->search_buckets - b);
        const char* id = e->search_bucket[b].id;
        const sel_source* src = sel_source_find(id);
        const char* name = src != NULL && src->name != NULL ? src->name : id;
        int state = e->search_bucket[b].held ? SEARCH_DONE : e->search_bucket[b].state; /* I1091: a held answer draws as landed */
        uint32_t n = search_bucket_shown(&e->search_bucket[b]);
        int w = snprintf(text + o, cap - o, "H From %s (%u)\n", name, (unsigned)n);

        if (w < 0 || (size_t)w >= cap - o) {
            break;
        }
        o += (size_t)w;
        if (state == SEARCH_NOT_SYNCED) { /* I1053b: a state row plus a keyed row the UI draws as the Sync button (key sync:<id>) */
            w = snprintf(text + o, cap - o, "S Not synced yet\nS sync:%s\tSync\n", id);
        } else if (state != SEARCH_DONE) {
            w = snprintf(text + o, cap - o, state == SEARCH_FAILED ? "S Could not reach %s\n" : "S Searching\n", name);
        } else if (n == 0u) {
            w = snprintf(text + o, cap - o, "S No results\n");
        } else {
            w = 0;
        }
        if (w > 0 && (size_t)w < cap - o) {
            o += (size_t)w;
        }
        for (i = 0; i < n; i++) {
            const sel_search_hit* h = &e->search_bucket[b].hit[i];

            w = snprintf(text + o, cap - o, "S %s\t%s\x1f%s\n", h->key, h->title, h->artist);
            if (w < 0 || (size_t)w >= cap - o || o + (size_t)w > lim) {
                break;
            }
            o += (size_t)w;
        }
    }
    return o;
}

/* I1481: 1 when a search can only come back empty because nothing is synced: the library holds no songs, the query found none and no
 * source answered with hits. The search page then says why and offers Add Folder and Sync Sources (keys SEL_UIM_SEARCH_ACT_*). */
static int search_nothing_synced(const sel_engine* e) {
    uint32_t b;
    if (e->rdt_rc != SEL_FOLDER_OK || e->rdt_total != 0u || e->res_count != 0u) {
        return 0;
    }
    for (b = 0; b < e->search_buckets; b++) {
        if (search_bucket_shown(&e->search_bucket[b]) != 0u || (!e->search_bucket[b].held && (e->search_bucket[b].state == SEARCH_QUEUED || e->search_bucket[b].state == SEARCH_RUNNING))) {
            return 0; /* hits, or a source still searching: not yet */
        }
    }
    return 1;
}

static void search_reload(sel_engine* e) {
    char* text = e->view.htext;
    uint32_t albums[2u * SEARCH_DISTINCT_MAX], artists[2u * SEARCH_DISTINCT_MAX];
    uint32_t n_album = 0, n_artist = 0, i, listed_album = 0, listed_artist = 0;
    uint32_t art_slot[SEARCH_GROUP_ROWS]; /* 8C4F: the listed artists, slots of artists[] in first-seen order */
    size_t cap = SEL_VIEW_HOME_TEXT_MAX, o = 0;
    char alb[SEL_VIEW_HOME_TEXT_MAX / 8], art[SEL_VIEW_HOME_TEXT_MAX / 8];
    size_t la = 0, lr = 0;
    uint32_t pick[SEARCH_GROUP_ROWS], n_pick, at_pick = 0;
    const char* key;
    if (text == NULL) {
        return;
    }
    n_pick = search_pick_songs(e, pick);
    for (i = 0; i < 2u * SEARCH_DISTINCT_MAX; i++) {
        albums[i] = artists[i] = UINT32_MAX;
    }
    alb[0] = art[0] = '\0';
    o += (size_t)snprintf(text + o, cap - o, e->res_truncated && e->res_count > 0 ? "H Songs (%u, more available: type more letters)\n" : "H Songs (%u)\n",
                          (unsigned)e->res_count);
    for (i = 0, key = e->res_text; i < e->res_count; i++, key += strlen(key) + 1u) { /* I959: in-order walk, not O(n^2) result_key(i) */
        const char* name = "";
        const char* artist = "";
        const char* album = "";
        const char* aid = "";
        if (i < e->qmeta_rows && e->qmeta_off[i] != UINT32_MAX) {
            name = e->qmeta + e->qmeta_off[i];
            artist = name + strlen(name) + 1u;
            album = artist + strlen(artist) + 1u; /* format */
            album += strlen(album) + 1u;           /* duration */
            album += strlen(album) + 1u;           /* album */
            aid = album + strlen(album) + 1u;      /* copies */
            aid += strlen(aid) + 1u;               /* albums.id */
        }
        int listed = at_pick < n_pick && pick[at_pick] == i;
        at_pick += (uint32_t)listed;
        if (listed && key != NULL && o + strlen(key) + strlen(name) + strlen(artist) + 8u < cap / 2u) {
            o += (size_t)snprintf(text + o, cap - o, "S %s\t%s\x1f%s\n", key, name, artist);
        }
        if (album[0] != '\0' && search_distinct_album_add(e, albums, &n_album, i, artist, album) && listed_album < SEARCH_GROUP_ROWS &&
            la + 2u * strlen(album) + 2u * strlen(artist) + 32u < sizeof alb) {
            /* I473: the key carries the artist after 0x1f, like a Home shelf album key (I471); I1408: then 0x1e and albums.id, so a click opens the album page */
            la += (size_t)snprintf(alb + la, sizeof alb - la, "S @%s%s%s%s%s\t%s\x1f%s\n", album, artist[0] != '\0' ? "\x1f" : "", artist,
                                   aid[0] != '\0' ? "\x1e" : "", aid, album, artist);
            listed_album++;
        }
        if (artist[0] != '\0') {
            uint32_t slot = search_distinct_add(e->qmeta, artists, &n_artist, artist);
            if (slot != 0u && listed_artist < SEARCH_GROUP_ROWS) art_slot[listed_artist++] = slot - 1u;
        }
    }
    for (i = 0; i < listed_artist; i++) { /* 8C4F: listed after the scan, so each row shows its person's best spelling */
        const char* best = e->qmeta + artists[art_slot[i]];
        if (lr + strlen(best) + 8u < sizeof art) lr += (size_t)snprintf(art + lr, sizeof art - lr, "S %s\n", best);
    }
    o += (size_t)snprintf(text + o, cap - o, "H Albums (%u)\n", (unsigned)n_album);
    if (o + la < cap) {
        memcpy(text + o, alb, la);
        o += la;
    }
    o += (size_t)snprintf(text + o, cap - o, "H Artists (%u)\n", (unsigned)n_artist);
    if (o + lr < cap) {
        memcpy(text + o, art, lr);
        o += lr;
    }
    if (search_nothing_synced(e)) {
        o += (size_t)snprintf(text + o, cap - o, "H Nothing synced yet\nS Add a folder or sync a source to search it.\nS %s\tAdd Folder\nS %s\tSync Sources\n",
                              SEL_UIM_SEARCH_ACT_ADD_FOLDER, SEL_UIM_SEARCH_ACT_SYNC_SOURCES);
    }
    o = search_reload_sources(e, text, o, cap);
    text[o < cap ? o : cap - 1u] = '\0';
    (void)sel_view_set_home(&e->view, text);
}

/* STATS_SHOW: reads the stats screen rows from the library (the stats_* SQL views, F24) and publishes them in
 * the state; STATS_HIDE closes the screen. The text UI only renders what the views returned. */
static void stats_read_run(sel_engine* e) {
    uint32_t rows = 0;
    e->rd_stats_buf[0] = '\0';
    e->rd_stats_ok = sel_library_stats(e->lib, e->rd_stats_buf, sizeof e->rd_stats_buf, &rows);
    if (!e->rd_stats_ok) e->rd_stats_buf[0] = '\0';
}

/* I906c: posts the stats read (started after the commands of this pump, lib_reads_flush); the screen opens once lib_reads_collect applies the
 * answer, so the command thread never waits on a busy library. */
static void cmd_STATS_SHOW(sel_engine* e, const sel_message* m) {
    (void)m;
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "STATS_SHOW");
        return;
    }
    e->rd_stats_want = 1;
    e->rd_post_stats = 1;
}

/* A composer string block grows with the library: a fixed buffer cut a large library silently (I303), so the fill
 * doubles its heap block on demand. A failed allocation keeps what fits. */
typedef struct composer_fill {
    const sel_host* host;
    char* buf;
    size_t cap, used;
    uint32_t n;
} composer_fill;

/* The shared empty block ("\0\0") of a library with no composers; never freed. */
static char k_composers_empty[2];

static void composer_release(const sel_host* host, char** blk) {
    if (*blk != NULL && *blk != k_composers_empty) {
        host->mem_free(host, *blk);
    }
    *blk = NULL;
}

/* Room for `need` more bytes plus the closing NUL; 0 when the host has no memory. */
static int composer_reserve(composer_fill* f, size_t need) {
    size_t want = f->used + need + 1u, cap;
    char* nb;
    if (want <= f->cap) return 1;
    cap = f->cap ? f->cap * 2u : 1024u;
    while (cap < want) cap *= 2u;
    nb = f->host->mem_alloc(f->host, cap, SEL_MEM_FAST);
    if (nb == NULL) return 0;
    if (f->buf != NULL) {
        memcpy(nb, f->buf, f->used + 1u);
        f->host->mem_free(f->host, f->buf);
    }
    f->buf = nb;
    f->cap = cap;
    return 1;
}

static void composer_put(composer_fill* f, const char* const* parts, unsigned count) {
    size_t need = 0u, i;
    for (i = 0; i < count; i++) need += strlen(parts[i]) + 1u;
    if (!composer_reserve(f, need)) return;
    for (i = 0; i < count; i++) {
        size_t l = strlen(parts[i]) + 1u;
        memcpy(f->buf + f->used, parts[i], l);
        f->used += l;
    }
    f->buf[f->used] = '\0';
}

/* The finished block, or the shared empty one when nothing was written. */
static char* composer_take(composer_fill* f) {
    return f->buf != NULL ? f->buf : k_composers_empty;
}

/* I611: the composer list callback keeps only rows whose display text matches the COMPOSERS_VIEW filter. */
typedef struct composer_list_ctx {
    composer_fill fill;
    const char* filter;
} composer_list_ctx;

static void composer_list_row(void* ctx, const char* canon, const char* display, uint32_t songs) {
    composer_list_ctx* c = (composer_list_ctx*)ctx;
    char num[16];
    const char* parts[3];
    if (!sel_uim_lfilter_match(display, c->filter)) return;
    snprintf(num, sizeof num, "%u", (unsigned)songs);
    parts[0] = canon;
    parts[1] = display;
    parts[2] = num;
    composer_put(&c->fill, parts, 3);
}

typedef struct composer_row_ref {
    const char *canon, *display;
    uint32_t songs;
} composer_row_ref;

/* I611: the sort of the Library page rows, by the shared Your Library model: Recents keeps the library order, Recently added
 * puts the composers with more songs first (a composer has no date), Alphabetical and Creator compare the display text. A stable
 * binary insertion keeps equal rows in library order. Rewrites *blk; on a failed allocation the unsorted block stays. */
static void composer_sort_block(const sel_host* host, char** blk, uint32_t sort) {
    composer_row_ref* a;
    composer_fill out;
    const char* p;
    uint32_t n = 0, i, cnt = 0;
    if (sort == SEL_UIM_LSORT_RECENTS || *blk == NULL || *blk == k_composers_empty) return;
    for (p = *blk; *p != '\0'; cnt++) {
        p += strlen(p) + 1u;
        p += strlen(p) + 1u;
        p += strlen(p) + 1u;
    }
    a = host->mem_alloc(host, (size_t)cnt * sizeof *a, SEL_MEM_FAST);
    if (a == NULL) return;
    for (p = *blk; *p != '\0';) {
        composer_row_ref r;
        uint32_t lo = 0, hi = n;
        r.canon = p;
        p += strlen(p) + 1u;
        r.display = p;
        p += strlen(p) + 1u;
        r.songs = (uint32_t)strtoul(p, NULL, 10);
        p += strlen(p) + 1u;
        while (lo < hi) {
            uint32_t mid = (lo + hi) / 2u;
            if (sel_uim_lsort_cmp(sort, a[mid].display, a[mid].songs, a[mid].display, r.display, r.songs, r.display) > 0) hi = mid;
            else lo = mid + 1u;
        }
        memmove(a + lo + 1u, a + lo, (size_t)(n - lo) * sizeof *a);
        a[lo] = r;
        n++;
    }
    memset(&out, 0, sizeof out);
    out.host = host;
    for (i = 0; i < n; i++) {
        char num[16];
        const char* parts[3];
        snprintf(num, sizeof num, "%u", (unsigned)a[i].songs);
        parts[0] = a[i].canon;
        parts[1] = a[i].display;
        parts[2] = num;
        composer_put(&out, parts, 3);
    }
    if (out.buf != NULL) {
        composer_release(host, blk);
        *blk = out.buf;
    }
    host->mem_free(host, a);
}

/* The composer list under the COMPOSERS_VIEW filter and sort (all composers, library order, until one is set). Returns the block. */
static char* composers_build_list(const sel_host* host, sel_library* lib, const char* filter, uint32_t sort) {
    composer_list_ctx c;
    char* blk;
    memset(&c, 0, sizeof c);
    c.fill.host = host;
    c.filter = filter;
    if (sel_library_composer_list(lib, composer_list_row, &c) < 0) {
        composer_release(host, &c.fill.buf);
    }
    blk = composer_take(&c.fill);
    composer_sort_block(host, &blk, sort);
    return blk;
}

static void composer_page_row(void* ctx, const char* key, const char* name, const char* disp) {
    composer_fill* f = (composer_fill*)ctx;
    const char* parts[2];
    (void)disp;
    parts[0] = key;
    parts[1] = name;
    composer_put(f, parts, 2);
    f->n++;
}

static void format_list_row(void* ctx, const char* format, uint32_t songs) {
    char num[16];
    const char* parts[2];
    snprintf(num, sizeof num, "%u", (unsigned)songs);
    parts[0] = format;
    parts[1] = num;
    composer_put((composer_fill*)ctx, parts, 2);
}

/* I906b: the formats read, run by lib_read_post (a thread, or inline without one). Writes only rd_fmt_blk. */
static void formats_read_run(sel_engine* e) {
    composer_fill f;
    memset(&f, 0, sizeof f);
    f.host = e->host;
    e->rd_fmt_rc = sel_library_format_list(e->lib, format_list_row, &f);
    if (e->rd_fmt_rc < 0) {
        composer_release(e->host, &f.buf);
        e->rd_fmt_blk = NULL; /* I1556: a failed read keeps the last list (lib_reads_collect) instead of publishing an empty one */
        return;
    }
    e->rd_fmt_rc = 0;
    e->rd_fmt_blk = composer_take(&f);
}

/* FORMATS_SHOW (I615c): posts the read of the song formats of the catalogue with their song counts, the data of the Browse page's
 * Formats tiles. The state carries them once lib_reads_collect applies the answer (I906b: the command thread never waits). */
static void cmd_FORMATS_SHOW(sel_engine* e, const sel_message* m) {
    (void)m;
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "FORMATS_SHOW");
        return;
    }
    e->rd_post_formats = 1; /* started after the commands of this pump (lib_reads_flush) */
}

/* I906b: the composers read. Builds the list under the request filter and sort, and with a name the drilldown page of that composer
 * (its songs and their count, from the library's composer page). Writes only rd_comp_blk and rd_comp_page_blk. */
static void composers_read_run(sel_engine* e) {
    composer_fill f;
    const char* name = e->rd_comp_want;
    e->rd_comp_blk = composers_build_list(e->host, e->lib, e->rd_comp_filter, e->rd_comp_sort);
    e->rd_comp_page_blk = NULL;
    if (name[0] != '\0') {
        char num[16], disp[SEL_COMPOSER_MAX];
        const char* parts[3];
        composer_fill p;
        memset(&p, 0, sizeof p);
        p.host = e->host;
        sel_library_composer_page(e->lib, name, composer_page_row, &p);
        if (p.n > 0) {
            const char* r;
            snprintf(disp, sizeof disp, "%s", name);
            for (r = e->rd_comp_blk; *r != '\0'; r += strlen(r) + 1u) { /* the library's own display text for this canon */
                const char* shown = r + strlen(r) + 1u;
                if (strcmp(r, name) == 0) {
                    snprintf(disp, sizeof disp, "%s", shown);
                    break;
                }
                r = shown + strlen(shown) + 1u; /* skip display; the loop step skips the count */
            }
            snprintf(num, sizeof num, "%u", (unsigned)p.n);
            parts[0] = name; /* the canon first: a refresh re-issues COMPOSERS_SHOW with it (I302) */
            parts[1] = disp;
            parts[2] = num;
            memset(&f, 0, sizeof f);
            f.host = e->host;
            composer_put(&f, parts, 3);
            if (f.buf != NULL && composer_reserve(&f, p.used)) {
                memcpy(f.buf + f.used, p.buf, p.used + 1u);
                e->rd_comp_page_blk = f.buf;
            } else {
                composer_release(e->host, &f.buf);
            }
        }
        composer_release(e->host, &p.buf);
    }
}

/* I1522-PARTY: one party row of the top parties read: party, year, song count. */
static void party_list_row(void* ctx, const char* party, const char* year, uint32_t songs) {
    char num[16];
    const char* parts[3];
    snprintf(num, sizeof num, "%u", (unsigned)songs);
    parts[0] = party;
    parts[1] = year;
    parts[2] = num;
    composer_put((composer_fill*)ctx, parts, 3);
}

/* I1522-SHELVES: the top composers read: the whole composer list, most songs first (the Recently added sort of a composer, I611), cut
 * after SEL_TOP_COMPOSERS rows. No filter, no view: the TV Browse shelf reads it without opening the Library page. Writes only rd_top_blk. */
static void top_composers_read_run(sel_engine* e) {
    char* p = composers_build_list(e->host, e->lib, "", SEL_UIM_LSORT_ADDED);
    e->rd_top_blk = p;
    if (p != NULL) {
        uint32_t n, k;
        for (n = 0; *p != '\0' && n < SEL_TOP_COMPOSERS; n++) {
            for (k = 0; k < 3u; k++) p += strlen(p) + 1u;
        }
        if (*p != '\0') *p = '\0'; /* the list end; k_composers_empty is "" already and never written */
    }
    {
        composer_fill f;
        memset(&f, 0, sizeof f);
        f.host = e->host;
        if (sel_library_party_list(e->lib, SEL_TOP_PARTIES, party_list_row, &f) < 0) composer_release(e->host, &f.buf);
        e->rd_party_blk = composer_take(&f);
    }
}

/* Starts the composers read with the newest request: the request fields change only while no read runs (the thread reads them). */
static void composers_post(sel_engine* e) {
    if (lib_read_idle(&e->rd_composers)) {
        copy_str(e->rd_comp_want, sizeof e->rd_comp_want, e->rd_comp_next_want);
        copy_str(e->rd_comp_filter, sizeof e->rd_comp_filter, e->rd_comp_next_filter);
        e->rd_comp_sort = e->rd_comp_next_sort;
    }
    lib_read_post(e, &e->rd_composers, composers_read_run);
}

/* COMPOSERS_SHOW [name]: opens the Library page (DUI-P4-3): every composer with its song count, and with a name the
 * drilldown page of that composer. Posts the read (I906b); the state carries the answer once lib_reads_collect applies it. */
static void cmd_COMPOSERS_SHOW(sel_engine* e, const sel_message* m) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "COMPOSERS_SHOW");
        return;
    }
    e->composer_queries++;
    copy_str(e->rd_comp_next_want, sizeof e->rd_comp_next_want, m->argc > 0 ? m->args[0].v.s : "");
    copy_str(e->rd_comp_next_filter, sizeof e->rd_comp_next_filter, e->composer_filter);
    e->rd_comp_next_sort = e->composer_sort;
    composer_release(e->host, &e->composer_page);
    e->rd_post_composers = 1;
    e->composers_open = 1;
}

/* COMPOSERS_VIEW filter sort (I611): the Library page's tools row. The text filter and the sort (0 Recents, 1 Recently added,
 * 2 Alphabetical, 3 Creator) stay with the engine and apply to every later COMPOSERS_SHOW; an open page is rebuilt now. */
static void cmd_COMPOSERS_VIEW(sel_engine* e, const sel_message* m) {
    uint32_t sort = (uint32_t)m->args[1].v.u;
    snprintf(e->composer_filter, sizeof e->composer_filter, "%s", m->args[0].v.s);
    e->composer_sort = sort < SEL_UIM_LSORTS ? sort : 0u;
    e->composer_views++;
    if (e->composers_open && e->lib != NULL) {
        e->composer_queries++;
        copy_str(e->rd_comp_next_filter, sizeof e->rd_comp_next_filter, e->composer_filter);
        e->rd_comp_next_sort = e->composer_sort;
        e->rd_post_composers = 1;
    }
}

static void cmd_COMPOSERS_HIDE(sel_engine* e, const sel_message* m) {
    (void)m;
    e->composers_open = 0;
}

static void cmd_STATS_HIDE(sel_engine* e, const sel_message* m) {
    (void)m;
    e->rd_stats_want = 0; /* a read in flight lands unused */
    e->stats_open = 0;
}

/* FOLDER_ADD name [parent]: creates the folder (parent 0 or absent = root); the answer carries the new id. */
static void wq_folder_add_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_folder_add(lib, op->s[0], op->u1, &op->id);
}

static void wq_folder_add_done(sel_engine* e, sel_wq_op* op) {
    char text[16];
    if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "FOLDER_ADD");
        return;
    }
    snprintf(text, sizeof text, "%u", (unsigned)op->id);
    folders_reload_posted(e);
    sticker_answer(e, "folder", op->s[0], text, op->id);
}

/* I906f (all folder and playlist writes below): the library call runs on the writer thread, the report or reload in wq_folder_done. */
static void cmd_FOLDER_ADD(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "FOLDER_ADD")) return;
    op = wq_new(e, wq_folder_add_run, wq_folder_add_done, m->args[0].v.s, NULL, NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "FOLDER_ADD");
        return;
    }
    op->u1 = m->argc > 1 ? (uint32_t)m->args[1].v.u : 0u;
    wq_submit(e);
}

static void wq_folder_move_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_folder_move(lib, op->u1, op->u2);
}

static void cmd_FOLDER_MOVE(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "FOLDER_MOVE")) return;
    op = wq_new(e, wq_folder_move_run, wq_folder_done, NULL, NULL, "FOLDER_MOVE");
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "FOLDER_MOVE");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    op->u2 = (uint32_t)m->args[1].v.u;
    wq_submit(e);
}

static void wq_folder_del_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_folder_del(lib, op->u1);
}

static void cmd_FOLDER_DEL(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "FOLDER_DEL")) return;
    op = wq_new(e, wq_folder_del_run, wq_folder_done, NULL, NULL, "FOLDER_DEL");
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "FOLDER_DEL");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    wq_submit(e);
}

static void wq_playlist_move_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_playlist_move(lib, op->u1, op->u2);
}

static void cmd_PLAYLIST_MOVE(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_MOVE")) return;
    op = wq_new(e, wq_playlist_move_run, wq_folder_done, NULL, NULL, "PLAYLIST_MOVE");
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_MOVE");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    op->u2 = (uint32_t)m->args[1].v.u;
    wq_submit(e);
}

/* PLAYLIST_CREATE name [folder] (I178a): saves the queue, in order, as a library DB playlist (folder 0 or absent
 * = root). Dividers are skipped; the answer carries the new id. PLAYLIST_SAVE keeps writing files.
 * I948b: the library write runs on the writer thread (wq_playlist_create_run) like every other folder write. Made inline it queued behind
 * whatever the library worker was running (a slow count or title read) while the UI thread, which pumps the engine, waited. */
static void wq_playlist_create_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_playlist_add(lib, op->s[0], op->u1, op->s[1], &op->id);
}

static void wq_playlist_create_done(sel_engine* e, sel_wq_op* op) {
    char text[16];
    if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "PLAYLIST_CREATE");
        return;
    }
    snprintf(text, sizeof text, "%u", (unsigned)op->id);
    folders_reload_posted(e);
    sticker_answer(e, "playlist", op->s[0], text, op->id);
}

static void cmd_PLAYLIST_CREATE(sel_engine* e, const sel_message* m) {
    uint32_t i;
    size_t used = 0, cap = e->queue.text_bytes + 16u;
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_CREATE")) return;
    e->pl_text[0] = '\0';
    for (i = 0; i < e->queue.count; i++) {
        const char* key;
        size_t len;
        if ((e->queue.entries[i].flags & SEL_QUEUE_FLAG_DIVIDER) != 0) continue;
        key = sel_queue_path(&e->queue, i);
        len = strlen(key);
        if (used + len + 2u > cap) {
            sel_engine_report_error(e, "queue_full", "PLAYLIST_CREATE");
            return;
        }
        memcpy(e->pl_text + used, key, len);
        e->pl_text[used + len] = '\n';
        used += len + 1u;
        e->pl_text[used] = '\0';
    }
    op = wq_new(e, wq_playlist_create_run, wq_playlist_create_done, m->args[0].v.s, e->pl_text, NULL); /* copies the queue text */
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_CREATE");
        return;
    }
    op->u1 = m->argc > 1 ? (uint32_t)m->args[1].v.u : 0u;
    wq_submit(e);
}

/* STREAM_ADD url (I725a): saves a stream URL (a .pls / .m3u playlist URL stays as typed and is resolved when it plays)
 * in the saved playlist named "Streams", created on first use; a URL already in it is not added twice. The saved list
 * is an ordinary playlist, so it shows in Your Library, plays through PLAYLIST_PLAY and survives a restart. */
/* I951: the "Streams" lookup, the create and the add run on the writer thread (wq_stream_add_run); the command thread only validates and queues.
 * op->rc: SEL_FOLDER_OK, a folder error, or STREAM_ADD_NOMEM. */
enum { STREAM_ADD_NOMEM = 1000 };

static void wq_stream_add_run(sel_library* lib, sel_wq_op* op) {
    static const char list_name[] = "Streams";
    uint32_t id = 0;
    if (sel_library_playlist_named(lib, list_name, &id) < 0) {
        op->rc = STREAM_ADD_NOMEM;
        return;
    }
    op->rc = SEL_FOLDER_OK;
    if (id == 0u) op->rc = sel_library_playlist_add(lib, list_name, 0u, "", &id);
    if (op->rc == SEL_FOLDER_OK) op->rc = sel_library_playlist_add_song(lib, id, op->s[0]);
}

static void wq_stream_add_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc == STREAM_ADD_NOMEM) {
        sel_engine_report_error(e, "out_of_memory", "STREAM_ADD");
    } else if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "STREAM_ADD");
    } else {
        e->stream_adds++;
        folders_reload_posted(e);
    }
}

static void cmd_STREAM_ADD(sel_engine* e, const sel_message* m) {
    const char* url = m->args[0].v.s;
    sel_wq_op* op;
    if (!folder_ready(e, "STREAM_ADD")) return;
    if (!sel_stream_is_url(url)) {
        sel_engine_report_error(e, "range", "STREAM_ADD");
        return;
    }
    op = wq_new(e, wq_stream_add_run, wq_stream_add_done, url, NULL, NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "STREAM_ADD");
        return;
    }
    wq_submit(e);
}

/* PLAYLIST_ADD_SONG id path (I241): appends one song to a saved playlist. */
static void wq_playlist_add_song_run(sel_library* lib, sel_wq_op* op) {
    if (op->u1 == 0u) { /* playlist 0: a new, empty playlist named s[1] (the name dialog's text, else "New Playlist") gets the song */
        op->rc = sel_library_playlist_add(lib, op->s[1], 0u, "", &op->u1);
        if (op->rc != SEL_FOLDER_OK) return;
    }
    op->rc = sel_library_playlist_add_song(lib, op->u1, op->s[0]);
}

static void wq_playlist_add_song_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "PLAYLIST_ADD_SONG");
    } else {
        search_pin(e, op->s[0], 1);
        folders_reload_posted(e);
    }
}

static void cmd_PLAYLIST_ADD_SONG(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_ADD_SONG")) return;
    if (expand_hit(e, m->args[1].v.s, 0)) return; /* I285k step 2: a playlist hit becomes its own playlist */
    op = wq_new(e, wq_playlist_add_song_run, wq_playlist_add_song_done, m->args[1].v.s,
                m->argc > 2 && m->args[2].v.s[0] != '\0' ? m->args[2].v.s : "New Playlist", NULL); /* PLAYLIST-NEW-NAME-8C4F: optional name */
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_ADD_SONG");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    wq_submit(e);
}

/* PLAYLIST_IMPORT id path (I652c): parses an .m3u/.pls file with the playlist codecs and appends each song to saved playlist
 * `id` in file order, as PLAYLIST_ADD_SONG does. A local entry whose file does not exist is counted, not added; dividers are
 * skipped. The result is import_added / import_missing in the engine state and one log line. */
/* I951: the parse and the file probes stay on the command thread (no library call); the appends run on the writer thread. The resolved
 * paths travel NUL separated in op->res; u1 = playlist id, u2 = missing, n1 = added (the count that landed). */
static void wq_playlist_import_run(sel_library* lib, sel_wq_op* op) {
    const char* p;
    for (p = (const char*)op->res; *p != '\0'; p += strlen(p) + 1u) {
        op->rc = sel_library_playlist_add_song(lib, op->u1, p);
        if (op->rc != SEL_FOLDER_OK) return;
        op->n1++;
    }
    op->rc = SEL_FOLDER_OK;
}

static void wq_playlist_import_done(sel_engine* e, sel_wq_op* op) {
    char msg[64];
    if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "PLAYLIST_IMPORT");
        playlist_fail(e, SEL_PLFAIL_OTHER);
        return;
    }
    e->import_runs++;
    e->import_added = (uint32_t)op->n1;
    e->import_missing = op->u2;
    snprintf(msg, sizeof msg, "%u added, %u missing", (unsigned)op->n1, (unsigned)op->u2);
    emit_log(e, "playlist_import", msg);
    folders_reload_posted(e);
}

static void cmd_PLAYLIST_IMPORT(sel_engine* e, const sel_message* m) {
    const char* path = m->args[1].v.s;
    uint32_t id = (uint32_t)m->args[0].v.u, i, missing = 0;
    char full[SEL_DEFERRED_PATH_MAX];
    char* list = NULL;
    size_t used = 0, cap = 0;
    sel_playlist pl;
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_IMPORT")) return;
    if (!playlist_file_parse(e, path, &pl, "PLAYLIST_IMPORT")) {
        playlist_fail(e, SEL_PLFAIL_UNREADABLE);
        return;
    }
    for (i = 0; i < pl.count; i++) {
        const sel_pl_entry* pe = &pl.entries[i];
        FILE* probe;
        size_t len;
        if (pe->kind == SEL_PL_DIVIDER) continue;
        if (!playlist_resolve(full, sizeof full, path, sel_playlist_str(&pl, pe->key))) {
            missing++;
            continue;
        }
        if (strstr(full, "://") == NULL) {
            probe = fopen(full, "rb");
            if (probe == NULL) {
                missing++;
                continue;
            }
            fclose(probe);
        }
        {
            char norm[SEL_SONG_KEY_MAX];
            /* I1300: a raw URL of a known host is stored as its source key. */
            if (sel_song_key_of_url(full, norm, sizeof norm)) memcpy(full, norm, strlen(norm) + 1u);
        }
        len = strlen(full) + 1u;
        if (used + len + 1u > cap) {
            char* grown;
            cap = (used + len + 1u) * 2u;
            grown = (char*)realloc(list, cap);
            if (grown == NULL) {
                free(list);
                sel_engine_report_error(e, "no_memory", "PLAYLIST_IMPORT");
                playlist_fail(e, SEL_PLFAIL_OTHER);
                return;
            }
            list = grown;
        }
        memcpy(list + used, full, len);
        used += len;
        list[used] = '\0';
    }
    op = wq_new(e, wq_playlist_import_run, wq_playlist_import_done, NULL, NULL, NULL);
    if (op != NULL) {
        op->res = e->host->mem_alloc(e->host, used + 1u, SEL_MEM_FAST);
        if (op->res == NULL) {
            e->host->mem_free(e->host, op->buf); /* the op was not submitted: wq_op_free will not see it */
            op->buf = NULL;
            op = NULL;
        }
    }
    if (op == NULL) {
        free(list);
        sel_engine_report_error(e, "library_busy", "PLAYLIST_IMPORT");
        playlist_fail(e, SEL_PLFAIL_OTHER);
        return;
    }
    if (used > 0u) memcpy(op->res, list, used);
    ((char*)op->res)[used] = '\0';
    free(list);
    op->u1 = id;
    op->u2 = missing;
    wq_submit(e);
}

/* PLAYLIST_ADD_FOLDER id dir (I652d): scans `dir` recursively with the library's folder scan (the modules it recognises also
 * join the catalogue, as for LIBRARY_SCAN) and appends each recognised song to saved playlist `id` in path order. Asynchronous
 * like LIBRARY_SCAN: the songs are in the playlist once addf_runs moved. One at a time; while a scan or sync runs it answers
 * ERROR scan_busy. */
static void cmd_PLAYLIST_ADD_FOLDER(sel_engine* e, const sel_message* m) {
    if (!folder_ready(e, "PLAYLIST_ADD_FOLDER")) return;
    if (e->scan_running || e->sync_running || e->addf_active) {
        sel_engine_report_error(e, "scan_busy", m->args[1].v.s);
        playlist_fail(e, SEL_PLFAIL_BUSY);
        return;
    }
    e->addf_id = (uint32_t)m->args[0].v.u;
    e->addf_active = 1;
    scan_start(e, m->args[1].v.s);
    if (!e->scan_running) { /* the task could not start; scan_start reported it */
        e->addf_active = 0;
        playlist_fail(e, SEL_PLFAIL_UNREADABLE);
    }
}

#define PLAYLIST_KEYS_CAP 65536u

/* PLAYLIST_REMOVE_SONG id index (I633): drops the entry at `index` (position order) from a saved playlist. */
static void wq_playlist_remove_song_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_playlist_remove_song(lib, op->u1, op->u2);
}

static void cmd_PLAYLIST_REMOVE_SONG(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_REMOVE_SONG")) return;
    op = wq_new(e, wq_playlist_remove_song_run, wq_folder_done, NULL, NULL, "PLAYLIST_REMOVE_SONG");
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_REMOVE_SONG");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    op->u2 = (uint32_t)m->args[1].v.u;
    wq_submit(e);
}

/* Appends the songs of a saved playlist to the queue and starts the first of them (VIEW_ACTIVATE on a playlist row,
 * PLAYLIST_PLAY). */
static void wq_playlist_play_run(sel_library* lib, sel_wq_op* op) {
    char* keys = (char*)op->res; /* allocated on the pump at queue time */
    uint32_t n = 0;

    keys[0] = '\0';
    if (op->s[1][0] != '\0') { /* I1389: a source row of a playlist (hippo:<file>.prg) plays as its playlist */
        op->u1 = sel_hippo_playlist_of_key(lib, op->s[1]);
        if (op->u1 == 0u) {
            op->rc = 0;
            return;
        }
    }
    /* I1058a: a HippoPlayer list is fetched here on the worker, never on the pump (I829). A failed fetch leaves it empty and retryable. */
    op->u2 = sel_hippo_ensure_playlist(lib, op->u1) > 0 ? 1u : 0u;
    op->rc = sel_library_playlist_keys(lib, op->u1, keys, PLAYLIST_KEYS_CAP, &n) == SEL_FOLDER_OK;
}

static void wq_playlist_play_done(sel_engine* e, sel_wq_op* op) {
    uint32_t before = e->queue.count;
    const char* k;

    if (op->u2) folders_reload_posted(e); /* a HippoPlayer list was just filled: refresh the song counts */
    if (op->rc) {
        for (k = (const char*)op->res; *k != '\0'; k += strlen(k) + 1u) queue_insert(e, e->queue.count, k, op->s[0]);
    }
    if (e->queue.count > before) {
        if (op->s[1][0] == '\0' || op->s[2][0] != '\0') queue_start(e, before); /* I1389: a row added to the queue does not start */
    } else if (op->s[1][0] != '\0') sel_engine_report_error(e, "not_found", op->s[0]); /* I1389: no playlist or no songs for that row */
}

/* I906g: the key read runs on the writer thread; the queue insert and the start follow in the done callback. */
static void playlist_play_op(sel_engine* e, uint32_t id, const char* key, const char* why, int start) {
    sel_wq_op* op;

    if (e->lib == NULL) return;
    op = wq_new(e, wq_playlist_play_run, wq_playlist_play_done, why, key, start ? "start" : NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", why);
        return;
    }
    op->res = e->host->mem_alloc(e->host, PLAYLIST_KEYS_CAP, SEL_MEM_FAST);
    if (op->res == NULL) {
        e->host->mem_free(e->host, op->buf); /* not submitted: the slot is reused by the next wq_new */
        sel_engine_report_error(e, "library_busy", why);
        return;
    }
    op->u1 = id;
    wq_submit(e);
}

static void playlist_play(sel_engine* e, uint32_t id, const char* why) {
    playlist_play_op(e, id, NULL, why, 1);
}

/* I1389: 1 when `key` belongs to a SEL_SOURCE_PLAYLISTS_ONLY source: its rows are playlists (a HippoPlayer .prg), never songs
 * for a replayer. The key is then queued as its playlist (songs appended; the first one starts when `start`). */
static int playlist_key_play(sel_engine* e, const char* key, const char* why, int start) {
    const char* c = key != NULL ? strchr(key, ':') : NULL;
    char id[32];
    const sel_source* src;

    if (c == NULL || (size_t)(c - key) >= sizeof id) return 0;
    memcpy(id, key, (size_t)(c - key));
    id[c - key] = '\0';
    src = sel_source_find(id);
    if (src == NULL || (src->flags & SEL_SOURCE_PLAYLISTS_ONLY) == 0u) return 0;
    if (e->lib == NULL) sel_engine_report_error(e, "not_found", why);
    else playlist_play_op(e, 0u, key, why, start);
    return 1;
}

static void cmd_PLAYLIST_PLAY(sel_engine* e, const sel_message* m) {
    playlist_play(e, (uint32_t)m->args[0].v.u, "PLAYLIST_PLAY");
}

static void wq_playlist_rename_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_playlist_rename(lib, op->u1, op->s[0]);
}

static void cmd_PLAYLIST_RENAME(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_RENAME")) return;
    op = wq_new(e, wq_playlist_rename_run, wq_folder_done, m->args[1].v.s, NULL, "PLAYLIST_RENAME");
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_RENAME");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    wq_submit(e);
}

/* I678c: the item page of Your Library row (kind, key) was opened; Recents orders by the newer of this and the last play, in every UI. */
static void wq_touch_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_touch(lib, op->u1, op->s[0], op->n1);
}

static void wq_touch_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, "LIBRARY_TOUCH");
    else e->lib_touch_calls++;
}

static void cmd_LIBRARY_TOUCH(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "LIBRARY_TOUCH")) return;
    op = wq_new(e, wq_touch_run, wq_touch_done, m->args[1].v.s, NULL, NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "LIBRARY_TOUCH");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    op->n1 = (int64_t)time(NULL);
    wq_submit(e);
}

/* ---- I678f: the page COLLECTION_OPEN builds for an album, artist or composer (design doc section 7/8) ---- */
typedef struct coll_build {
    composer_fill rows;
    composer_fill meta; /* I994d1: title, artist, album, added, duration_ms, genre (I1392g) of every row, for the order build */
    uint32_t n;
} coll_build;

static void coll_song_row(void* ctx, const char* const* f) { /* key, name, artist, album, plays, format, added, duration_ms, genre */
    coll_build* b = (coll_build*)ctx;
    const char* parts[6];
    parts[0] = f[0];
    parts[1] = f[4];
    composer_put(&b->rows, parts, 2);
    parts[0] = f[1];
    parts[1] = f[2];
    parts[2] = f[3];
    parts[3] = f[6];
    parts[4] = f[7];
    parts[5] = f[8];
    composer_put(&b->meta, parts, 6);
    b->n++;
}

static void coll_composer_row(void* ctx, const char* key, const char* name, const char* disp) {
    coll_build* b = (coll_build*)ctx;
    const char* parts[6];
    (void)disp;
    parts[0] = key;
    parts[1] = "0";
    composer_put(&b->rows, parts, 2);
    /* I1195: the sort fields, so COLLECTION_VIEW sorts and filters this page like every song list (without them coll_titles stayed NULL
     * and a sort click posted no reorder). shortcut: title only (the composer query carries no artist, album, added or duration), extend
     * SEL_COMPOSER_NEXT when the page gets more sort keys than Title. */
    parts[0] = name;
    parts[1] = "";
    parts[2] = "";
    parts[3] = "0";
    parts[4] = "0";
    parts[5] = "";
    composer_put(&b->meta, parts, 6);
    b->n++;
}

typedef struct coll_shelf_sink {
    sel_engine_collection_row* out;
    uint32_t n, total;
} coll_shelf_sink;

static void coll_shelf_row(void* ctx, const char* const* f) { /* id, name, artist, year, songs */
    coll_shelf_sink* k = (coll_shelf_sink*)ctx;
    sel_engine_collection_row* r;
    k->total++;
    if (k->n >= SEL_COLLECTION_SHELF_MAX) return;
    r = &k->out[k->n++];
    r->id = (uint32_t)strtoul(f[0], NULL, 10);
    snprintf(r->name, sizeof r->name, "%s", f[1]);
    snprintf(r->artist, sizeof r->artist, "%s", f[2]);
    r->year = (uint32_t)strtoul(f[3], NULL, 10);
    r->songs = (uint32_t)strtoul(f[4], NULL, 10);
    snprintf(r->format, sizeof r->format, "%s", f[5]);
}

/* ---- I790: the source page drill (design doc 2026-10-22-architecture-design.md section 9b "Source page drill") ----
 * A source never builds its whole song list: the page is one windowed level (SEL_DRILL_WINDOW rows at most) of the drill. */
enum { DRILL_FORMATS_MAX = 512 };

typedef struct drill_formats {
    char name[DRILL_FORMATS_MAX][40];
    unsigned long count[DRILL_FORMATS_MAX];
    char size[DRILL_FORMATS_MAX][24];
    uint32_t family[DRILL_FORMATS_MAX];
    uint32_t n;
} drill_formats;

static void drill_group_row(void* ctx, const char* const* f) { /* name, count, size, "", "" */
    coll_build* b = (coll_build*)ctx;
    const char* parts[3];
    parts[0] = f[0];
    parts[1] = f[1];
    parts[2] = f[2];
    composer_put(&b->rows, parts, 3);
    b->n++;
}

static void drill_format_row(void* ctx, const char* const* f) {
    drill_formats* d = (drill_formats*)ctx;
    if (d->n >= (uint32_t)DRILL_FORMATS_MAX) return;
    snprintf(d->name[d->n], sizeof d->name[d->n], "%s", f[0]);
    d->count[d->n] = strtoul(f[1], NULL, 10);
    snprintf(d->size[d->n], sizeof d->size[d->n], "%s", f[2]);
    d->n++;
}

/* Case-insensitive A-Z by the raw format name (the text the drill page shows), empty names last, strcmp as the tie-break. */
static int drill_format_cmp(const char* a, const char* b) {
    if (a[0] == '\0' || b[0] == '\0') return (a[0] == '\0') - (b[0] == '\0');
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
    }
    if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
    return 0;
}

static void drill_sample_row(void* ctx, const char* const* f) {
    uint32_t* family = (uint32_t*)ctx;
    *family = sel_platform_of_name(f[0]);
}

/* One drill level from the library; every row it emits counts in the sentinels. */
static int drill_query(sel_engine* e, const char* source, uint32_t level, const char* a, const char* b, uint32_t skip,
                       sel_collection_row_fn fn, void* ctx) {
    int n = sel_library_source_drill(e->lib, source, level, a, b, skip, (uint32_t)SEL_DRILL_WINDOW, fn, ctx);
    if (n >= 0) {
        SEL_COUNT_ADD(&e->collection_queries, 1u);
        SEL_COUNT_ADD(&e->drill_rows, (uint32_t)n);
        e->coll_target->drill_rows += (uint32_t)n;
    } else {
        e->coll_read_failed = 1;
    }
    return n;
}

/* The whole format list (paged until a short page), sorted A-Z once here so every UI shows the same order (I1235). */
static void drill_formats_sorted(sel_engine* e, const char* source, drill_formats* d) {
    uint32_t i, j, skip = 0u;
    int got;
    memset(d, 0, sizeof *d);
    do {
        got = drill_query(e, source, SEL_DRILL_FORMATS, "", "", skip, drill_format_row, d);
        if (got > 0) skip += (uint32_t)got;
    } while (got >= (int)SEL_DRILL_WINDOW && d->n < (uint32_t)DRILL_FORMATS_MAX);
    for (i = 1u; i < d->n; i++) {
        for (j = i; j > 0u && drill_format_cmp(d->name[j - 1u], d->name[j]) > 0; j--) {
            char tn[40], ts[24];
            unsigned long tc = d->count[j];
            memcpy(tn, d->name[j], sizeof tn);
            memcpy(ts, d->size[j], sizeof ts);
            memcpy(d->name[j], d->name[j - 1u], sizeof tn);
            memcpy(d->size[j], d->size[j - 1u], sizeof ts);
            d->count[j] = d->count[j - 1u];
            memcpy(d->name[j - 1u], tn, sizeof tn);
            memcpy(d->size[j - 1u], ts, sizeof ts);
            d->count[j - 1u] = tc;
        }
    }
}

/* The Platforms fold: the format list (a few dozen rows) folded by family in C, one sample path per format row. */
static void drill_formats_load(sel_engine* e, const char* source, drill_formats* d) {
    uint32_t i;
    drill_formats_sorted(e, source, d);
    for (i = 0; i < d->n; i++) {
        d->family[i] = (uint32_t)SEL_PLATFORM_FAMILY_MUSIC;
        drill_query(e, source, SEL_DRILL_FORMAT_SAMPLE, d->name[i], "", 0u, drill_sample_row, &d->family[i]);
    }
}

static void drill_put_group(coll_build* b, const char* name, unsigned long count) {
    char num[24];
    const char* parts[3];
    snprintf(num, sizeof num, "%lu", count);
    parts[0] = name;
    parts[1] = num;
    parts[2] = "";
    composer_put(&b->rows, parts, 3);
    b->n++;
}

static void drill_count_row(void* ctx, const char* const* f) {
    (void)f;
    (*(unsigned long*)ctx)++;
}

static void drill_num_row(void* ctx, const char* const* f) {
    *(unsigned long*)ctx = strtoul(f[1], NULL, 10);
}

/* I1521a: the root's SEL_DRILL_FACETS rows (years, groups, albums, chips) with their distinct value counts. */
static const char* const drill_facet_names[4] = {"years", "groups", "albums", "chips"};
typedef struct drill_facets {
    unsigned long n[4];
} drill_facets;

static void drill_facet_row(void* ctx, const char* const* f) {
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        if (strcmp(f[0], drill_facet_names[i]) == 0) ((drill_facets*)ctx)->n[i] = strtoul(f[1], NULL, 10);
    }
}

/* Case-insensitive substring test for the drill find filter (same rule as the desktop find field). */
static int drill_name_has(const char* name, const char* q) {
    size_t n = strlen(q), m = strlen(name), i, j;
    for (i = 0; i + n <= m; i++) {
        for (j = 0; j < n && tolower((unsigned char)name[i + j]) == tolower((unsigned char)q[j]); j++) {
        }
        if (j == n) return 1;
    }
    return 0;
}

/* I1440m: the C64 SID pages of the source "deepsid" (design 2026-11-16-i1440-deepsid.md 3.3). Lists come from the cached DeepSID answers;
 * an uncached list queues its fetch on the job thread and the page is empty until the next open. */
typedef struct ds_sink {
    coll_build* b;
    const char* want;
    char id[24];
    char year[12]; /* I1440n: compos: the year being folded (years level) */
    unsigned long events;
} ds_sink;

/* I1440n: the charts the server serves. Top rated and most played are left out: the server answers 501 for them (no reachable source). */
static const char* const ds_chart[][2] = {{"Newest Uploads", "new"}};

static void ds_group_row(void* ctx, const char* const* f);

static void ds_year_flush(ds_sink* k) { /* compos, years level: one row per year with its event count */
    char n[24];
    const char* parts[3];
    if (k->year[0] == '\0') return;
    snprintf(n, sizeof n, "%lu", k->events);
    parts[0] = k->year, parts[1] = n, parts[2] = "";
    composer_put(&k->b->rows, parts, 3);
    k->b->n++;
}

static void ds_year_row(void* ctx, const char* const* f) { /* name, entries, year, event id: the list is ordered by year */
    ds_sink* k = (ds_sink*)ctx;
    if (strcmp(k->year, f[2]) != 0) {
        ds_year_flush(k);
        snprintf(k->year, sizeof k->year, "%s", f[2]);
        k->events = 0;
    }
    k->events++;
}

static void ds_event_row(void* ctx, const char* const* f) { /* events of the wanted year; or the id of the wanted event name when want is set with no year */
    ds_sink* k = (ds_sink*)ctx;
    if (k->year[0] != '\0') {
        if (strcmp(f[2], k->year) == 0) ds_group_row(ctx, f);
    } else if (k->want != NULL && k->id[0] == '\0' && strcmp(f[0], k->want) == 0) {
        snprintf(k->id, sizeof k->id, "%s", f[3]);
    }
}

static void ds_group_row(void* ctx, const char* const* f) { /* name, count, third column */
    ds_sink* k = (ds_sink*)ctx;
    const char* parts[3];
    parts[0] = f[0];
    parts[1] = f[1];
    parts[2] = f[2];
    composer_put(&k->b->rows, parts, 3);
    k->b->n++;
}

static void ds_tag_row(void* ctx, const char* const* f) { /* tags: the group row, and the id of the wanted name */
    ds_sink* k = (ds_sink*)ctx;
    if (k->want != NULL && k->id[0] == '\0' && strcmp(f[0], k->want) == 0) snprintf(k->id, sizeof k->id, "%s", f[3]);
    if (k->want == NULL) ds_group_row(ctx, f);
}

static void ds_song_row(void* ctx, const char* const* f) { /* key, name, author, player */
    ds_sink* k = (ds_sink*)ctx;
    const char* row[8];
    row[0] = f[0];
    row[1] = f[1][0] != '\0' ? f[1] : f[0];
    row[2] = f[2];
    row[3] = f[3];
    row[4] = "0";
    row[5] = "sid";
    row[6] = "0";
    row[7] = "0";
    coll_song_row(k->b, row);
}

static void drill_deepsid(sel_engine* e, sel_collection_page* pg, const char* kind, const char* arg, coll_build* b) {
    static const char* const coll[4][2] = {{"HVSC", "_High Voltage SID Collection"}, {"CGSC", "_Compute's Gazette SID Collection"}, {"SID Happens", "_SID Happens"},
                                           {"Exotic", "_Exotic SID Tunes Collection"}};
    ds_sink k;
    uint32_t i;
    memset(&k, 0, sizeof k);
    k.b = b;
    if (strcmp(kind, "tags") == 0) {
        sel_library_deepsid_list(e->lib, "tags", "", ds_tag_row, &k);
    } else if (strcmp(kind, "tag") == 0 && arg != NULL) {
        k.want = arg;
        if (sel_library_deepsid_list(e->lib, "tags", "", ds_tag_row, &k) > 0 && k.id[0] != '\0') {
            pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
            k.want = NULL;
            sel_library_deepsid_list(e->lib, "tag", k.id, ds_song_row, &k);
        }
    } else if (strcmp(kind, "groups") == 0) {
        sel_library_deepsid_list(e->lib, "groups", "", ds_group_row, &k);
    } else if (strcmp(kind, "group") == 0 && arg != NULL) {
        pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
        sel_library_deepsid_list(e->lib, "group", arg, ds_song_row, &k);
    } else if (strcmp(kind, "players") == 0) {
        sel_library_deepsid_list(e->lib, "players", "", ds_group_row, &k);
    } else if (strcmp(kind, "player") == 0 && arg != NULL) {
        pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
        sel_library_deepsid_list(e->lib, "player", arg, ds_song_row, &k);
    } else if (strcmp(kind, "charts") == 0) { /* I1440n */
        for (i = 0; i < sizeof ds_chart / sizeof ds_chart[0]; i++) drill_put_group(b, ds_chart[i][0], 0ul);
    } else if (strcmp(kind, "chart") == 0 && arg != NULL) {
        for (i = 0; i < sizeof ds_chart / sizeof ds_chart[0]; i++) {
            if (strcmp(arg, ds_chart[i][0]) != 0) continue;
            pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
            sel_library_deepsid_list(e->lib, "charts", ds_chart[i][1], ds_song_row, &k);
        }
    } else if (strcmp(kind, "compos") == 0) { /* I1440n: years, then events of a year, then the placings of an event */
        if (sel_library_deepsid_list(e->lib, "comps", "", ds_year_row, &k) > 0) ds_year_flush(&k);
    } else if (strcmp(kind, "year") == 0 && arg != NULL) {
        snprintf(k.year, sizeof k.year, "%s", arg);
        sel_library_deepsid_list(e->lib, "comps", "", ds_event_row, &k);
    } else if (strcmp(kind, "event") == 0 && arg != NULL) {
        k.want = arg;
        if (sel_library_deepsid_list(e->lib, "comps", "", ds_event_row, &k) > 0 && k.id[0] != '\0') {
            pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
            sel_library_deepsid_list(e->lib, "placings", k.id, ds_song_row, &k);
        }
    } else if (strcmp(kind, "collections") == 0) {
        for (i = 0; i < 4u; i++) drill_put_group(b, coll[i][0], 0ul);
    } else if (strcmp(kind, "folder") == 0 && arg != NULL) {
        const char* path = arg;
        int n;
        for (i = 0; i < 4u; i++) {
            if (strcmp(arg, coll[i][0]) == 0) path = coll[i][1];
        }
        n = sel_library_deepsid_list(e->lib, "folders", path, ds_group_row, &k);
        if (n == 0) { /* a leaf folder: its songs */
            pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
            sel_library_deepsid_list(e->lib, "tunes", path, ds_song_row, &k);
        }
    }
}

/* I1442: a group level (artists, a format's artists) narrowed by the find text before it is windowed, like the format list: pages the level
 * from the library, keeps the rows whose name has `find`, skips `skip` of them and stops after a full window. */
typedef struct drill_find {
    coll_build* b;
    const char* find;
    uint32_t skip, taken;
} drill_find;

static void drill_find_row(void* ctx, const char* const* f) {
    drill_find* d = (drill_find*)ctx;
    if (d->taken >= (uint32_t)SEL_DRILL_WINDOW || !drill_name_has(f[0], d->find)) return;
    if (d->skip > 0u) {
        d->skip--;
        return;
    }
    drill_group_row(d->b, f);
    d->taken++;
}

/* I1521a: the source "*" (All sources) as the library reads it: "*" then every synced catalogue source (the grouped-search set), comma
 * separated. A source that does not fit in `cap` is left out. */
static void drill_all_key(char* out, size_t cap) {
    size_t n = 1u;
    uint32_t i;
    snprintf(out, cap, "*");
    for (i = 0; i < sel_source_count(); i++) {
        const sel_source* src = sel_source_get(i);
        size_t len;
        if (src == NULL || (src->flags & SEL_SOURCE_CATALOGUE_SEARCH) == 0u) continue;
        len = strlen(src->id);
        if (n + len + 2u > cap) break;
        n += (size_t)snprintf(out + n, cap - n, "%s%s", n > 1u ? "," : "", src->id);
    }
}

static void drill_query_find(sel_engine* e, const char* source, uint32_t level, const char* a, uint32_t skip, const char* find, coll_build* b);

/* I1521a: one value level and its songs level (kind "years"/"year", "groups"/"group", ...). part[2] = value, part[3] = artist (two-step
 * levels only). Returns 1 when `kind` is one of them. */
static int drill_facet(sel_engine* e, const char* source, const char* kind, char* const* part, uint32_t skip, const char* find, coll_build* b) {
    static const struct {
        const char* list;
        const char* one;
        uint32_t values, artists, songs; /* artists 0: the value's songs follow directly */
    } fx[] = {
        {"years", "year", SEL_DRILL_YEARS, SEL_DRILL_YEAR_ARTISTS, SEL_DRILL_YEAR_SONGS},
        {"groups", "group", SEL_DRILL_GROUPS, 0u, SEL_DRILL_GROUP_SONGS},
        {"albums", "album", SEL_DRILL_ALBUMS, 0u, SEL_DRILL_ALBUM_SONGS},
        {"letters", "letter", SEL_DRILL_LETTERS, SEL_DRILL_LETTER_ARTISTS, SEL_DRILL_ARTIST_SONGS},
        {"chips", "chip", SEL_DRILL_CHIPS, SEL_DRILL_CHIP_ARTISTS, SEL_DRILL_CHIP_SONGS},
    };
    uint32_t i;
    for (i = 0; i < sizeof fx / sizeof fx[0]; i++) {
        if (strcmp(kind, fx[i].list) == 0) {
            drill_query_find(e, source, fx[i].values, "", skip, find, b);
            return 1;
        }
        if (strcmp(kind, fx[i].one) != 0 || part[2] == NULL) continue;
        if (fx[i].artists != 0u && part[3] == NULL) {
            drill_query_find(e, source, fx[i].artists, part[2], skip, find, b);
        } else {
            e->coll_target->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
            if (fx[i].songs == SEL_DRILL_ARTIST_SONGS) { /* a letter's artist: the artist's songs */
                drill_query(e, source, fx[i].songs, part[3], "", skip, coll_song_row, b);
            } else {
                drill_query(e, source, fx[i].songs, part[2], part[3] != NULL ? part[3] : "", skip, coll_song_row, b);
            }
        }
        return 1;
    }
    return 0;
}

static void drill_query_find(sel_engine* e, const char* source, uint32_t level, const char* a, uint32_t skip, const char* find, coll_build* b) {
    drill_find d;
    uint32_t raw = 0u;
    int got;
    if (find[0] == '\0') {
        drill_query(e, source, level, a, "", skip, drill_group_row, b);
        return;
    }
    d.b = b;
    d.find = find;
    d.skip = skip;
    d.taken = 0u;
    do {
        got = drill_query(e, source, level, a, "", raw, drill_find_row, &d);
        if (got > 0) raw += (uint32_t)got;
    } while (got >= (int)SEL_DRILL_WINDOW && d.taken < (uint32_t)SEL_DRILL_WINDOW);
}

/* 1 when `key` is one of the n NUL-separated keys in list. */
static int drill_key_in(const char* list, uint32_t n, const char* key) {
    uint32_t i;
    for (i = 0u; list != NULL && i < n; i++, list += strlen(list) + 1u) {
        if (strcmp(list, key) == 0) return 1;
    }
    return 0;
}

/* RADIO-UNDER-SOURCE-8C4F: the stations of the shared I1397 table (sel_radio_stations) that belong to `source`, as song rows keyed by the
 * station URL, the same key the Radios list holds, so a click plays through the one stream path. b NULL only counts.
 * RADIO-STREAMS-8C4F (Johan 2026-12-07): under Radio Browser the user's own streams (STREAM_ADD's "Streams" playlist) come first; a
 * stream that is also a table station lists once, as the stream. */
/* RADIO-OFFLINE-VISIBLE-8C4F: the next station row whose fail run (sel_library_play_result) reached SEL_OFFLINE_FAILS reads Offline
 * in the artist column, like the OFFLINE_COLS rows of Top Rated and the playlists. `vals` holds one value per row key in list order. */
static const char* radio_offline_artist(const char** v, uint32_t* left) {
    const char* a = (*left > 0u && strtol(*v, NULL, 10) >= SEL_OFFLINE_FAILS) ? "Offline" : "";
    if (*left > 0u) {
        *v += strlen(*v) + 1u;
        (*left)--;
    }
    return a;
}

static unsigned long drill_radio_rows(sel_engine* e, const char* source, coll_build* b) {
    uint32_t n = 0u, i, nk = 0u, id = 0u, nv = 0u, kl = 0u;
    unsigned long hits = 0ul;
    const sel_radio_station* st = sel_radio_stations(&n);
    char* keys = NULL;
    char* rows = NULL; /* every row key, NUL separated, for one sticker read */
    char* vals = NULL;
    const char* v;
    if (strcmp(source, "radiobrowser") == 0 && e->lib != NULL && sel_library_playlist_named(e->lib, "Streams", &id) == 1 &&
        (keys = malloc(PLAYLIST_KEYS_CAP)) != NULL && sel_library_playlist_keys(e->lib, id, keys, PLAYLIST_KEYS_CAP, &nk) == SEL_FOLDER_OK) {
    } else {
        nk = 0u;
    }
    if (b != NULL && e->lib != NULL && (rows = malloc(PLAYLIST_KEYS_CAP)) != NULL && (vals = malloc(PLAYLIST_KEYS_CAP)) != NULL) {
        const char* k = keys;
        size_t l;
        for (i = 0u; i < nk; i++, k += strlen(k) + 1u) {
            if (kl + (l = strlen(k) + 1u) >= PLAYLIST_KEYS_CAP) break;
            memcpy(rows + kl, k, l);
            kl += (uint32_t)l;
        }
        for (i = 0u; i < n; i++) {
            if (!sel_radio_station_in(&st[i], source) || drill_key_in(keys, nk, st[i].url)) continue;
            if (kl + (l = strlen(st[i].url) + 1u) >= PLAYLIST_KEYS_CAP) break;
            memcpy(rows + kl, st[i].url, l);
            kl += (uint32_t)l;
        }
        rows[kl] = '\0';
        /* shortcut: a key list past PLAYLIST_KEYS_CAP leaves the tail rows unmarked; page the read if the station table ever grows that big */
        if (kl == 0u || !sel_library_sticker_get_many(e->lib, SEL_STICKER_OFFLINE_FAILS, rows, vals, PLAYLIST_KEYS_CAP, &nv)) nv = 0u;
    }
    v = vals;
    {
        const char* k = keys;
        for (i = 0u; i < nk; i++, k += strlen(k) + 1u) {
            const char* f[9] = {k, k, "", "", "0", "", "", "", ""}; /* shortcut: the URL is the title, the list stores no station name */
            hits++;
            if (b != NULL) {
                f[2] = radio_offline_artist(&v, &nv);
                coll_song_row(b, f);
            }
        }
    }
    for (i = 0u; i < n; i++) {
        const char* f[9] = {st[i].url, st[i].name, "", "", "0", "", "", "", ""};
        if (!sel_radio_station_in(&st[i], source) || drill_key_in(keys, nk, st[i].url)) continue;
        hits++;
        if (b != NULL) {
            f[2] = radio_offline_artist(&v, &nv);
            coll_song_row(b, f);
        }
    }
    free(vals);
    free(rows);
    free(keys);
    return hits;
}

/* key = source [US kind [US a [US b]]] [RS skip [GS find]]. Builds the level into b and pg->drill. The find text (I1235) narrows the format list
 * before it is windowed, so a list longer than SEL_DRILL_WINDOW filters over all of it, not only the loaded window. */
static void drill_build(sel_engine* e, const char* key, coll_build* b) {
    sel_collection_page* pg = e->coll_target;
    char buf[sizeof pg->key];
    char* part[4] = {NULL, NULL, NULL, NULL};
    char* c;
    uint32_t skip = 0u, i, f;
    int np = 1;
    const char* source;
    const char* kind;
    const char* find = "";
    char all[1024];

    snprintf(buf, sizeof buf, "%s", key);
    c = strchr(buf, 0x1e);
    if (c != NULL) {
        char* g;
        *c++ = '\0';
        skip = (uint32_t)strtoul(c, NULL, 10);
        g = strchr(c, 0x1d);
        if (g != NULL) find = g + 1;
    }
    part[0] = buf;
    for (c = buf; np < 4 && (c = strchr(c, 0x1f)) != NULL; np++) {
        *c++ = '\0';
        part[np] = c;
    }
    source = part[0];
    kind = part[1] != NULL ? part[1] : "";
    if (part[1] != NULL) snprintf(pg->drill_path, sizeof pg->drill_path, "%s%s%s%s%s", part[1], part[2] ? "\x1f" : "", part[2] ? part[2] : "", part[3] ? "\x1f" : "", part[3] ? part[3] : "");
    snprintf(pg->key, sizeof pg->key, "%s", source);
    pg->drill = (uint32_t)SEL_DRILL_PAGE_GROUPS;
    if (strcmp(source, "deepsid") == 0) { /* I1440m */
        drill_deepsid(e, pg, kind, part[2], b);
        return;
    }
    if (strcmp(source, "*") == 0) { /* I1521a: All sources; pg->key stays "*" */
        drill_all_key(all, sizeof all);
        source = all;
    }
    if (strcmp(kind, "radio") == 0) { /* RADIO-UNDER-SOURCE-8C4F: Modules.pl > Radio lists the source's stations of the shared I1397 table */
        pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
        drill_radio_rows(e, source, b);
    } else if (drill_facet(e, source, kind, part, skip, find, b)) {
    } else if (strcmp(kind, "formats") == 0) {
        drill_formats d;
        drill_formats_sorted(e, source, &d);
        uint32_t seen = 0u;
        for (i = 0u; i < d.n && seen < skip + (uint32_t)SEL_DRILL_WINDOW; i++) {
            const char* parts[3];
            char num[24];
            if (find[0] != '\0' && !drill_name_has(d.name[i], find)) continue;
            if (seen++ < skip) continue;
            snprintf(num, sizeof num, "%lu", d.count[i]);
            parts[0] = d.name[i];
            parts[1] = num;
            parts[2] = d.size[i];
            composer_put(&b->rows, parts, 3);
            b->n++;
        }
    } else if (strcmp(kind, "format") == 0 && part[2] != NULL && part[3] == NULL) {
        drill_query_find(e, source, SEL_DRILL_FORMAT_ARTISTS, part[2], skip, find, b);
    } else if (strcmp(kind, "format") == 0 && part[3] != NULL) {
        pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
        drill_query(e, source, SEL_DRILL_FORMAT_SONGS, part[2], part[3], skip, coll_song_row, b);
    } else if (strcmp(kind, "artists") == 0) {
        drill_query_find(e, source, SEL_DRILL_ARTISTS, "", skip, find, b);
    } else if (strcmp(kind, "artist") == 0 && part[2] != NULL) {
        pg->drill = (uint32_t)SEL_DRILL_PAGE_SONGS;
        drill_query(e, source, SEL_DRILL_ARTIST_SONGS, part[2], "", skip, coll_song_row, b);
    } else if (strcmp(kind, "new") == 0) {
        drill_query(e, source, SEL_DRILL_NEW, "", "", skip, drill_group_row, b);
    } else if (strcmp(kind, "platforms") == 0 || strcmp(kind, "platform") == 0) {
        drill_formats d;
        unsigned long per[SEL_PLATFORM_FAMILY_COUNT];
        memset(per, 0, sizeof per);
        drill_formats_load(e, source, &d);
        for (i = 0; i < d.n; i++) per[d.family[i]] += d.count[i];
        if (strcmp(kind, "platforms") == 0) {
            for (f = 0; f < (uint32_t)SEL_PLATFORM_FAMILY_COUNT; f++) {
                if (per[f] > 0ul) drill_put_group(b, sel_platform_id(f), per[f]);
            }
        } else {
            for (i = 0; i < d.n; i++) {
                if (part[2] != NULL && strcmp(sel_platform_id(d.family[i]), part[2]) == 0) drill_put_group(b, d.name[i], d.count[i]);
            }
        }
    } else { /* the first level: Formats, Platforms, Artists, New with their counts (artists: one covering-index count) */
        drill_formats d;
        unsigned long days = 0ul, artists = 0ul, formats, platforms = 0ul, per[SEL_PLATFORM_FAMILY_COUNT];
        pg->drill = (uint32_t)SEL_DRILL_PAGE_ROOT;
        memset(per, 0, sizeof per);
        drill_formats_load(e, source, &d);
        formats = d.n;
        for (i = 0; i < d.n; i++) per[d.family[i]]++;
        for (f = 0; f < (uint32_t)SEL_PLATFORM_FAMILY_COUNT; f++) platforms += per[f] > 0ul;
        drill_query(e, source, SEL_DRILL_NEW, "", "", 0u, drill_count_row, &days);
        drill_put_group(b, "formats", formats);
        if (platforms > 1ul) drill_put_group(b, "platforms", platforms); /* HVSCFILTER-D4F7: one platform (HVSC: C64) is no choice; the row only repeated Formats */
        drill_query(e, source, SEL_DRILL_ARTIST_COUNT, "", "", 0u, drill_num_row, &artists);
        drill_put_group(b, "artists", artists);
        drill_put_group(b, "new", days);
        { /* I1521a: Years, Groups, Albums, Chips only when the source has such values; Letters whenever it has artists */
            drill_facets fc;
            memset(&fc, 0, sizeof fc);
            drill_query(e, source, SEL_DRILL_FACETS, "", "", 0u, drill_facet_row, &fc);
            for (i = 0; i < 4u; i++) {
                if (fc.n[i] > 0ul) drill_put_group(b, drill_facet_names[i], fc.n[i]);
            }
            if (artists > 0ul) drill_put_group(b, "letters", artists);
        }
        {
            unsigned long stations = drill_radio_rows(e, source, NULL);
            if (stations > 0ul) drill_put_group(b, "radio", stations); /* RADIO-UNDER-SOURCE-8C4F */
        }
    }
}

/* DRILL_RADIO <drill key> (I1521a, design 2026-11-25-i1521-source-browse.md section 5.5): "Play random from here". Queues
 * DRILL_RADIO_SONGS random songs of the browse node (source US kind [US value [US artist]]) and starts the first. The picks run on the
 * writer thread (one COUNT, then one OFFSET pick per song on the node's index); the queue insert follows on the pump. */
#define DRILL_RADIO_SONGS 25u

static void wq_drill_radio_run(sel_library* lib, sel_wq_op* op) {
    char buf[sizeof ((sel_collection_page*)0)->key];
    char* part[4] = {NULL, NULL, NULL, NULL};
    char* c;
    const char* kind;
    int np = 1;

    snprintf(buf, sizeof buf, "%s", op->s[1]);
    part[0] = buf;
    for (c = buf; np < 4 && (c = strchr(c, 0x1f)) != NULL; np++) {
        *c++ = '\0';
        part[np] = c;
    }
    kind = part[1] != NULL ? part[1] : "";
    if (strcmp(kind, "radio") == 0) { /* RADIO-UNDER-SOURCE-8C4F: Modules.pl > Radio holds stations, not songs rows: play one of them */
        const char* url = sel_radio_station_pick(part[0], op->u1);
        op->rc = url != NULL && strlen(url) + 2u <= PLAYLIST_KEYS_CAP;
        if (op->rc) {
            memcpy(op->res, url, strlen(url) + 1u);
            ((char*)op->res)[strlen(url) + 1u] = '\0';
        }
        return;
    }
    if (strcmp(kind, "formats") == 0 || strcmp(kind, "artists") == 0 || strcmp(kind, "letters") == 0) kind = ""; /* a list node: the whole source */
    else if (strcmp(kind, "letter") == 0) kind = part[3] != NULL ? "artist" : ""; /* shortcut: a letter alone plays the whole source */
    if (strcmp(kind, "artist") == 0 && part[3] != NULL) part[2] = part[3];
    op->rc = sel_library_drill_random(lib, op->s[2][0] != '\0' ? op->s[2] : part[0], kind, part[2], part[3], op->u1, DRILL_RADIO_SONGS,
                                      (char*)op->res, PLAYLIST_KEYS_CAP) > 0;
}

static void wq_drill_radio_done(sel_engine* e, sel_wq_op* op) {
    uint32_t before = e->queue.count;
    const char* k;

    if (op->rc) {
        for (k = (const char*)op->res; *k != '\0'; k += strlen(k) + 1u) queue_insert(e, e->queue.count, k, op->s[0]);
    }
    if (e->queue.count > before) queue_start(e, before);
    else sel_engine_report_error(e, "not_found", op->s[0]);
}

static void cmd_DRILL_RADIO(sel_engine* e, const sel_message* m) {
    const char* key = m->args[0].v.s;
    char all[1024] = "";
    sel_wq_op* op;

    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "DRILL_RADIO");
        return;
    }
    if (key[0] == '*' && (key[1] == '\0' || key[1] == 0x1f)) drill_all_key(all, sizeof all);
    e->radio_rng = sel_xorshift32(e->radio_rng != 0u ? e->radio_rng : 0x9e3779b9u);
    op = wq_new(e, wq_drill_radio_run, wq_drill_radio_done, "DRILL_RADIO", key, all);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "DRILL_RADIO");
        return;
    }
    op->res = e->host->mem_alloc(e->host, PLAYLIST_KEYS_CAP, SEL_MEM_FAST);
    if (op->res == NULL) {
        e->host->mem_free(e->host, op->buf); /* not submitted: the slot is reused by the next wq_new */
        sel_engine_report_error(e, "library_busy", "DRILL_RADIO");
        return;
    }
    op->u1 = e->radio_rng;
    wq_submit(e);
}

/* I994d1: builds pg's order from the rows (e->rdc_blk) and sort fields (e->rdc_titles) under the engine's collection view. The records
 * are a temporary array of pointers into both blocks; the order block stays with the page. A host without memory leaves the order NULL
 * (identity, every row shown). */
enum { COLL_TAG_CAP = 128, COLL_TAG_BATCH = 32 };

static void coll_order_make(sel_engine* e, sel_collection_page* pg, const char* rows, const char* titles) {
    sel_coll_rec* rec = (sel_coll_rec*)e->host->mem_alloc(e->host, (size_t)pg->songs * sizeof *rec, SEL_MEM_FAST);
    /* I1388L: the order block also holds one stars byte per stored row after the order (pg->stars), so it moves and frees with the order */
    uint32_t* ord = (uint32_t*)e->host->mem_alloc(e->host, (size_t)pg->songs * (sizeof *ord + 1u), SEL_MEM_FAST);
    uint8_t* stars = NULL;
    pg->stars = NULL;
    const char* r = rows;
    const char* m = titles;
    uint32_t i;
    if (rec == NULL || ord == NULL) {
        if (rec != NULL) e->host->mem_free(e->host, rec);
        if (ord != NULL) e->host->mem_free(e->host, ord);
        return;
    }
    char* pool = NULL; /* I1440n2: per-row tag text, only while a tag filter runs */
    int want_tags = e->rdc_tag[0] != '\0';
    if (want_tags) pool = (char*)e->host->mem_alloc(e->host, (size_t)pg->songs * COLL_TAG_CAP, SEL_MEM_FAST);
    if (!e->rdc_reorder) memset(pg->genres, 0, sizeof pg->genres);
    if (!e->rdc_reorder) memset(pg->tags, 0, sizeof pg->tags); /* the page's tag choices are collected on a build; a re-order keeps them */
    for (i = 0; i < pg->songs; i++) {
        rec[i].key = r;
        r += strlen(r) + 1u;
        r += strlen(r) + 1u;
        rec[i].title = m;
        m += strlen(m) + 1u;
        rec[i].artist = m;
        m += strlen(m) + 1u;
        rec[i].album = m;
        m += strlen(m) + 1u;
        rec[i].added = strtoll(m, NULL, 10);
        m += strlen(m) + 1u;
        rec[i].duration_ms = strtoll(m, NULL, 10);
        m += strlen(m) + 1u;
        rec[i].genre = m; /* I1392g: the sixth sort field */
        if (!e->rdc_reorder) sel_coll_genre_merge(pg->genres, sizeof pg->genres, m); /* I1392h: the Genre chip's choices */
        m += strlen(m) + 1u;
        rec[i].tags = NULL;
        rec[i].stars = 0;
    }
    stars = (uint8_t*)(ord + pg->songs);
    memset(stars, 0, pg->songs);
    /* shortcut: HVSC keys only, as the Song Information rows (sel_library_deepsid_panel); the tags are the ones a DeepSID fetch cached.
     * I1440n4: one request per COLL_TAG_BATCH rows (a per-row request cost ~30 us each, 150 ms for 5000 rows). */
    /* the 11 KB batch buffers live on the heap: Amiga task stacks are a few KB */
    enum { COLL_KEYS_SZ = COLL_TAG_BATCH * 96u + 1u, COLL_VALS_SZ = COLL_TAG_BATCH * SEL_STICKER_VALUE_MAX };
    char* keys = (want_tags || !e->rdc_reorder) && e->lib != NULL ? (char*)e->host->mem_alloc(e->host, COLL_KEYS_SZ + COLL_VALS_SZ, SEL_MEM_FAST) : NULL;
    if (keys != NULL) {
        char* vals = keys + COLL_KEYS_SZ;
        uint32_t idx[COLL_TAG_BATCH], n, j, from, got;
        for (from = 0; from < pg->songs;) {
            size_t used = 0;
            n = 0;
            for (; from < pg->songs && n < COLL_TAG_BATCH; from++) {
                size_t kl = strlen(rec[from].key) + 1u;
                if (strncmp(rec[from].key, "hvsc:", 5) != 0 || kl + 1u > COLL_KEYS_SZ) continue;
                if (used + kl + 1u > COLL_KEYS_SZ) break; /* the next round takes this row */
                memcpy(keys + used, rec[from].key, kl);
                used += kl;
                idx[n++] = from;
            }
            keys[used] = '\0';
            got = 0;
            if (n == 0 || !sel_library_sticker_get_many(e->lib, "deepsid.tags", keys, vals, COLL_VALS_SZ, &got)) continue;
            for (j = 0, used = 0; j < got; j++) {
                const char* tg = vals + used;
                used += strlen(tg) + 1u;
                if (tg[0] == '\0') continue;
                if (!e->rdc_reorder) sel_coll_tags_merge(pg->tags, sizeof pg->tags, tg);
                if (pool != NULL) { /* shortcut: a row's tag text is cut at COLL_TAG_CAP-1 bytes in the filter */
                    snprintf(pool + (size_t)idx[j] * COLL_TAG_CAP, COLL_TAG_CAP, "%s", tg);
                    rec[idx[j]].tags = pool + (size_t)idx[j] * COLL_TAG_CAP;
                }
            }
        }
        e->host->mem_free(e->host, keys);
    }
    /* I1388L: every row's rating in one request per COLL_TAG_BATCH rows, for the list stars column and the Rating sort */
    keys = e->lib != NULL ? (char*)e->host->mem_alloc(e->host, COLL_KEYS_SZ + COLL_VALS_SZ, SEL_MEM_FAST) : NULL;
    if (keys != NULL) {
        char* vals = keys + COLL_KEYS_SZ;
        uint32_t n, j, from, first, got;
        for (from = 0; from < pg->songs;) {
            size_t used = 0;
            n = 0;
            first = from;
            for (; from < pg->songs && n < COLL_TAG_BATCH; from++) {
                size_t kl = strlen(rec[from].key) + 1u;
                if (used + kl + 1u > COLL_KEYS_SZ) {
                    if (n == 0) from++; /* a key longer than the buffer stays unrated */
                    break;
                }
                memcpy(keys + used, rec[from].key, kl);
                used += kl;
                n++;
            }
            keys[used] = '\0';
            got = 0;
            if (n == 0 || !sel_library_rating_get_many(e->lib, keys, vals, COLL_VALS_SZ, &got)) continue;
            for (j = 0, used = 0; j < got && j < n; j++) {
                const char* v = vals + used;
                int s = atoi(v);
                used += strlen(v) + 1u;
                if (s < 0) s = 0;
                if (s > 5) s = 5;
                rec[first + j].stars = s;
                stars[first + j] = (uint8_t)s;
            }
        }
        e->host->mem_free(e->host, keys);
    }
    pg->stars = stars;
    pg->sort = e->rdc_sort;
    pg->descending = e->rdc_desc;
    snprintf(pg->filter, sizeof pg->filter, "%s", e->rdc_filter);
    snprintf(pg->tag, sizeof pg->tag, "%s", e->rdc_tag);
    snprintf(pg->genre, sizeof pg->genre, "%s", e->rdc_genre);
    pg->shown = sel_coll_order_build(rec, pg->songs, pg->sort, pg->descending, pg->filter, pg->tag, e->rdc_genre, ord);
    if (pool != NULL) e->host->mem_free(e->host, pool);
    SEL_COUNT_ADD(&e->collection_orders, 1u);
    e->host->mem_free(e->host, rec);
    e->rdc_ord = ord;
    pg->order = ord;
}

/* Byte length of `n` records of `fields` NUL-terminated strings (empty strings included) at the start of a composer block. */
static size_t coll_block_span(const char* blk, uint32_t n, unsigned fields) {
    const char* p = blk;
    uint32_t i;
    for (i = 0; i < n * fields; i++) p += strlen(p) + 1u;
    return (size_t)(p - blk);
}

/* 8C4F: SELECTA_COLL_TRACE=1 prints one stderr line wherever a collection page is published or dropped, so a live run shows what replaced
 * a listing. key is the request key with its separators (US, RS, GS) shown as '|'; level is the drill path the build resolved. */
static void coll_trace(const sel_engine* e, const char* what, const sel_collection_page* pg, uint32_t rows, uint32_t serial) {
    static int on = -1;
    char key[sizeof e->rdc_key], level[sizeof pg->drill_path];
    char* c;
    if (on < 0) on = getenv("SELECTA_COLL_TRACE") != NULL;
    if (!on) return;
    snprintf(key, sizeof key, "%s", e->rdc_key);
    snprintf(level, sizeof level, "%s", pg->drill_path);
    for (c = key; *c != '\0'; c++) if ((unsigned char)*c < 0x20u) *c = '|';
    for (c = level; *c != '\0'; c++) if ((unsigned char)*c < 0x20u) *c = '|';
    fprintf(stderr, "coll %s kind=%u key=[%s] level=[%s] rows=%u follow=%d failed=%d serial=%u open_kind=%u\n", what, (unsigned)e->rdc_kind, key, level,
            (unsigned)rows, e->rdc_follow, e->coll_read_failed, (unsigned)serial, (unsigned)e->collection_kind);
}

/* I994d3a: a folder-tree reload fires for every playlist and folder edit; the open playlist page follows only when ITS content changed
 * (items, plays, sort fields or name). The comparison is against the published page, which the read thread may read: the pump publishes
 * only after this build is taken. */
static int coll_same_as_published(sel_engine* e, const coll_build* b, const sel_collection_page* pg) {
    size_t r = coll_block_span(e->coll_rows != NULL ? e->coll_rows : "", b->n, 2u);
    size_t m = b->meta.buf != NULL ? coll_block_span(b->meta.buf, b->n, 6u) : 0u;
    if (e->coll.kind != e->rdc_pg.kind || strcmp(e->coll.key, e->rdc_pg.key) != 0 || strcmp(e->coll.title, e->rdc_pg.title) != 0) return 0;
    if (memcmp(e->coll.about, pg->about, sizeof pg->about) != 0) return 0; /* I1440j3: a landed DeepSID fetch changes only the header block */
    if (e->coll.songs != b->n || e->coll_rows == NULL || e->coll_titles == NULL || b->rows.buf == NULL || b->meta.buf == NULL) return b->n == 0u && e->coll.songs == 0u;
    return coll_block_span(b->rows.buf, b->n, 2u) == r && memcmp(b->rows.buf, e->coll_rows, r) == 0 && memcmp(b->meta.buf, e->coll_titles, m) == 0;
}

/* Runs on the read thread (or inline without threads): builds the page rdc_kind / rdc_key name into rdc_pg and rdc_blk. */
static void coll_build_run(sel_engine* e) {
    sel_collection_page* pg = &e->rdc_pg;
    uint32_t kind = e->rdc_kind;
    const char* key = e->rdc_key;
    coll_build b;
    uint32_t sh;
    sel_engine_collection_row head;
    coll_shelf_sink hk;

    if (e->rdc_reorder) { /* I994d2: same rows, new view: only the order block is rebuilt, from the published rows and sort fields */
        if (e->rdc_ord != NULL) e->host->mem_free(e->host, e->rdc_ord);
        e->rdc_ord = NULL;
        e->rdc_pg = e->coll;
        if (e->coll_titles != NULL) coll_order_make(e, &e->rdc_pg, e->coll_rows, e->coll_titles);
        return;
    }
    if (!e->rdc_page) return;
    if (kind == (uint32_t)SEL_LIB_ITEM_PLAYLIST && e->lib != NULL) {
        /* I1266: an unfetched HippoPlayer list is filled here on the worker (never on the pump, I829) before its songs are read:
         * the page used to list only what the PLAYLIST_PLAY and keys paths had already fetched. */
        char* end = NULL;
        unsigned long pid = strtoul(key, &end, 10);

        if (end != key && *end == '\0' && sel_hippo_ensure_playlist(e->lib, (uint32_t)pid) > 0) e->rdc_filled = 1;
    }
    memset(&b, 0, sizeof b);
    b.rows.host = e->host;
    b.meta.host = e->host;
    memset(pg, 0, sizeof *pg);
    e->coll_target = pg;
    e->coll_read_failed = 0;
    pg->kind = kind;
    snprintf(pg->key, sizeof pg->key, "%s", key);
    for (sh = 0; sh < (uint32_t)SEL_COLLECTION_SHELVES; sh++) {
        coll_shelf_sink k;
        memset(&k, 0, sizeof k);
        k.out = pg->shelf[sh];
        if (sel_library_collection(e->lib, kind, key, sh + 1u, coll_shelf_row, &k) >= 0) SEL_COUNT_ADD(&e->collection_queries, 1u);
        pg->shelf_n[sh] = k.n;
        pg->shelf_total[sh] = k.total;
    }
    memset(&head, 0, sizeof head);
    hk.out = &head;
    hk.n = hk.total = 0u;
    if (kind == (uint32_t)SEL_LIB_ITEM_ALBUM) {
        if (sel_library_collection(e->lib, kind, key, SEL_COLL_HEAD, coll_shelf_row, &hk) >= 0) SEL_COUNT_ADD(&e->collection_queries, 1u);
        snprintf(pg->title, sizeof pg->title, "%s", head.name);
        snprintf(pg->sub, sizeof pg->sub, "%s", head.artist);
        pg->year = head.year;
    } else if (kind == (uint32_t)SEL_LIB_ITEM_ARTIST) { /* 8C4F: head.name = the best spelling of the person, the page title */
        if (sel_library_collection(e->lib, kind, key, SEL_COLL_HEAD, coll_shelf_row, &hk) >= 0) SEL_COUNT_ADD(&e->collection_queries, 1u);
        snprintf(pg->title, sizeof pg->title, "%.*s", (int)sizeof pg->title - 1, head.name[0] != '\0' ? head.name : key);
    } else if (kind == (uint32_t)SEL_LIB_ITEM_PLAYLIST) { /* I994d3a: the name comes from the playlist row, the songs from the song query below */
        if (sel_library_collection(e->lib, kind, key, SEL_COLL_HEAD, coll_shelf_row, &hk) >= 0) SEL_COUNT_ADD(&e->collection_queries, 1u);
        snprintf(pg->title, sizeof pg->title, "%s", head.name);
    } else if (kind == (uint32_t)SEL_LIB_ITEM_COMPOSER) { /* the most used spelling is the display name */
        snprintf(pg->title, sizeof pg->title, "%.*s", (int)sizeof pg->title - 1, pg->shelf_n[3] > 0u ? pg->shelf[3][0].name : key);
    } else if (kind == (uint32_t)SEL_LIB_ITEM_LIKED) { /* I678g: the pinned rows and a source page have a fixed or keyed title */
        snprintf(pg->title, sizeof pg->title, "Top Rated");
    } else if (kind == (uint32_t)SEL_LIB_ITEM_RECENT) {
        snprintf(pg->title, sizeof pg->title, "Recently Played");
    } else if (kind == (uint32_t)SEL_LIB_ITEM_LOCAL) {
        snprintf(pg->title, sizeof pg->title, "Local Files");
    } else {
        snprintf(pg->title, sizeof pg->title, "%.*s", (int)sizeof pg->title - 1, key);
    }
    if (kind == (uint32_t)SEL_LIB_ITEM_SOURCE) { /* I790: a source is a drill level, never its whole song list */
        char id[128]; /* I928: the header names the source ("Local files"), never its id; the key carries the drill path after the id */
        const sel_source* src;
        char* us;
        snprintf(id, sizeof id, "%s", key);
        us = strpbrk(id, "\x1f\x1e");
        if (us != NULL) *us = '\0';
        /* I1381: a stream source (podcasts, radio, Jamendo, archive.org, ccMixter, DLNA) has no formats or platforms worth a facet tile.
         * Its page is the plain list, filtered and searched like any list: the songs, or for SEL_SOURCE_SHOWS (podcasts) the shows
         * (artist groups). Module archives keep the drill root. */
        if (sel_source_is_stream(id) && (sel_source_find(id)->flags & SEL_SOURCE_SHOWS) != 0u) {
            char shows[sizeof id + 16];
            if (strchr(key, 0x1f) != NULL) { /* I1398: a clicked show carries its drill path (source US artist US show): its episodes, not the show list again */
                drill_build(e, key, &b);
            } else {
                snprintf(shows, sizeof shows, "%s\x1f" "artists", id);
                drill_build(e, shows, &b);
            }
        } else if (sel_source_is_stream(id)) {
            /* RADIO-STREAMS-8C4F: a stream source never drills, so its stations (Radio Browser: the user's Streams first, then the
             * station table with Modules.pl Radio, each once) lead the plain list; before this the radio group was unreachable */
            drill_radio_rows(e, id, &b);
            if (sel_library_collection(e->lib, kind, id, SEL_COLL_SONGS, coll_song_row, &b) >= 0) SEL_COUNT_ADD(&e->collection_queries, 1u);
        } else {
            drill_build(e, key, &b);
        }
        src = sel_source_find(id);
        snprintf(pg->title, sizeof pg->title, "%.*s", (int)sizeof pg->title - 1, strcmp(id, "deepsid") == 0 ? "C64 SID" : src != NULL && src->name != NULL ? src->name : id);
    } else if (kind == (uint32_t)SEL_LIB_ITEM_COMPOSER) {
        if (sel_library_composer_page(e->lib, key, coll_composer_row, &b) >= 0) SEL_COUNT_ADD(&e->collection_queries, 1u);
        {   /* I1440j: the DeepSID header comes from the first HVSC song of the page (its folder is the composer's); a page with none keeps an empty block */
            const char* row = b.rows.buf;
            uint32_t tried;
            for (tried = 0u; row != NULL && *row != '\0' && tried < 40u; tried++) {
                if (strncmp(row, "hvsc:", 5) == 0 && sel_library_deepsid_composer(e->lib, row, pg->about, sizeof pg->about) > 0u) break;
                row += strlen(row) + 1u;
                row += strlen(row) + 1u;
            }
        }
    } else if (sel_library_collection(e->lib, kind, key, SEL_COLL_SONGS, coll_song_row, &b) >= 0) {
        SEL_COUNT_ADD(&e->collection_queries, 1u);
    }
    /* 8C4F: a follow rebuild whose drill query failed (library busy mid-sync) must not replace the listing with 0 rows */
    if (e->rdc_follow && (e->coll_read_failed || coll_same_as_published(e, &b, pg))) { /* I994d3a: nothing of this playlist changed: no page, no serial */
        coll_trace(e, e->coll_read_failed ? "drop_follow_failed" : "drop_follow_same", pg, b.n, e->coll.serial);
        composer_release(e->host, &b.rows.buf);
        composer_release(e->host, &b.meta.buf);
        e->rdc_page = 0;
        return;
    }
    composer_release(e->host, &e->rdc_blk);
    e->rdc_blk = composer_take(&b.rows);
    pg->rows = e->rdc_blk;
    pg->songs = b.n;
    composer_release(e->host, &e->rdc_titles);
    if (e->rdc_ord != NULL) e->host->mem_free(e->host, e->rdc_ord);
    e->rdc_ord = NULL;
    pg->order = NULL;
    pg->shown = b.n;
    if (b.meta.buf != NULL) { /* a song list page: build its order (I994d1; drill and composer pages have no sort keys and stay identity) */
        e->rdc_titles = b.meta.buf;
        coll_order_make(e, pg, e->rdc_blk, e->rdc_titles);
    }
}

/* MAC-RATING-DARK: a page read before a RATE's write landed carries the old stars, and nothing reads it again; the star cache already
 * holds the sent rating, so the published stars take every rating the cache knows. */
static void coll_stars_overlay(sel_engine* e) {
    uint8_t* stars = e->coll_ord != NULL && e->coll.stars != NULL ? (uint8_t*)(e->coll_ord + e->coll.songs) : NULL;
    const char* r = e->coll_rows;
    uint32_t i, v;
    if (stars == NULL || r == NULL || stars != e->coll.stars) return;
    for (i = 0; i < e->coll.songs && *r != '\0'; i++) {
        if (sel_star_peek(&e->stars, r, &v)) stars[i] = (uint8_t)v;
        r += strlen(r) + 1u;
        r += strlen(r) + 1u;
    }
}

/* The pump takes the finished page: it becomes state.collection with the next serial. */
static void coll_publish(sel_engine* e) {
    if (e->rdc_reorder) { /* I994d2: the page keeps its rows; the new order and view take the next serial */
        e->rdc_reorder = 0;
        if (e->rdc_ord == NULL) return;
        if (e->coll_ord != NULL) e->host->mem_free(e->host, e->coll_ord);
        e->coll_ord = e->rdc_ord;
        e->rdc_ord = NULL;
        e->coll.order = e->coll_ord;
        e->coll.stars = e->rdc_pg.stars;
        e->coll.shown = e->rdc_pg.shown;
        e->coll.sort = e->rdc_pg.sort;
        e->coll.descending = e->rdc_pg.descending;
        memcpy(e->coll.filter, e->rdc_pg.filter, sizeof e->coll.filter);
        coll_stars_overlay(e);
        e->coll.serial = ++e->coll_serial;
        return;
    }
    if (!e->rdc_page) return;
    if (e->rdc_filled) { /* I1266: a HippoPlayer list was just filled, so the tree count is stale; posted, never read here (I829) */
        e->rdc_filled = 0;
        folders_reload_posted(e);
    }
    /* 8C4F: the build is for the page that was open when it was posted. A page opened since has its own build posted behind this one
     * (cmd_COLLECTION_OPEN), so this one is dropped: every drill level of a source publishes the same pg->key, and a late build of the
     * previous level would be taken by the UI as the level it just opened. */
    if (e->rdc_kind != e->collection_kind || strcmp(e->rdc_key, e->collection_key) != 0) {
        coll_trace(e, "drop_not_open", &e->rdc_pg, e->rdc_pg.songs, e->coll.serial);
        return;
    }
    e->coll = e->rdc_pg;
    e->coll.serial = ++e->coll_serial;
    coll_trace(e, "publish", &e->coll, e->coll.songs, e->coll.serial);
    composer_release(e->host, &e->coll_rows);
    e->coll_rows = e->rdc_blk;
    e->rdc_blk = NULL;
    e->coll.rows = e->coll_rows;
    composer_release(e->host, &e->coll_titles); /* I994d1: the order and its sort fields move with the page */
    if (e->coll_ord != NULL) e->host->mem_free(e->host, e->coll_ord);
    e->coll_titles = e->rdc_titles;
    e->coll_ord = e->rdc_ord;
    e->rdc_titles = NULL;
    e->rdc_ord = NULL;
    e->coll.order = e->coll_ord;
    coll_stars_overlay(e);
}

static void coll_post(sel_engine* e) {
    if (lib_read_idle(&e->rd_coll)) {
        e->rdc_kind = e->rdc_next_kind;
        snprintf(e->rdc_key, sizeof e->rdc_key, "%s", e->rdc_next_key);
        e->rdc_page = e->rdc_next_page;
        e->rdc_reorder = e->rdc_next_reorder && !e->rdc_next_page;
        e->rdc_follow = e->rdc_next_follow;
        e->rdc_sort = e->coll_sort;
        e->rdc_desc = e->coll_desc;
        snprintf(e->rdc_filter, sizeof e->rdc_filter, "%s", e->coll_filter);
        snprintf(e->rdc_tag, sizeof e->rdc_tag, "%s", e->coll_tag);
        snprintf(e->rdc_genre, sizeof e->rdc_genre, "%s", e->coll_genre);
        e->rdc_next_follow = 0;
        e->rdc_next_page = 0;
        e->rdc_next_reorder = 0;
    }
    lib_read_post(e, &e->rd_coll, coll_build_run);
}

/* The open page reads again in follow mode (identical content and failed reads are dropped). An open still waiting for the read slot keeps
 * its mode (8C4F): a user open turned into a follow could be dropped, and the UI would wait for a page that never comes. */
static void coll_follow_post(sel_engine* e) {
    if (!e->rdc_next_page) e->rdc_next_follow = 1;
    e->rdc_next_kind = e->collection_kind;
    snprintf(e->rdc_next_key, sizeof e->rdc_next_key, "%s", e->collection_key);
    e->rdc_next_page = 1;
    coll_post(e);
}

/* COLLECTION_VIEW filter sort [descending] (I994d2): the open collection page's tools row. The view lives in the engine; the page's order is
 * rebuilt by a re-order job on the rd_coll slot (design section 11.3) and republished under a new serial. */
static void cmd_COLLECTION_VIEW(sel_engine* e, const sel_message* m) {
    uint32_t sort = (uint32_t)m->args[1].v.u;
    snprintf(e->coll_filter, sizeof e->coll_filter, "%s", m->args[0].v.s);
    e->coll_sort = sort < (uint32_t)SEL_COLL_SORT_COUNT ? sort : (uint32_t)SEL_COLL_SORT_CUSTOM;
    e->coll_desc = m->argc > 2 && m->args[2].v.u != 0u ? 1u : 0u;
    e->collection_views++;
    if (e->coll_titles != NULL) {
        e->rdc_next_reorder = 1;
        coll_post(e);
    }
}

/* COLLECTION_GENRE genre (I1392g): the genre filter of the open collection page ("" clears it); combines with the tag and text filters by AND. */
static void cmd_COLLECTION_GENRE(sel_engine* e, const sel_message* m) {
    snprintf(e->coll_genre, sizeof e->coll_genre, "%s", m->args[0].v.s);
    e->collection_views++;
    if (e->coll_titles != NULL) {
        e->rdc_next_reorder = 1;
        coll_post(e);
    }
}

/* COLLECTION_TAG tag (I1440n2): the DeepSID tag filter of the open collection page ("" clears it), next to COLLECTION_VIEW's text filter. */
static void cmd_COLLECTION_TAG(sel_engine* e, const sel_message* m) {
    snprintf(e->coll_tag, sizeof e->coll_tag, "%s", m->args[0].v.s);
    e->collection_views++;
    if (e->coll_titles != NULL) {
        e->rdc_next_reorder = 1;
        coll_post(e);
    }
}

/* I678e: a collection page was opened. The engine records which one and feeds Recents exactly as LIBRARY_TOUCH does, so every UI shares the
 * order and the page open is one command. I678f/I678g: for every kind but a playlist it also builds the page (songs, header, shelves) and
 * publishes it as state.collection; the UI only reads that. */
static void cmd_COLLECTION_OPEN(sel_engine* e, const sel_message* m) {
    uint32_t kind = (uint32_t)m->args[0].v.u;
    if (!folder_ready(e, "COLLECTION_OPEN")) return;
    int restore = m->argc > 2 && m->args[2].v.u != 0u; /* I678h2: Back / Forward rebuild the page they return to; that is not an open, Recents stays as it is */
    if (!restore && kind != (uint32_t)SEL_LIB_ITEM_LIKED && kind != (uint32_t)SEL_LIB_ITEM_RECENT && kind != (uint32_t)SEL_LIB_ITEM_LOCAL) { /* the pinned rows stay out of Recents */
        /* I906f2b: the Recents touch is a queued write; a source key carries its drill path after the id (I790) and Recents keeps the source */
        sel_wq_op* op = wq_new(e, wq_touch_run, wq_touch_done, m->args[1].v.s, NULL, NULL);

        if (op == NULL) {
            sel_engine_report_error(e, "library_busy", "COLLECTION_OPEN");
        } else {
            char* us = kind == (uint32_t)SEL_LIB_ITEM_SOURCE ? strpbrk(op->s[0], "\x1f\x1e") : NULL;

            if (us != NULL) *us = '\0';
            op->u1 = kind;
            op->n1 = (int64_t)time(NULL);
            wq_submit(e);
        }
    }
    if (!restore) {
        e->collection_opens++;
        e->coll_sort = (uint32_t)SEL_COLL_SORT_CUSTOM; /* I994d2: a new open starts from the stored order; Back / Forward keep the view */
        e->coll_desc = 0u;
        e->coll_filter[0] = '\0';
        e->coll_tag[0] = '\0';
        e->coll_genre[0] = '\0';
    }
    e->collection_kind = kind;
    snprintf(e->collection_key, sizeof e->collection_key, "%s", m->args[1].v.s);
    if (kind < (uint32_t)SEL_LIB_ITEM_KINDS) {
        e->rdc_next_kind = kind; /* I910: the page is built by a posted read, never on this thread */
        snprintf(e->rdc_next_key, sizeof e->rdc_next_key, "%s", e->collection_key);
        e->rdc_next_page = 1;
        e->rdc_next_follow = 0; /* 8C4F: a follow still waiting for the read slot must not turn this open into a follow (it could be dropped) */
    }
    if (e->rdc_next_page) coll_post(e);
}

static void wq_playlist_del_run(sel_library* lib, sel_wq_op* op) {
    op->rc = sel_library_playlist_del(lib, op->u1);
}

static void wq_playlist_del_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, "PLAYLIST_DEL");
    else folders_reload_posted(e);
}

static void cmd_PLAYLIST_DEL(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "PLAYLIST_DEL")) return;
    op = wq_new(e, wq_playlist_del_run, wq_playlist_del_done, NULL, NULL, NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "PLAYLIST_DEL");
        return;
    }
    op->u1 = (uint32_t)m->args[0].v.u;
    wq_submit(e);
}

/* DUI-P4-18: the catalogue changed under every listing; the pages reload on the new serial (I348). */
static void library_catalogue_changed(sel_engine* e) {
    lib_gen_flush(e);
    art_changed(e);
}

/* DUI-P4-18: Remove from Library. The song leaves the catalogue; its audio file is never touched. */
static void wq_library_remove_run(sel_library* lib, sel_wq_op* op) {
    uint32_t removed = 0;
    op->rc = sel_library_song_remove(lib, op->s[0], &removed);
}

static void wq_library_remove_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, "LIBRARY_REMOVE");
    else library_catalogue_changed(e);
}

static void cmd_LIBRARY_REMOVE(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    if (!folder_ready(e, "LIBRARY_REMOVE")) return;
    op = wq_new(e, wq_library_remove_run, wq_library_remove_done, m->args[0].v.s, NULL, NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "LIBRARY_REMOVE");
        return;
    }
    wq_submit(e);
}

/* DUI-P4-18 (Q16): Clear Library. Playback stops and the queue empties (its entries point into the catalogue being
 * dropped); playlists, ratings and notes go with the songs, settings stay. I951: the clear runs on the writer thread; the stop and the
 * queue clear follow in the done callback, once the catalogue is really gone. */
static void wq_library_clear_run(sel_library* lib, sel_wq_op* op) {
    uint32_t removed = 0;
    op->rc = sel_library_clear(lib, &removed);
}

static void wq_library_clear_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) {
        folder_report(e, op->rc, "LIBRARY_CLEAR");
        return;
    }
    cmd_STOP(e, NULL);
    cmd_QUEUE_CLEAR(e, NULL);
    library_catalogue_changed(e);
}

static void cmd_LIBRARY_CLEAR(sel_engine* e, const sel_message* m) {
    sel_wq_op* op;
    (void)m;
    if (!folder_ready(e, "LIBRARY_CLEAR")) return;
    op = wq_new(e, wq_library_clear_run, wq_library_clear_done, NULL, NULL, NULL);
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "LIBRARY_CLEAR");
        return;
    }
    wq_submit(e);
}

/* Copies a source's stats list into the engine's record: the list itself, and the legacy named fields the CLI and
 * the older tests read (I517: the tags are the contract, the fields stay until their readers move). */
static void record_sync_stats(sel_engine* e, const sel_tag* stats) {
    sel_sync_info* si = &e->sync_info;
    uint32_t i;

    for (i = 0; stats[i].tag != SEL_TAG_END && i + 1u < SEL_SYNC_STATS_MAX; i++) {
        uint32_t v = (uint32_t)stats[i].value;

        si->stats[i] = stats[i];
        switch (stats[i].tag) {
        case SEL_SYNC_LISTING_ROWS: si->listing_rows = v; break;
        case SEL_SYNC_SKIPPED_ROWS: si->skipped_rows = v; break;
        case SEL_SYNC_NEW_THIS_WEEK: si->new_this_week = v; break;
        case SEL_SYNC_NET_REQUESTS: si->net_requests = v; break;
        case SEL_SYNC_NET_BYTES: si->net_listing_bytes = v; break;
        case SEL_SYNC_CHANGELOGS: si->changelogs = v; break;
        case SEL_SYNC_CL_ADDED: si->cl_added = v; break;
        case SEL_SYNC_CL_REMOVED: si->cl_removed = v; break;
        case SEL_SYNC_CL_MOVED: si->cl_moved = v; break;
        case SEL_SYNC_CL_UPDATED: si->cl_updated = v; break;
        case SEL_SYNC_ZIP_BYTES: si->net_zip_bytes = v; break;
        case SEL_SYNC_UNPACK_PEAK_HEAP: si->net_unpack_peak_heap = v; break;
        case SEL_SYNC_CHANGELOGS_FETCHED: si->net_changelogs_fetched = v; break;
        case SEL_SYNC_CHANGELOGS_MISSING: si->net_changelogs_missing = v; break;
        case SEL_SYNC_SONGLENGTHS: si->songlengths = v; break;
        case SEL_SYNC_STIL_ENTRIES: si->stil_entries = v; break;
        case SEL_SYNC_SUBTUNES: si->subtunes = v; break;
        case SEL_SYNC_SONGLENGTHS_BYTES: si->net_songlengths_bytes = v; break;
        case SEL_SYNC_STIL_BYTES: si->net_stil_bytes = v; break;
        case SEL_SYNC_LISTING_DERIVED: si->net_listing_derived = v; break;
        case SEL_SYNC_LISTS: si->hippo_lists = v; break;
        case SEL_SYNC_PRG_FILES: si->prg_files = v; break;
        case SEL_SYNC_PRG_ENTRIES: si->prg_entries = v; break;
        case SEL_SYNC_PRG_DIVIDERS: si->prg_dividers = v; break;
        case SEL_SYNC_PRG_STEALTH: si->prg_stealth = v; break;
        case SEL_SYNC_PRG_SUBSONGS: si->prg_subsongs = v; break;
        default: break;
        }
    }
    si->stats[i].tag = SEL_TAG_END;
    si->stats[i].value = 0;
}

/* The sync itself, on the library job thread (I527): the source's own `sync` blocks on the network, so it must not run on
 * the shell thread. Its library requests (the catalogue batch) are serialised by the library's call lock, the same way
 * the scan's are, so they cannot deadlock against the job thread. */
static void sync_task(void* ctx) {
    sel_engine* e = ctx;
    sel_host host;

    sel_sync_host_bind(&host, &e->pl_host, &e->sync_ctx);
    e->sync_ok = e->sync_src->sync(&host, e->sync_arg, e->sync_now, e->sync_stats, SEL_SYNC_STATS_MAX);
    sel_sync_ctx_release(&e->sync_ctx);
}

/* Starts the sync on the library job thread; neither a scan nor a sync may be running. */
static void sync_start(sel_engine* e, const char* id, const char* arg, int64_t now) {
    sel_source_register_builtin();
    e->sync_src = sel_source_find(id);
    if (e->sync_src == NULL || e->sync_src->sync == NULL) {
        sel_engine_report_error(e, "unknown_source", id);
        return;
    }
    snprintf(e->sync_id, sizeof e->sync_id, "%s", id);
    snprintf(e->sync_arg, sizeof e->sync_arg, "%s", arg);
    e->sync_now = now;
    memset(&e->sync_ctx, 0, sizeof e->sync_ctx);
    e->sync_ctx.scfg.host = &e->pl_host;
    e->sync_ctx.scfg.lib = e->lib;
    e->sync_ctx.scfg.registry_count = e->registry_count;
    e->sync_ctx.scfg.registry_get = e->registry_get;
    e->sync_ctx.scfg.now = now;
    memset(e->sync_stats, 0, sizeof e->sync_stats);
    e->sync_stats[0].tag = SEL_TAG_END;
    memset(&e->sync_info, 0, sizeof e->sync_info);
    e->sync_ok = 0;
    e->sync_running = 1;
    if (!sel_library_task_start(e->lib, sync_task, e)) {
        e->sync_running = 0;
        sel_engine_report_error(e, "sync_failed", arg);
    }
}

/* Starts the oldest queued LIBRARY_SYNC, if the task slot is free (I527). */
static void sync_start_next(sel_engine* e) {
    char id[SEL_SOURCE_ID_MAX];
    char arg[SEL_BROWSE_PATH_MAX];
    int64_t now;

    while (!e->scan_running && !e->sync_running && e->sync_next_n > 0u) {
        memcpy(id, e->sync_next[0].id, sizeof id);
        memcpy(arg, e->sync_next[0].arg, sizeof arg);
        now = e->sync_next[0].now;
        e->sync_next_n--;
        memmove(&e->sync_next[0], &e->sync_next[1], (size_t)e->sync_next_n * sizeof e->sync_next[0]);
        sync_start(e, id, arg, now);
    }
}

/* LIBRARY_SYNC <source> <arg> [now]: runs the source's own `sync` (I517) on the library job thread (I527); the engine
 * knows no source by name. The shell loop never waits for it: sync_collect answers once the task ended. A LIBRARY_SYNC
 * while a scan or another sync runs waits in sync_next; only a full queue answers ERROR sync_busy. */
/* SOURCE_SEARCH <source> <query> (D-OS-3, row I406): asks the source's own search (its `search` hook, a site query, not
 * the local library) and answers one LIBRARY_RESULT per hit (SRC_KIND search; SRC_PATH is the song key `source:path`,
 * playable with OPEN), then one with SRC_KIND search_done and SRC_COUNT. The source is remembered as the pref
 * nothing is remembered (I1019a dropped search.last_source). Runs on the library job thread; source `*` fans out over every enabled
 * searchable source, one task per source (search_bucket). */
static void search_hit_tags(sel_search_hit* h, const char* source, uint32_t idx) {
    sel_tag* t = h->tags;

    t[0].tag = SEL_SRC_KEY;
    t[0].value = (uintptr_t)source;
    t[1].tag = SEL_SRC_KIND;
    t[1].value = (uintptr_t)"search";
    t[2].tag = SEL_SRC_PATH;
    t[2].value = (uintptr_t)h->key;
    t[3].tag = SEL_SRC_NAME;
    t[3].value = (uintptr_t)h->title;
    t[4].tag = SEL_SRC_ARTIST;
    t[4].value = (uintptr_t)h->artist;
    t[5].tag = SEL_SRC_FORMAT;
    t[5].value = (uintptr_t)h->format;
    t[6].tag = SEL_SRC_ALBUM;
    t[6].value = (uintptr_t)h->album;
    t[7].tag = SEL_SRC_DURATION;
    t[7].value = h->duration;
    t[8].tag = SEL_SRC_HIT_INDEX; /* YT-IDS-D4F7: row 0 starts a landing, so a UI replaces the section's earlier (cached or held) rows */
    t[8].value = idx;
    t[9].tag = SEL_TAG_END;
    t[9].value = 0;
}

/* I285u: a playlist hit is flagged by the format suffix " playlist"; the live row and the cached row both derive the flag here. */
static int format_is_playlist(const char* format) {
    size_t n = strlen(format);

    return n > 9u && strcmp(format + n - 9u, " playlist") == 0;
}

/* The one place a sink row becomes a hit (I285j2): all three engine sinks fill it, so a new field is added once. */
static void search_hit_fill(sel_search_hit* h, const char* key_source, const char* path, const char* title, const char* artist,
                            const char* format, const char* album, uint32_t duration) {
    snprintf(h->key, sizeof h->key, "%s:%s", key_source, path);
    snprintf(h->title, sizeof h->title, "%s", title);
    snprintf(h->artist, sizeof h->artist, "%s", artist);
    snprintf(h->format, sizeof h->format, "%s", format);
    snprintf(h->album, sizeof h->album, "%s", album != NULL ? album : "");
    h->duration = duration;
    h->playlist = format_is_playlist(format);
}

#if !defined(SEL_LI_THREAD)
static int search_row_ext(void* ctx, const char* path, const char* title, const char* artist, const char* format, const char* album,
                          uint32_t duration) {
    sel_engine* e = ctx;
    uint32_t i = e->search_n;
    sel_search_hit* h;

    if (i >= SEL_SEARCH_HITS_PER_SOURCE) {
        return 0;
    }
    h = &e->search_hit[i];
    search_hit_fill(h, e->search_source, path, title, artist, format, album, duration);
    search_hit_tags(h, e->search_source, 0u);
    e->search_n++;
    return 1;
}

static int search_row(void* ctx, const char* path, const char* title, const char* artist, const char* format) {
    return search_row_ext(ctx, path, title, artist, format, "", 0u);
}

static void search_task(void* ctx) {
    sel_engine* e = ctx;
    sel_host shost;
    sel_search_sink sink;

#if defined(SEL_LI_THREAD)
    if (!pthread_equal(pthread_self(), e->search_cmd_thread)) {
        e->search_worker_runs++;
    }
#endif
    sel_sync_host_bind(&shost, e->host, &e->search_ctx);
    sink.ctx = e;
    sink.row = search_row;
    sink.row_ext = search_row_ext;
    sink.row_art = NULL;
    e->search_rc = sel_source_search(&shost, e->search_source, e->search_query, &sink);
    sel_sync_ctx_release(&e->search_ctx);
}

#endif

static void view_reread(sel_engine* e, uint32_t source);

/* I1019b: the From sections follow the buckets; a shown Search view is rebuilt whenever a bucket changes. */
static void search_view_changed(sel_engine* e) {
    if (e->view.active && e->view.pub.source == SEL_VIEW_SEARCH) {
        search_reload(e);
        view_reread(e, SEL_VIEW_SEARCH);
    }
}

/* I1231b: live search result cache. A live source's answer is stored per (source, normalised query) in library.db (table
 * search_cache, src/library/db/search_cache.c). The next identical query lands the stored hits at once as a held section, the network
 * search runs behind it and its answer replaces them in place; a failed refresh reports the failure as before. Defaults (db.h): entries
 * older than SEL_SEARCH_CACHE_TTL_S = 7 days are not served, at most SEL_SEARCH_CACHE_CAP = 500 entries, least recently used
 * evicted. Synced catalogue sections (local FTS, a few ms) are not cached; a catalogue source that fell back to its live hook
 * (not synced) is. */
#define SEARCH_CACHE_BLOB_MAX \
    (2u + SEL_SEARCH_HITS_PER_SOURCE * (SEL_SEARCH_KEY_MAX + SEL_SEARCH_TEXT_MAX + 2u * SEL_SEARCH_ARTIST_MAX + SEL_SEARCH_FORMAT_MAX + 12u))

static int search_cache_wanted(const sel_engine* e, uint32_t b) {
    const sel_source* src = sel_source_find(e->search_bucket[b].id);

    return e->lib != NULL && src != NULL && ((src->flags & SEL_SOURCE_CATALOGUE_SEARCH) == 0u || e->search_bucket[b].solo);
}

/* The stored hits of (id, query) into out[]: NUL-terminated fields per hit. Blob v2 (I285j2) starts with the bytes 0x01 0x00 and
 * stores key, title, artist, format, album, duration (decimal); a blob without the marker is the old 4-field layout (a key never
 * starts with 0x01), read with album empty and duration 0. */
static uint32_t search_cache_load(const sel_host* host, sel_library* lib, const char* id, const char* query, sel_search_hit* out) {
    char* buf = (char*)host->mem_alloc(host, SEARCH_CACHE_BLOB_MAX, SEL_MEM_FAST);
    uint32_t len = 0, at = 0, n = 0;

    if (buf == NULL) {
        return 0;
    }
    if (sel_library_search_cache_get(lib, id, query, 0, buf, SEARCH_CACHE_BLOB_MAX, &len)) {
        unsigned nf = 4u;

        if (len >= 2u && buf[0] == 1 && buf[1] == 0) {
            nf = 6u;
            at = 2u;
        }
        while (n < SEL_SEARCH_HITS_PER_SOURCE && at < len) {
            const char* f[6];
            unsigned k;

            for (k = 0; k < nf; k++) {
                const char* z = (const char*)memchr(buf + at, 0, len - at);
                if (z == NULL) break;
                f[k] = buf + at;
                at = (uint32_t)(z - buf) + 1u;
            }
            if (k < nf) break;
            snprintf(out[n].key, sizeof out[n].key, "%s", f[0]);
            snprintf(out[n].title, sizeof out[n].title, "%s", f[1]);
            snprintf(out[n].artist, sizeof out[n].artist, "%s", f[2]);
            snprintf(out[n].format, sizeof out[n].format, "%s", f[3]);
            out[n].playlist = format_is_playlist(out[n].format);
            snprintf(out[n].album, sizeof out[n].album, "%s", nf == 6u ? f[4] : "");
            out[n].duration = nf == 6u ? (uint32_t)strtoul(f[5], NULL, 10) : 0u;
            n++;
        }
    }
    host->mem_free(host, buf);
    return n;
}

static void search_cache_store(const sel_host* host, sel_library* lib, const char* id, const char* query, const sel_search_hit* hit,
                               uint32_t n) {
    char* buf = (char*)host->mem_alloc(host, SEARCH_CACHE_BLOB_MAX, SEL_MEM_FAST);
    uint32_t len = 0, i;

    if (buf == NULL) {
        return;
    }
    buf[len++] = 1;
    buf[len++] = 0;
    for (i = 0; i < n; i++) {
        char dur[12];
        const char* f[6];
        unsigned k;

        snprintf(dur, sizeof dur, "%u", (unsigned)hit[i].duration);
        f[0] = hit[i].key;
        f[1] = hit[i].title;
        f[2] = hit[i].artist;
        f[3] = hit[i].format;
        f[4] = hit[i].album;
        f[5] = dur;
        for (k = 0; k < 6u; k++) {
            size_t l = strlen(f[k]) + 1u;
            memcpy(buf + len, f[k], l);
            len += (uint32_t)l;
        }
    }
    (void)sel_library_search_cache_put(lib, id, query, 0, buf, len);
    host->mem_free(host, buf);
}

/* The cached hits of bucket b go out as a held section (I1091 held: shown while the network search still runs). */
static void search_land_cached(sel_engine* e, uint32_t b, uint32_t n, const sel_search_hit* hit) {
    struct sel_search_bucket* bk = &e->search_bucket[b];
    sel_message r;
    uint32_t i;

    if (n == 0u) {
        return;
    }
    e->search_serial++;
    for (i = 0; i < n; i++) {
        if (hit != bk->hit) bk->hit[i] = hit[i];
        search_hit_tags(&bk->hit[i], bk->id, i);
        evt_init(&r, SEL_EVT_LIBRARY_RESULT);
        evt_tags(&r, bk->hit[i].tags);
        emit(e, &r);
    }
    bk->n = n;
    bk->held = 1;
    search_bucket_landed(e, bk);
    e->search_cache_hits++;
}

#if !defined(SEL_LI_THREAD)
/* Starts the library task for bucket `b` of the current query. */
static void search_start(sel_engine* e, uint32_t b) {
    snprintf(e->search_source, sizeof e->search_source, "%s", e->search_bucket[b].id);
    snprintf(e->search_query, sizeof e->search_query, "%s", e->search_wait_query);
    e->search_cur = b;
    e->search_task_gen = e->search_gen;
    e->search_bucket[b].state = SEARCH_RUNNING;
    e->search_n = 0; /* I1130a: no search_serial move; the staged hits show at search_collect, the list emptied in search_supersede (both builds) */
    e->search_rc = -1;
    memset(&e->search_ctx, 0, sizeof e->search_ctx);
    e->search_ctx.scfg.host = &e->pl_host; /* I285q: engine prefs (sources.youtube_login) reach the search plugin, as for play */
    e->search_ctx.scfg.lib = e->lib;
#if defined(SEL_LI_THREAD)
    e->search_cmd_thread = pthread_self();
#endif
    e->source_searches++;
    e->search_cached_n = 0;
    if (search_cache_wanted(e, b) && !e->search_bucket[b].held) { /* I1231b: the stored answer shows before the task runs */
        e->search_cached_n = search_cache_load(e->host, e->lib, e->search_source, e->search_query, e->search_bucket[b].hit);
        search_land_cached(e, b, e->search_cached_n, e->search_bucket[b].hit);
        if (e->search_cached_n > 0u) search_view_changed(e);
    }
    e->search_running = 1;
    if (!sel_library_task_start(e->lib, search_task, e)) {
        e->search_running = 0;
        e->search_bucket[b].state = SEARCH_FAILED;
        sel_engine_report_error(e, "search_failed", e->search_source);
    }
}

#endif

static int search_queued(const sel_engine* e) {
    uint32_t b;

    for (b = 0; b < e->search_buckets; b++) {
        if (e->search_bucket[b].state == SEARCH_QUEUED) {
            return 1;
        }
    }
    return 0;
}

#if defined(SEL_LI_THREAD)
/* I1044: every source of a fan-out searches on its own thread, so the answer takes as long as the slowest source, not the sum of all of
 * them (the one library job slot ran them one after another, so IA's metadata requests held back every source behind it). A job owns its
 * hits on the heap; the pump copies them into the bucket when the job is done and the query is still current. */
struct sel_search_job {
    struct sel_search_job* next;
    sel_engine* e;
    uint32_t gen, b, n, ms;
    int rc, started;
    uint64_t t0_ms;
    int timed_out; /* I1400b: the bucket already landed as failed; the thread is joined when it ends, its answer dropped */
    volatile unsigned cancel; /* the thread's net cancel generation: supersede moves it, a wait ends within one poll slice */
    volatile int done;
    pthread_t th;
    sel_sync_ctx ctx;
    char id[SEL_SOURCE_ID_MAX];
    char query[SEL_SEARCH_QUERY_MAX];
    sel_search_hit* hit;
    /* I1231b: cache != 0 stores a good answer; chit (NULL = no lookup) gets the stored hits before the network search, then cached = 1 */
    int cache, cached_landed;
    volatile int cached;
    uint32_t cn;
    sel_search_hit* chit;
    /* I1231: a grouped catalogue job searches nb sources in one library request; hit then holds nb * SEL_SEARCH_HITS_PER_SOURCE */
    uint32_t nb;
    uint32_t gb[SEL_LIB_GROUP_SOURCES_MAX];
    char gid[SEL_LIB_GROUP_SOURCES_MAX][SEL_SOURCE_ID_MAX];
    int grc[SEL_LIB_GROUP_SOURCES_MAX];
    uint32_t gn[SEL_LIB_GROUP_SOURCES_MAX];
};

/* I1231: grc of a grouped bucket the catalogue could not search as FTS words: the bucket runs its own hook next. */
#define SEARCH_GROUP_SOLO (-1000)

static uint64_t search_now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static int search_job_row_ext(void* ctx, const char* path, const char* title, const char* artist, const char* format,
                              const char* album, uint32_t duration) {
    struct sel_search_job* j = ctx;
    sel_search_hit* h;

    if (j->n >= SEL_SEARCH_HITS_PER_SOURCE) {
        return 0;
    }
    h = &j->hit[j->n++];
    search_hit_fill(h, j->id, path, title, artist, format, album, duration);
    return 1;
}

static int search_job_row(void* ctx, const char* path, const char* title, const char* artist, const char* format) {
    return search_job_row_ext(ctx, path, title, artist, format, "", 0u);
}

/* I285p-P4 (yt-dlp sites design 4): a hit's cover URL is stored as its song's cover_url, so the art path finds it once the song
 * shows or plays. Like the cache write, a busy library lock skips it (a later play stores it from the extras). */
static int search_job_row_art(void* ctx, const char* path, const char* cover_url) {
    struct sel_search_job* j = ctx;
    int was = sel_library_nowait(2);

    sel_library_cover_url_put(j->e->lib, j->id, path, cover_url);
    sel_library_nowait(was);
    return 1;
}

/* I1231: the sink of one source of a grouped job. */
typedef struct {
    struct sel_search_job* j;
    uint32_t i;
} search_group_sink;

static int search_group_row(void* ctx, const char* path, const char* title, const char* artist, const char* format) {
    search_group_sink* g = ctx;
    struct sel_search_job* j = g->j;
    sel_search_hit* h;

    if (j->gn[g->i] >= SEL_SEARCH_HITS_PER_SOURCE) {
        return 0;
    }
    h = &j->hit[g->i * SEL_SEARCH_HITS_PER_SOURCE + j->gn[g->i]++];
    search_hit_fill(h, j->gid[g->i], path, title, artist, format, "", 0u);
    return 1;
}

static void* search_group_main(void* arg) {
    struct sel_search_job* j = arg;
    sel_host shost;
    const sel_catalogue* cat;
    sel_search_sink sink[SEL_LIB_GROUP_SOURCES_MAX];
    search_group_sink gs[SEL_LIB_GROUP_SOURCES_MAX];
    const char* ids[SEL_LIB_GROUP_SOURCES_MAX];
    uint64_t t0 = search_now_ms();
    uint32_t i;
    int ran = -1;

    sel_net_set_cancel(&j->cancel, 0u);
    sel_sync_host_bind(&shost, j->e->host, &j->ctx);
    for (i = 0; i < j->nb; i++) {
        gs[i].j = j;
        gs[i].i = i;
        sink[i].ctx = &gs[i];
        sink[i].row = search_group_row;
        sink[i].row_ext = NULL;
        sink[i].row_art = NULL;
        ids[i] = j->gid[i];
        j->grc[i] = -1;
    }
    cat = shost.catalogue != NULL ? shost.catalogue(&shost) : NULL;
    if (cat != NULL && cat->search_many != NULL) {
        ran = cat->search_many(&shost, ids, j->nb, j->query, sink, j->grc);
    } else {
        ran = 0;
    }
    for (i = 0; i < j->nb; i++) {
        if (ran == 0) {
            j->grc[i] = SEARCH_GROUP_SOLO;
        } else if (ran < 0) {
            j->grc[i] = -1;
        }
    }
    sel_sync_ctx_release(&j->ctx);
    j->ms = (uint32_t)(search_now_ms() - t0);
    __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void* search_job_main(void* arg) {
    struct sel_search_job* j = arg;
    sel_host shost;
    sel_search_sink sink;
    uint64_t t0 = search_now_ms();

    sel_net_set_cancel(&j->cancel, 0u);
    sel_sync_host_bind(&shost, j->e->host, &j->ctx);
    sink.ctx = j;
    sink.row = search_job_row;
    sink.row_ext = search_job_row_ext;
    sink.row_art = search_job_row_art;
    /* I1231b: the cache never makes a search wait. The library's call lock is held for a whole library job (I782), e.g. the FTS
     * search of the same query; a busy lock skips the read (the network answer lands as before) or the write. */
    if (j->chit != NULL) {
        int was = sel_library_nowait(2); /* I285x: brief wait, so the fan-out's threads take turns instead of skipping */
        j->cn = search_cache_load(j->e->host, j->e->lib, j->id, j->query, j->chit);
        sel_library_nowait(was);
        __atomic_store_n(&j->cached, 1, __ATOMIC_RELEASE);
    }
    j->rc = sel_source_search(&shost, j->id, j->query, &sink);
    if (j->cache && j->rc >= 0 && j->cancel == 0u) {
        int was = sel_library_nowait(2); /* I285w: brief wait like the read; a skipped write lost the cache entry (flaky cached hit) */
        search_cache_store(j->e->host, j->e->lib, j->id, j->query, j->hit, j->n);
        sel_library_nowait(was);
    }
    sel_sync_ctx_release(&j->ctx);
    j->ms = (uint32_t)(search_now_ms() - t0);
    __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void search_job_free(sel_engine* e, struct sel_search_job* j) {
    e->host->mem_free(e->host, j->hit);
    if (j->chit != NULL) e->host->mem_free(e->host, j->chit);
    e->host->mem_free(e->host, j);
}

/* 1 when the running job (single or grouped) searches `id`. */
static int search_job_has(const struct sel_search_job* j, const char* id) {
    uint32_t i;

    if (j->nb == 0u) {
        return strcmp(j->id, id) == 0;
    }
    for (i = 0; i < j->nb; i++) {
        if (strcmp(j->gid[i], id) == 0) return 1;
    }
    return 0;
}

/* I1231: every queued catalogue-search bucket of the query goes into ONE job, one grouped library request, so the synced sections
 * fill at once instead of one LIKE scan of the whole library per source, one after another behind the library's call lock. */
static void search_start_group(sel_engine* e) {
    struct sel_search_job* j = NULL;
    struct sel_search_job* r;
    uint32_t b;

    for (b = 0; b < e->search_buckets; b++) {
        const sel_source* src;
        if (e->search_bucket[b].state != SEARCH_QUEUED || e->search_bucket[b].solo) {
            continue;
        }
        src = sel_source_find(e->search_bucket[b].id);
        if (src == NULL || (src->flags & SEL_SOURCE_CATALOGUE_SEARCH) == 0u) {
            continue;
        }
        for (r = e->search_jobs; r != NULL && !search_job_has(r, e->search_bucket[b].id); r = r->next) {
        }
        if (r != NULL) {
            continue; /* its superseded search is collected first */
        }
        if (j == NULL) {
            j = (struct sel_search_job*)e->host->mem_alloc(e->host, sizeof *j, SEL_MEM_FAST);
            if (j == NULL) return; /* the buckets stay queued and run one by one */
            memset(j, 0, sizeof *j);
            j->hit = (sel_search_hit*)e->host->mem_alloc(e->host, SEL_LIB_GROUP_SOURCES_MAX * SEL_SEARCH_HITS_PER_SOURCE * sizeof *j->hit,
                                                         SEL_MEM_FAST);
            if (j->hit == NULL) {
                e->host->mem_free(e->host, j);
                return;
            }
        }
        if (j->nb >= SEL_LIB_GROUP_SOURCES_MAX) {
            break;
        }
        j->gb[j->nb] = b;
        snprintf(j->gid[j->nb], sizeof j->gid[0], "%s", e->search_bucket[b].id);
        j->nb++;
    }
    if (j == NULL) {
        return;
    }
    j->e = e;
    j->gen = e->search_gen;
    snprintf(j->id, sizeof j->id, "%s", "(catalogue)");
    snprintf(j->query, sizeof j->query, "%s", e->search_wait_query);
    j->ctx.scfg.host = &e->pl_host;
    j->ctx.scfg.lib = e->lib;
    if (e->search_jobs == NULL) {
        e->search_t0_ms = search_now_ms();
    }
    for (b = 0; b < j->nb; b++) {
        e->search_bucket[j->gb[b]].state = SEARCH_RUNNING;
        e->source_searches++;
    }
    if (pthread_create(&j->th, NULL, search_group_main, j) != 0) {
        for (b = 0; b < j->nb; b++) {
            e->search_bucket[j->gb[b]].state = SEARCH_QUEUED;
            e->search_bucket[j->gb[b]].solo = 1;
        }
        search_job_free(e, j);
        return;
    }
    e->search_catalogue_groups++;
    e->search_worker_runs++;
    j->started = 1;
    j->next = e->search_jobs;
    e->search_jobs = j;
    e->search_running = 1;
}

/* Launches a thread for every queued bucket of the current query: the catalogue-search buckets as one grouped job, the rest one each. */
static void search_start_next(sel_engine* e) {
    uint32_t b, live = 0;
    struct sel_search_job* j;

    search_start_group(e);
    for (b = 0; b < e->search_buckets; b++) {
        if (e->search_bucket[b].state != SEARCH_QUEUED) {
            continue;
        }
        for (j = e->search_jobs; j != NULL && !search_job_has(j, e->search_bucket[b].id); j = j->next) {
        }
        if (j != NULL) {
            continue; /* a source runs one search at a time (its plugin reuses one cache file name): the superseded one is collected first */
        }
        j = (struct sel_search_job*)e->host->mem_alloc(e->host, sizeof *j, SEL_MEM_FAST);
        if (j != NULL) {
            memset(j, 0, sizeof *j);
            j->hit = (sel_search_hit*)e->host->mem_alloc(e->host, SEL_SEARCH_HITS_PER_SOURCE * sizeof *j->hit, SEL_MEM_FAST);
        }
        if (j == NULL || j->hit == NULL) {
            if (j != NULL) e->host->mem_free(e->host, j);
            e->search_bucket[b].state = SEARCH_FAILED;
            sel_engine_report_error(e, "out_of_memory", e->search_bucket[b].id);
            continue;
        }
        j->e = e;
        j->gen = e->search_gen;
        j->b = b;
        j->t0_ms = search_now_ms();
        snprintf(j->id, sizeof j->id, "%s", e->search_bucket[b].id);
        j->cache = search_cache_wanted(e, b);
        if (j->cache && !e->search_bucket[b].held) {
            j->chit = (sel_search_hit*)e->host->mem_alloc(e->host, SEL_SEARCH_HITS_PER_SOURCE * sizeof *j->chit, SEL_MEM_FAST);
        }
        snprintf(j->query, sizeof j->query, "%s", e->search_wait_query);
        j->ctx.scfg.host = &e->pl_host;
        j->ctx.scfg.lib = e->lib;
        if (e->search_jobs == NULL) {
            e->search_t0_ms = search_now_ms();
        }
        e->source_searches++;
        e->search_bucket[b].state = SEARCH_RUNNING;
        if (pthread_create(&j->th, NULL, search_job_main, j) != 0) {
            e->search_bucket[b].state = SEARCH_FAILED;
            sel_engine_report_error(e, "search_failed", j->id);
            search_job_free(e, j);
            continue;
        }
        e->search_worker_runs++;
        j->started = 1;
        j->next = e->search_jobs;
        e->search_jobs = j;
        e->search_running = 1;
    }
    for (j = e->search_jobs; j != NULL; j = j->next) {
        live += __atomic_load_n(&j->done, __ATOMIC_ACQUIRE) ? 0u : 1u;
    }
    if (live > e->search_peak) {
        e->search_peak = live;
    }
}

/* Cancels every search thread and joins it (engine destroy). */
static void search_jobs_end(sel_engine* e) {
    struct sel_search_job* j;

    for (j = e->search_jobs; j != NULL; j = j->next) {
        j->cancel++;
    }
    /* CTFIX-D4F7: the cancel does not reach a thread blocked in fread on a curl / yt-dlp pipe; killing the helper groups
     * gives it EOF, so the join is bounded instead of waiting out the 20 s curl / 60 s yt-dlp limit. */
    /* CTFIX-D4F7: unconditional, so the background yt-dlp resolver (ytr_start, own process group) also ends at quit. */
    sel_net_kill_children();
    while (e->search_jobs != NULL) {
        j = e->search_jobs;
        e->search_jobs = j->next;
        pthread_join(j->th, NULL);
        search_job_free(e, j);
    }
    e->search_running = 0;
}
#else
/* I1400f: speed class of a source's search. 0 = local or catalogue (answers from the db), 1 = network, 2 = a helper-backed slow
 * search (SEL_SOURCE_SLOW_SEARCH). Unknown ids rank 1 so a missing plugin fails in its normal place. */
static uint32_t search_speed_class(const char* id) {
    const sel_source* s = sel_source_find(id);

    if (s == NULL) return 1u;
    if ((s->flags & SEL_SOURCE_SLOW_SEARCH) != 0u) return 2u;
    if ((s->flags & SEL_SOURCE_CATALOGUE_SEARCH) != 0u || (s->flags & SEL_SOURCE_REMOTE) == 0u) return 0u;
    return 1u;
}

/* One library task per source, one at a time. I1400f: the queued bucket with the lowest speed class starts first (registry order
 * breaks ties), so local and catalogue sections land at once and a slow network source (modules.pl 8 s, Johan 2026-11-15) adds
 * its section last instead of holding every source queued behind it. */
static void search_start_next(sel_engine* e) {
    uint32_t b, i, best_class, c;

    while (!e->scan_running && !e->sync_running && !e->search_running) {
        b = e->search_buckets;
        best_class = 3u;
        for (i = 0; i < e->search_buckets; i++) {
            if (e->search_bucket[i].state != SEARCH_QUEUED) continue;
            c = search_speed_class(e->search_bucket[i].id);
            if (c < best_class) {
                best_class = c;
                b = i;
            }
        }
        if (b >= e->search_buckets) {
            return;
        }
        search_start(e, b); /* a start that fails marks its bucket failed; the next queued one is tried */
    }
}

#endif

static void search_cancel_flight(sel_engine* e);

/* A new query supersedes the one in flight: its buckets go, and search_cancel_flight drops its collect. */
static void search_supersede(sel_engine* e) {
    e->search_buckets = 0;
    e->search_serial++; /* I1130a: the list empties here, the one start bump; cancel and the threaded job start change nothing visible */
    search_cancel_flight(e);
}

/* The generation bump drops the collect of every search in flight; the cancel request ends its network wait. The buckets stay. */
static void search_cancel_flight(sel_engine* e) {
    e->search_gen++;
#if defined(SEL_LI_THREAD)
    {
        struct sel_search_job* j;

        for (j = e->search_jobs; j != NULL; j = j->next) {
            j->cancel++; /* I1044: the net waits of every search in flight end within one poll slice */
        }
    }
#endif
#if !defined(SEL_LI_THREAD)
    if (e->search_running) {
        /* Serial build only: the search owns the one library task slot. Threaded builds cancel through the job threads above;
         * the slot may hold a scan or sync, which a new query must not cancel. */
        sel_library_task_cancel_request(e->lib); /* I782: returns at once; the job thread notices at its next poll slice */
    }
#endif
}

/* Registered sources that have a search hook (the most buckets one fan-out can hold). */
static uint32_t search_source_count(void) {
    uint32_t i, n = 0;

    for (i = 0; i < sel_source_count(); i++) {
        const sel_source* src = sel_source_get(i);

        n += src != NULL && src->search != NULL;
    }
    return n;
}

/* I1035: the bucket array covers every searchable source. Idle only (the caller superseded the running query). 0: out of memory. */
static int search_buckets_ensure(sel_engine* e) {
    uint32_t want = search_source_count();
    struct sel_search_bucket* nb;

    if (want <= e->search_bucket_cap) {
        return 1;
    }
    nb = (struct sel_search_bucket*)e->host->mem_alloc(e->host, (size_t)want * sizeof *nb, SEL_MEM_FAST);
    if (nb == NULL) {
        return 0;
    }
    if (e->search_bucket != NULL) {
        e->host->mem_free(e->host, e->search_bucket);
    }
    e->search_bucket = nb;
    e->search_bucket_cap = want;
    e->search_buckets = 0;
    return 1;
}

static void search_bucket_set(sel_engine* e, const char* id) {
    uint32_t b = e->search_buckets++;

    snprintf(e->search_bucket[b].id, sizeof e->search_bucket[b].id, "%s", id);
    e->search_bucket[b].state = SEARCH_QUEUED;
    e->search_bucket[b].n = 0;
    e->search_bucket[b].held = 0;
    e->search_bucket[b].land = 0;
    e->search_bucket[b].solo = 0;
    e->search_bucket[b].at_ms = 0;
}

/* 1 when the `*` fan-out asks `src`. I1009r: the local source is the Library the UI searches next to the fan-out, so a From Local files
 * section would repeat every library row (Johan 2026-11-04); naming "local" alone still searches it. I1037: an unconfigured source is left out. */
static int search_fanout_wants(sel_engine* e, const sel_source* src) {
    return src != NULL && src->search != NULL && strcmp(src->id, "local") != 0 && !sel_library_csv_has(e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF], src->id) &&
           (src->search_ready == NULL || src->search_ready(&e->pl_host));
}

/* SOURCE_SEARCH <source> <query>; source `*` (I1019a) searches every enabled source that has a search hook, in registry order. */
static void search_run(sel_engine* e, const char* source, const char* query, const char* cmd) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", cmd);
        return;
    }
    search_supersede(e);
    sel_source_register_builtin();
    if (!search_buckets_ensure(e)) {
        sel_engine_report_error(e, "out_of_memory", cmd);
        return;
    }
    snprintf(e->search_wait_source, sizeof e->search_wait_source, "%s", source);
    snprintf(e->search_wait_query, sizeof e->search_wait_query, "%s", query);
    if (strcmp(source, "*") == 0) {
        uint32_t i;

        for (i = 0; query[0] != '\0' && i < sel_source_count() && e->search_buckets < e->search_bucket_cap; i++) {
            const sel_source* src = sel_source_get(i);

            if (search_fanout_wants(e, src)) {
                search_bucket_set(e, src->id);
            }
        }
    } else if (e->search_bucket_cap > 0) {
        search_bucket_set(e, source);
    }
    search_start_next(e); /* busy slot (scan, sync or the superseded search): the pump starts it after that task's collect */
    search_view_changed(e);
}

/* I1091 (I1038, I1086b): the library moved under the shown query. A re-run must never publish an empty intermediate state: with the same
 * bucket set, every bucket re-runs with its last answer held (search_bucket_shown), so the page keeps its hits and its scroll until each new
 * answer lands in place (search_land). A different bucket set (a source got configured or switched off) is a new answer: search_run. */
static void search_refresh(sel_engine* e) {
    uint32_t i, b = 0;
    int same = 1;

    sel_source_register_builtin();
    if (strcmp(e->search_wait_source, "*") == 0) {
        for (i = 0; same && i < sel_source_count(); i++) {
            const sel_source* src = sel_source_get(i);

            if (search_fanout_wants(e, src)) {
                same = b < e->search_buckets && strcmp(e->search_bucket[b].id, src->id) == 0;
                b++;
            }
        }
    } else {
        b = e->search_buckets == 1u && strcmp(e->search_bucket[0].id, e->search_wait_source) == 0 ? 1u : 0u;
    }
    if (!same || b != e->search_buckets || b == 0u) {
        char src[SEL_SOURCE_ID_MAX], qry[SEL_SEARCH_QUERY_MAX];

        snprintf(src, sizeof src, "%s", e->search_wait_source); /* the copies keep search_run's writes from aliasing its arguments */
        snprintf(qry, sizeof qry, "%s", e->search_wait_query);
        search_run(e, src, qry, "SOURCE_SEARCH");
        return;
    }
    search_cancel_flight(e);
    for (b = 0; b < e->search_buckets; b++) {
        struct sel_search_bucket* bk = &e->search_bucket[b];

        bk->held = bk->held || bk->state == SEARCH_DONE;
        bk->state = SEARCH_QUEUED;
    }
    search_start_next(e); /* nothing visible changed, so no search_view_changed; each landing rebuilds the view */
}

/* I285c: a helper outcome that changed (yt-dlp found missing) reaches the UI in the SOURCES rows. */
static void search_helper_state_publish(sel_engine* e, const char* id) {
    uint32_t runs = 0;
    const char* st = NULL;

    if (e->sources_asked && sel_source_stats(id, &runs, &st) && st != NULL && strcmp(st, e->helper_state_pub) != 0) {
        snprintf(e->helper_state_pub, sizeof e->helper_state_pub, "%s", st);
        cmd_SOURCES(e, NULL);
        e->state.sources_serial++;
    }
}

static void cmd_SOURCE_SEARCH(sel_engine* e, const sel_message* m) {
    search_run(e, m->args[0].v.s, m->args[1].v.s, "SOURCE_SEARCH");
}

/* MAC-MODLAND-SEARCH-NO-SKELETON: a catalogue source with no synced rows still ends its ask: search_done, count 0, SRC_SYNCED 0
 * (the SOURCES answer's "never synced"). Without it a single-source search page waited on "Searching" forever and never offered
 * the sync; the All sources view keeps drawing its state row from the bucket (I1053b, hidden by I1206). tags holds 5. */
static void search_done_unsynced(sel_engine* e, sel_tag* tags, const char* id) {
    sel_message r;
    tags[0].tag = SEL_SRC_KEY;
    tags[0].value = (uintptr_t)id;
    tags[1].tag = SEL_SRC_KIND;
    tags[1].value = (uintptr_t) "search_done";
    tags[2].tag = SEL_SRC_COUNT;
    tags[2].value = 0;
    tags[3].tag = SEL_SRC_SYNCED;
    tags[3].value = 0;
    tags[4].tag = SEL_TAG_END;
    tags[4].value = 0;
    evt_init(&r, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&r, tags);
    emit(e, &r);
}

#if defined(SEL_LI_THREAD)
/* The events of one finished search go out in the pump, copied into their bucket first (events point into the bucket). */
static void search_land_bucket(sel_engine* e, uint32_t b, const char* id, int rc, uint32_t n, const sel_search_hit* hit, uint32_t ms) {
    sel_message r;
    uint32_t i;

    e->search_serial++;
    search_helper_state_publish(e, id);
    e->search_bucket[b].held = 0; /* I1091: the new answer replaces the held one, whatever it is */
    e->search_bucket[b].ms = ms;
    e->search_bucket[b].at_ms = (uint32_t)(search_now_ms() - e->search_t0_ms);
    if (rc == SEL_CATALOGUE_NOT_SYNCED) { /* I1053b: not a failure, no error event; the section offers the sync */
        e->search_bucket[b].n = 0u;
        e->search_bucket[b].state = SEARCH_NOT_SYNCED;
        search_done_unsynced(e, e->search_bucket[b].done_tags, e->search_bucket[b].id);
        return;
    }
    if (rc < 0) {
        e->search_bucket[b].state = SEARCH_FAILED;
        sel_engine_report_error(e, sel_source_find(id) == NULL ? "unknown_source" : "search_failed", e->search_bucket[b].id);
        /* I285c: a failed search still ends the ask (search_done, count 0): the UI leaves "Searching" and can show the install hint */
        e->search_bucket[b].done_tags[0].tag = SEL_SRC_KEY;
        e->search_bucket[b].done_tags[0].value = (uintptr_t)e->search_bucket[b].id;
        e->search_bucket[b].done_tags[1].tag = SEL_SRC_KIND;
        e->search_bucket[b].done_tags[1].value = (uintptr_t) "search_done";
        e->search_bucket[b].done_tags[2].tag = SEL_SRC_COUNT;
        e->search_bucket[b].done_tags[2].value = 0;
        e->search_bucket[b].done_tags[3].tag = SEL_TAG_END;
        e->search_bucket[b].done_tags[3].value = 0;
        evt_init(&r, SEL_EVT_LIBRARY_RESULT);
        evt_tags(&r, e->search_bucket[b].done_tags);
        emit(e, &r);
        return;
    }
    for (i = 0; i < n; i++) {
        e->search_bucket[b].hit[i] = hit[i];
        search_hit_tags(&e->search_bucket[b].hit[i], e->search_bucket[b].id, i);
        evt_init(&r, SEL_EVT_LIBRARY_RESULT);
        evt_tags(&r, e->search_bucket[b].hit[i].tags);
        emit(e, &r);
    }
    e->search_bucket[b].n = n;
    e->search_bucket[b].state = SEARCH_DONE;
    search_bucket_landed(e, &e->search_bucket[b]);
    e->search_bucket[b].done_tags[0].tag = SEL_SRC_KEY;
    e->search_bucket[b].done_tags[0].value = (uintptr_t)e->search_bucket[b].id;
    e->search_bucket[b].done_tags[1].tag = SEL_SRC_KIND;
    e->search_bucket[b].done_tags[1].value = (uintptr_t) "search_done";
    e->search_bucket[b].done_tags[2].tag = SEL_SRC_COUNT;
    e->search_bucket[b].done_tags[2].value = n;
    e->search_bucket[b].done_tags[3].tag = SEL_TAG_END;
    e->search_bucket[b].done_tags[3].value = 0;
    evt_init(&r, SEL_EVT_LIBRARY_RESULT);
    evt_tags(&r, e->search_bucket[b].done_tags);
    emit(e, &r);
}

/* Lands a finished job: its one bucket, or every bucket of a grouped catalogue job. A grouped bucket the catalogue could not
 * search (not synced: aminet and zxart then fall back to their live site; not FTS words) is queued again for its own hook. */
static void search_land(sel_engine* e, struct sel_search_job* j) {
    uint32_t i;

    if (j->nb == 0u) {
        search_land_bucket(e, j->b, j->id, j->rc, j->n, j->hit, j->ms);
        return;
    }
    for (i = 0; i < j->nb; i++) {
        uint32_t b = j->gb[i];
        if (j->grc[i] == SEARCH_GROUP_SOLO || j->grc[i] == SEL_CATALOGUE_NOT_SYNCED) {
            e->search_bucket[b].state = SEARCH_QUEUED;
            e->search_bucket[b].solo = 1;
            continue;
        }
        search_land_bucket(e, b, j->gid[i], j->grc[i] < 0 ? -1 : 0, j->gn[i], j->hit + i * SEL_SEARCH_HITS_PER_SOURCE, j->ms);
    }
}

/* I285d: the cap of one search job. A search naming one source, or a source declaring SEL_SOURCE_SLOW_SEARCH (yt-dlp, 11-15 s), gets the long cap
 * even inside the "*" fan-out; every other fan-out source keeps the 12 s one, so its rows land first. */
static uint32_t search_cap_ms(const sel_engine* e, const char* id) {
    const sel_source* s = sel_source_find(id);

    if (strcmp(e->search_wait_source, "*") != 0 || (s != NULL && (s->flags & SEL_SOURCE_SLOW_SEARCH) != 0u)) return e->search_timeout_one_ms;
    return e->search_timeout_ms;
}

/* Pump side of SOURCE_SEARCH: each section lands as its own source answers, in arrival order. */
static void search_collect(sel_engine* e) {
    struct sel_search_job** pj = &e->search_jobs;
    int landed = 0, cached = 0;

    while (*pj != NULL) {
        struct sel_search_job* j = *pj;

        if (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
            /* I1400b: one slow source (modulespl, ~10 s) must not hold the whole search open. Past the timeout its section lands as
             * failed; the thread is cancelled (net waits end) and joined later without landing. Grouped catalogue jobs are local. */
            if (j->nb == 0u && !j->timed_out && j->gen == e->search_gen && search_now_ms() - j->t0_ms >= search_cap_ms(e, j->id)) {
                j->timed_out = 1;
                j->cancel++;
                search_land_bucket(e, j->b, j->id, -1, 0u, NULL, (uint32_t)(search_now_ms() - j->t0_ms));
                landed = 1;
            }
            if (j->chit != NULL && !j->cached_landed && j->gen == e->search_gen && __atomic_load_n(&j->cached, __ATOMIC_ACQUIRE)) {
                j->cached_landed = 1; /* I1231b: the stored answer shows now; the network answer replaces it when it lands */
                search_land_cached(e, j->b, j->cn, j->chit);
                cached |= j->cn > 0u;
            }
            pj = &j->next;
            continue;
        }
        *pj = j->next;
        pthread_join(j->th, NULL);
        if (j->timed_out) {
            /* already landed as failed */
        } else if (j->gen != e->search_gen) {
            e->search_stale_drops++; /* a superseded query: no events, its buckets are gone */
        } else {
            search_land(e, j);
            landed = 1;
        }
        search_job_free(e, j);
    }
    e->search_running = 0;
    for (pj = &e->search_jobs; *pj != NULL; pj = &(*pj)->next) {
        e->search_running |= !(*pj)->timed_out;
    }
    if (search_queued(e)) {
        search_start_next(e); /* a bucket held back behind its source's superseded search starts now */
    }
    if (cached && !landed) {
        search_view_changed(e);
    }
    if (landed) {
        if (!e->search_running && !search_queued(e)) {
            e->search_wall_ms = (uint32_t)(search_now_ms() - e->search_t0_ms);
        }
        scan_start_next(e);
        sync_start_next(e);
        search_view_changed(e);
    }
}
#else
/* Pump side of SOURCE_SEARCH: the events go out from the pump thread only. */
static void search_collect(sel_engine* e) {
    sel_message r;
    uint32_t i, b;

    if (!e->search_running || e->lib == NULL || !sel_library_task_take(e->lib)) {
        return;
    }
    e->search_running = 0;
    if (e->search_task_gen != e->search_gen) {
        e->search_stale_drops++; /* a superseded query: no events, no view change, its buckets are gone */
    } else {
        b = e->search_cur;
        e->search_serial++;
        search_helper_state_publish(e, e->search_source);
        e->search_bucket[b].held = 0; /* I1091: the new answer replaces the held one, whatever it is */
        if (e->search_rc == SEL_CATALOGUE_NOT_SYNCED) { /* I1053b: not a failure, no error event; the section offers the sync */
            e->search_bucket[b].n = 0u;
            e->search_bucket[b].state = SEARCH_NOT_SYNCED;
            search_done_unsynced(e, e->search_done_tags, e->search_bucket[b].id);
        } else if (e->search_rc < 0) {
            e->search_bucket[b].state = SEARCH_FAILED;
            sel_engine_report_error(e, sel_source_find(e->search_source) == NULL ? "unknown_source" : "search_failed",
                                    e->search_source);
            /* I285c: a failed search still ends the ask, so the UI leaves "Searching" (and shows the helper's install hint when one is missing) */
            e->search_done_tags[0].tag = SEL_SRC_KEY;
            e->search_done_tags[0].value = (uintptr_t)e->search_bucket[b].id;
            e->search_done_tags[1].tag = SEL_SRC_KIND;
            e->search_done_tags[1].value = (uintptr_t)"search_done";
            e->search_done_tags[2].tag = SEL_SRC_COUNT;
            e->search_done_tags[2].value = 0;
            e->search_done_tags[3].tag = SEL_TAG_END;
            e->search_done_tags[3].value = 0;
            evt_init(&r, SEL_EVT_LIBRARY_RESULT);
            evt_tags(&r, e->search_done_tags);
            emit(e, &r);
        } else {
            /* The events point into the bucket, not the landing: the next source's task starts below and rewrites the landing while these
             * events still sit in the queue. A bucket is rewritten only by a later query's collect. */
            if (search_cache_wanted(e, b)) {
                search_cache_store(e->host, e->lib, e->search_source, e->search_query, e->search_hit, e->search_n);
            }
            for (i = 0; i < e->search_n; i++) {
                e->search_bucket[b].hit[i] = e->search_hit[i];
                search_hit_tags(&e->search_bucket[b].hit[i], e->search_bucket[b].id, i);
                evt_init(&r, SEL_EVT_LIBRARY_RESULT);
                evt_tags(&r, e->search_bucket[b].hit[i].tags);
                emit(e, &r);
            }
            e->search_bucket[b].n = e->search_n;
            e->search_bucket[b].state = SEARCH_DONE;
            search_bucket_landed(e, &e->search_bucket[b]);
            e->search_done_tags[0].tag = SEL_SRC_KEY;
            e->search_done_tags[0].value = (uintptr_t)e->search_bucket[b].id;
            e->search_done_tags[1].tag = SEL_SRC_KIND;
            e->search_done_tags[1].value = (uintptr_t)"search_done";
            e->search_done_tags[2].tag = SEL_SRC_COUNT;
            e->search_done_tags[2].value = e->search_n;
            e->search_done_tags[3].tag = SEL_TAG_END;
            e->search_done_tags[3].value = 0;
            evt_init(&r, SEL_EVT_LIBRARY_RESULT);
            evt_tags(&r, e->search_done_tags);
            emit(e, &r);
        }
    }
    scan_start_next(e);
    sync_start_next(e);
    search_start_next(e);
    search_view_changed(e);
}

#endif

static void sync_request(sel_engine* e, const char* id, const char* arg, int64_t now) {
    if (!e->scan_running && !e->sync_running) {
        sync_start(e, id, arg, now);
        return;
    }
    if (e->sync_next_n >= SEL_SYNC_QUEUE) {
        sel_engine_report_error(e, "sync_busy", id);
        return;
    }
    snprintf(e->sync_next[e->sync_next_n].id, sizeof e->sync_next[0].id, "%s", id);
    snprintf(e->sync_next[e->sync_next_n].arg, sizeof e->sync_next[0].arg, "%s", arg);
    e->sync_next[e->sync_next_n].now = now;
    e->sync_next_n++;
}

static void cmd_LIBRARY_SYNC(sel_engine* e, const sel_message* m) {
    const sel_source* src;
    int64_t now;

    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "LIBRARY_SYNC");
        return;
    }
    sel_source_register_builtin();
    src = sel_source_find(m->args[0].v.s);
    if (src == NULL || src->sync == NULL) {
        sel_engine_report_error(e, "unknown_source", m->args[0].v.s);
        return;
    }
    now = m->argc > 2 ? (int64_t)m->args[2].v.u : (int64_t)time(NULL);
    sync_request(e, m->args[0].v.s, m->args[1].v.s, now);
}

/* I1234: 1 when the folders tree text holds a top level folder called `name` ("F <id> <name>" with no indent). */
static int tree_has_top_folder(const char* tree, const char* name) {
    size_t nl = strlen(name);
    const char* l = tree;

    while (l != NULL && *l != '\0') {
        const char* end = strchr(l, '\n');
        size_t len = end != NULL ? (size_t)(end - l) : strlen(l);
        const char* after;

        if (len > 2u && l[0] == 'F' && l[1] == ' ') {
            after = l + 2;
            while (after < l + len && *after >= '0' && *after <= '9') after++;
            if (after < l + len && *after == ' ' && (size_t)(l + len - (after + 1)) == nl && memcmp(after + 1, name, nl) == 0) {
                return 1;
            }
        }
        l = end != NULL ? end + 1 : NULL;
    }
    return 0;
}

/* 1 while a sync of `id` runs or waits in the queue, so a second open does not queue it twice. */
static int sync_pending(const sel_engine* e, const char* id) {
    uint32_t i;

    if (e->sync_running && strcmp(e->sync_id, id) == 0) return 1;
    for (i = 0; i < e->sync_next_n; i++) {
        if (strcmp(e->sync_next[i].id, id) == 0) return 1;
    }
    return 0;
}

/* I1058: opening the Playlists view syncs every PLAYLISTS_ONLY source that is enabled and due, the way a Sync click on its old
 * Sources row did; its lists land in the tree as a read-only folder named after the source (hippo_sync.c FOLDER_NAME).
 * I1234: the sync time stands for that folder, so a source whose folder is missing from the tree is due whatever the time
 * says (a library synced before I1058 holds a recent sync.hippo and no HippoPlayer folder). Runs when the folders answer
 * of the view-open lands, so rd_fold_text is the tree as stored. library.sync_stale_days=0 (automatic syncs off) still
 * syncs nothing. */
static void lists_sync_row(void* ctx, const char* id, const char* name, const char* home, int remote) {
    sel_engine* e = ctx;
    const sel_source* src = sel_source_find(id);
    int64_t synced, snoozed;
    uint32_t days = (uint32_t)strtoul(e->prefs.value[SEL_PREF_LIBRARY_SYNC_STALE_DAYS], NULL, 10);
    int due;

    if (days == 0u || src == NULL || (src->flags & SEL_SOURCE_PLAYLISTS_ONLY) == 0u || src->sync == NULL || !remote || e->lib == NULL ||
        sel_library_csv_has(e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF], id) || sync_pending(e, id)) {
        return;
    }
    synced = sync_time_get(e, id);
    snoozed = sel_source_snooze_at(e->prefs.value[SEL_PREF_LIBRARY_SYNC_SNOOZED], id);
    due = sel_source_sync_due(synced, snoozed, (int64_t)time(NULL), days);
    if (due || (name != NULL && !tree_has_top_folder(e->rd_fold_text, name))) {
        e->lists_syncs++;
        sync_request(e, id, home != NULL ? home : "", (int64_t)time(NULL));
    }
}

static void lists_sync_due(sel_engine* e) {
    (void)sel_source_each(lists_sync_row, e);
}

/* Pump side of LIBRARY_SYNC: everything the synchronous command did after the sync runs here, on the shell thread,
 * because events are emitted only from the pump. */
static void sync_collect(sel_engine* e) {
    if (!e->sync_running || e->lib == NULL || !sel_library_task_take(e->lib)) {
        return;
    }
    e->sync_running = 0;
    art_changed(e); /* a failed sync may still have stored albums */
    record_sync_stats(e, e->sync_stats);
    if (e->sync_ok) {
        sync_time_set(e, e->sync_id, e->sync_now);
    }
    if (e->sync_ok && (e->sync_src->flags & SEL_SOURCE_NEW_THIS_WEEK)) {
        persist_new_this_week(e, e->sync_info.new_this_week);
    }
    if (!e->sync_ok) {
        sel_engine_report_error(e, "sync_failed", e->sync_arg);
    } else {
        emit_library_path(e, e->sync_arg, e->sync_info.listing_rows);
        if ((e->sync_src->flags & SEL_SOURCE_PLAYLISTS_ONLY) != 0u) {
            folders_reload_posted(e); /* I1058: its lists are playlists now */
        }
    }
    scan_start_next(e);
    sync_start_next(e);
    search_start_next(e);
}

/* LIBRARY_FETCH <source>:<path>[#md5=<hex>]: fetches the file and its companions into the library's
 * file cache through cfg.library (I165, I166, I166a). The answer is a LIBRARY_RESULT carrying the cache
 * path and the number of files delivered; a wrong md5 on every mirror answers ERROR md5_mismatch. */
static void fetch_run(sel_engine* e) {
    sel_net_set_cancel(&e->fetch_cancel, e->fetch_start);
    e->fetch_rc = sel_library_fetch_ex(e->lib, e->fetch_key, e->fetch_rules, e->fetch_out, sizeof e->fetch_out, &e->fetch_files, &e->fetch_watch);
    sel_net_set_cancel(NULL, 0);
}

/* I1416b: the download runs on rd_fetch, not the pump; the pump takes the answer (see the rd_fetch take in the pass). */
static void cmd_LIBRARY_FETCH(sel_engine* e, const sel_message* m) {
    if (e->lib == NULL) {
        sel_engine_report_error(e, "no_library", "LIBRARY_FETCH");
        return;
    }
    if (!lib_read_idle(&e->rd_fetch) || strlen(m->args[0].v.s) >= sizeof e->fetch_key) {
        sel_engine_report_error(e, "library_busy", "LIBRARY_FETCH");
        return;
    }
    snprintf(e->fetch_key, sizeof e->fetch_key, "%s", m->args[0].v.s);
    sel_companion_rules(e->registry_count, e->registry_get, e->fetch_rules, sizeof e->fetch_rules);
    e->fetch_start = e->fetch_cancel;
    memset(&e->fetch_watch, 0, sizeof e->fetch_watch);
    e->fetch_watch.gen = &e->fetch_cancel;
    e->fetch_watch.start = e->fetch_start;
    e->fetch_files = 0;
    lib_read_post(e, &e->rd_fetch, fetch_run);
}

/* ---- view ------------------------------------------------------------ */

/* Row callback of the view (I174a): the stored vote count of a song key, as text. The count is the sticker "votes" of
 * the song key, the same per-song store as the sticker "vote" (the user's own choice). */
static uint64_t art_key(const char* path);

/* I906g: answers from the vote cache; a miss returns 0 and queues the key for the rd_vote read, which moves votes_generation when it lands. */
static int view_votes(void* ctx, const char* path, char* out) {
    sel_engine* e = ctx;
    char key[SEL_DEFERRED_PATH_MAX + 8];
    uint64_t h;
    size_t len;
    uint32_t i;

    song_key(path, key, sizeof key);
    if (key[0] == '\0') return 0;
    h = art_key(key);
    for (i = 0; i < (uint32_t)SEL_VOTE_CACHE; i++) {
        if (e->vc_state[i] != 0u && e->vc_key[i] == h) {
            if (e->vc_state[i] != 2u) return 0;
            snprintf(out, SEL_VIEW_VOTES_MAX, "%s", e->vc_val[i]);
            return 1;
        }
    }
    for (i = 0; i < e->vw_n; i++) {
        if (e->vw_hash[i] == h) return 0;
    }
    len = strlen(key) + 1u;
    if (e->vw_n >= (uint32_t)SEL_VOTE_BATCH || e->vw_len + len > (size_t)SEL_VOTE_BLK) return 0; /* the landing read moves the generation: asked again */
    memcpy(e->vw_blk + e->vw_len, key, len);
    e->vw_len += (uint32_t)len;
    e->vw_hash[e->vw_n++] = h;
    return 0;
}

/* Read thread. */
static void vote_run(sel_engine* e) {
    uint32_t i;
    size_t off = 0u;
    char v[SEL_STICKER_VALUE_MAX];

    for (i = 0; i < e->vj_n; i++) {
        const char* k = e->vj_blk + off;
        off += strlen(k) + 1u;
        e->vj_state[i] = 1u;
        if (sel_library_sticker_get(e->lib, k, "votes", v, sizeof v) && snprintf(e->vj_val[i], SEL_VIEW_VOTES_MAX, "%s", v) < (int)SEL_VIEW_VOTES_MAX) { /* a value too long for a count is not one */
            e->vj_state[i] = 2u;
        }
    }
}

static void vote_post(sel_engine* e) {
    if (e->lib == NULL || e->vw_n == 0u || !lib_read_idle(&e->rd_vote)) return;
    memcpy(e->vj_blk, e->vw_blk, e->vw_len);
    memcpy(e->vj_hash, e->vw_hash, e->vw_n * sizeof e->vw_hash[0]);
    e->vj_n = e->vw_n;
    e->vj_epoch = e->vote_epoch;
    e->vw_n = 0u;
    e->vw_len = 0u;
    lib_read_post(e, &e->rd_vote, vote_run);
}

static void vote_publish(sel_engine* e) {
    uint32_t i;

    e->vote_reads++;
    if (e->vj_epoch != e->vote_epoch) return; /* a vote write overtook the read */
    for (i = 0; i < e->vj_n; i++) {
        uint32_t at = e->vc_head++ % (uint32_t)SEL_VOTE_CACHE;
        e->vc_key[at] = e->vj_hash[i];
        e->vc_state[at] = e->vj_state[i];
        memcpy(e->vc_val[at], e->vj_val[i], SEL_VIEW_VOTES_MAX);
    }
    e->votes_generation++;
}

/* I1388L: answers from the star cache; a miss returns 0 and queues the key for the rd_star read. */
static uint32_t view_stars(void* ctx, const char* ref, int is_key) {
    sel_engine* e = ctx;
    char key[SEL_DEFERRED_PATH_MAX + 8];

    if (is_key) return sel_star_get(&e->stars, ref);
    song_key(ref, key, sizeof key);
    return sel_star_get(&e->stars, key);
}

/* Read thread: the ratings of the queued keys in one request. */
static void star_run(sel_engine* e) {
    char vals[SEL_STAR_BATCH * 4u];
    uint32_t i, got = 0u;
    size_t off = 0u;

    e->sj_got = 0u;
    if (!sel_library_rating_get_many(e->lib, e->sj_blk, vals, sizeof vals, &got)) return;
    for (i = 0; i < got && i < e->sj_n; i++) {
        e->sj_stars[i] = (uint8_t)atoi(vals + off); /* "" is unrated: 0 */
        off += strlen(vals + off) + 1u;
    }
    e->sj_got = i;
}

static void star_post(sel_engine* e) {
    if (e->lib == NULL || e->stars.want_n == 0u || !lib_read_idle(&e->rd_star)) return;
    e->sj_n = sel_star_take(&e->stars, e->sj_blk, (uint32_t)sizeof e->sj_blk, e->sj_hash);
    e->sj_epoch = e->star_epoch;
    if (e->sj_n > 0u) lib_read_post(e, &e->rd_star, star_run);
}

static void star_publish(sel_engine* e) {
    uint32_t i;

    for (i = 0; i < e->sj_n; i++) {
        if (e->sj_epoch == e->star_epoch && i < e->sj_got) {
            sel_star_fill(&e->stars, e->sj_hash[i], e->sj_stars[i]);
        } else {
            sel_star_forget(&e->stars, e->sj_hash[i]); /* overtaken by a RATE, or the read failed: asked again */
        }
    }
    e->stars.generation++;
}

/* The published queue ratings: read again from the cache when the queue or a rating moved. */
static void star_queue_publish(sel_engine* e) {
    uint32_t i, n = e->queue.count < SEL_QUEUE_STARS_MAX ? e->queue.count : SEL_QUEUE_STARS_MAX;

    if (e->lib != NULL && (n != e->qstars_n || e->qstars_ver != e->queue.version || e->qstars_gen != e->stars.generation)) {
        for (i = 0; i < n; i++) e->qstars[i] = (uint8_t)view_stars(e, sel_queue_path(&e->queue, i), 0);
        e->qstars_n = n;
        e->qstars_ver = e->queue.version;
        e->qstars_gen = e->stars.generation;
    }
    e->state.queue_stars = e->lib != NULL ? e->qstars : NULL;
    e->state.queue_stars_n = e->lib != NULL ? e->qstars_n : 0u;
}

static void wq_votes_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc) {
        memset(e->vc_state, 0, sizeof e->vc_state); /* I906g: the stored counts are stale */
        e->vote_epoch++;
        e->votes_generation++;
    }
}

/* Pump thread: a finished vote request that carries a count is stored as the sticker "votes" of the song it was made
 * for, so the playlist row shows it (and it survives a restart). A failed or refused request keeps the stored value. */
static void vote_store(sel_engine* e) {
    sel_vote_result vr;

    if (e->lib == NULL || e->vote_song[0] == '\0') return;
    sel_library_vote_result(e->lib, &vr);
    if (vr.seq == e->vote_seen) return;
    e->vote_seen = vr.seq;
    if (vr.status == SEL_VOTE_OK && strcmp(vr.mkey, e->vote_mkey) == 0) {
        char text[SEL_VIEW_VOTES_MAX];

        snprintf(text, sizeof text, "%u", vr.count);
        if (wq_new(e, wq_sticker_set_run, wq_votes_done, e->vote_song, "votes", text) != NULL) wq_submit(e); /* I906f */
    }
}

static uint64_t art_key(const char* path) {
    uint64_t h = 1469598103934665603ull;

    for (; *path != '\0'; path++) {
        h = (h ^ (uint8_t)*path) * 1099511628211ull;
    }
    return h != 0u ? h : 1u;
}

static sel_art_ent* art_find_key(sel_engine* e, uint64_t key) {
    uint32_t i;

    for (i = 0; i < (uint32_t)SEL_ART_CACHE; i++) {
        if (e->art_cache[i].key == key) return &e->art_cache[i];
    }
    return NULL;
}

/* I906d: the albums or their artwork may have changed (scan, sync, catalogue change): every cached id is stale, a read in flight is dropped. */
static void art_changed(sel_engine* e) {
    e->art_generation++;
    e->art_epoch++;
    e->art_head = 0u;
    memset(e->art_cache, 0, sizeof e->art_cache);
    txt_changed(e);
}

/* Row callback of the view (DUI-P4-4): the artwork id of a queue path, albums.id of its songs row's album, through the
 * same provider the UI's artwork worker uses; 0 when the song has no album. I906d: answers from the cache; a miss returns 0 and queues
 * the path for the rd_art read, which moves art_generation when it lands so the view asks again. */
static uint32_t view_art_id(void* ctx, const char* path) {
    sel_engine* e = ctx;
    uint64_t key = art_key(path);
    sel_art_ent* c = art_find_key(e, key);
    size_t len = strlen(path) + 1u;
    uint32_t i, off = 0u;

    if (c != NULL) return c->album;
    for (i = 0; i < e->art_want_n; i++) {
        if (e->art_want_key[i] == key) return 0u;
    }
    if (e->art_want_n >= (uint32_t)SEL_ART_BATCH || e->art_want_len + len > (size_t)SEL_ART_BLK) {
        e->art_want_more = 1u; /* the batch is full: the landing read moves art_generation and the view asks for the rest */
        return 0u;
    }
    off = e->art_want_len;
    memcpy(e->art_want + off, path, len);
    e->art_want_len += (uint32_t)len;
    e->art_want_key[e->art_want_n++] = key;
    return 0u;
}

static int view_art_artist(void* ctx, uint32_t album, char* out, uint32_t cap) {
    sel_engine* e = ctx;
    uint32_t i;

    for (i = 0; i < (uint32_t)SEL_ART_CACHE; i++) {
        if (e->art_cache[i].key != 0u && e->art_cache[i].album == album && e->art_cache[i].artist[0] != '\0') {
            snprintf(out, cap, "%s", e->art_cache[i].artist);
            return 1;
        }
    }
    return 0;
}

/* Runs on the read thread (inline without threads): resolves the queued batch. */
static void art_run(sel_engine* e) {
    sel_ui_art art;
    const char* p = e->art_job;
    uint32_t i;

    memset(&art, 0, sizeof art);
    sel_library_art_provider(e->lib, &art);
    for (i = 0; i < e->art_job_n; i++) {
        sel_art_ent* r = &e->art_res[i];
        int64_t id = art.find != NULL ? art.find(art.ctx, p) : 0;

        memset(r, 0, sizeof *r);
        r->key = e->art_job_key[i];
        r->album = id > 0 ? (uint32_t)id : 0u;
        if (r->album != 0u) (void)sel_library_album_artist(e->lib, (int64_t)r->album, r->artist, sizeof r->artist);
        p += strlen(p) + 1u;
    }
}

/* Pump: starts the read for the paths the view queued since the last one (skipping any that landed meanwhile). */
static void art_post(sel_engine* e) {
    uint32_t i;
    size_t off = 0u;

    if (e->lib == NULL || e->art_want_n == 0u || !lib_read_idle(&e->rd_art)) return;
    e->art_job_n = 0u;
    e->art_job_epoch = e->art_epoch;
    {
        size_t out = 0u;

        off = 0u;
        for (i = 0; i < e->art_want_n; i++) {
            const char* p = e->art_want + off;
            size_t len = strlen(p) + 1u;

            if (art_find_key(e, e->art_want_key[i]) == NULL) {
                memcpy(e->art_job + out, p, len);
                out += len;
                e->art_job_key[e->art_job_n++] = e->art_want_key[i];
            }
            off += len;
        }
    }
    e->art_want_n = 0u;
    e->art_want_len = 0u;
    if (e->art_job_n == 0u) return;
    lib_read_post(e, &e->rd_art, art_run);
}

/* Pump: merges a landed batch. A scan that changed the albums meanwhile (art_epoch) makes the answers stale: they are dropped. */
static void art_publish(sel_engine* e) {
    uint32_t i;

    e->art_reads++;
    if (e->art_job_epoch != e->art_epoch) return;
    for (i = 0; i < e->art_job_n; i++) {
        e->art_cache[e->art_head++ % (uint32_t)SEL_ART_CACHE] = e->art_res[i];
    }
    e->art_generation++; /* the view reads the ids again; every one of the batch is now a cache hit */
}

/* I906e: the song text cache. Key = FNV-1a of the path, seeded by the kind. */
static uint64_t txt_key(uint32_t kind, const char* ref) {
    uint64_t h = art_key(ref) ^ ((uint64_t)(kind + 1u) * 0x9E3779B97F4A7C15ull);

    return h != 0u ? h : 1u;
}

static sel_txt_ent* txt_find(sel_txt* t, uint64_t key) {
    uint32_t i;

    for (i = 0; i < (uint32_t)SEL_TXT_CACHE; i++) {
        if (t->cache[i].key == key) return &t->cache[i];
    }
    return NULL;
}

static void txt_changed(sel_engine* e) {
    e->grp_epoch++;
    e->grp_valid = 0u;
    if (e->txt == NULL) return;
    e->txt->epoch++;
    e->txt->head = 0u;
    memset(e->txt->cache, 0, sizeof e->txt->cache);
    e->txt_generation++;
}

int sel_engine_song_text(sel_engine* e, uint32_t kind, const char* ref, char* out, size_t cap) {
    uint64_t key;
    sel_txt* t;
    sel_txt_ent* c;
    size_t len;
    uint32_t i;

    if (out != NULL && cap > 0u) out[0] = '\0';
    if (e == NULL || e->lib == NULL || ref == NULL || kind >= (uint32_t)SEL_SONG_TEXT_KINDS) return 0;
    if (e->txt == NULL) {
        e->txt = (sel_txt*)calloc(1u, sizeof *e->txt);
        if (e->txt == NULL) return 0;
    }
    t = e->txt;
    key = txt_key(kind, ref);
    c = txt_find(t, key);
    if (c != NULL) {
        if (c->found && out != NULL && cap > 0u) {
            size_t n = SEL_TXT_MAX < cap ? (size_t)SEL_TXT_MAX : cap;

            memcpy(out, c->text, n);
            out[n - 1u] = '\0';
        }
        return c->found ? 1 : 0;
    }
    len = strlen(ref) + 1u;
    for (i = 0; i < t->want_n; i++) {
        if (t->want_key[i] == key) return -1;
    }
    if (t->want_n < (uint32_t)SEL_TXT_BATCH && t->want_len + len <= (size_t)SEL_TXT_BLK) {
        memcpy(t->want + t->want_len, ref, len);
        t->want_len += (uint32_t)len;
        t->want_kind[t->want_n] = (uint8_t)kind;
        t->want_key[t->want_n++] = key;
    }
    return -1;
}

uint32_t sel_engine_song_text_generation(const sel_engine* e) {
    return e->txt_generation;
}

int sel_engine_queue_name(sel_engine* e, const char* path, char* out, size_t cap) {
    const char* base = path;
    const char* p;
    int got;

    if (out == NULL || cap == 0u) return 0;
    out[0] = '\0';
    if (path == NULL) return 0;
    got = e != NULL && path[0] != '/' ? sel_engine_song_text(e, SEL_SONG_TEXT_TITLE, path, out, cap) : 0;
    if (got == 1 && out[0] != '\0') return 1;
    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == ':') base = p + 1;
    }
    snprintf(out, cap, "%s", base);
    return got < 0 ? -1 : 0;
}

/* Read thread: resolves the queued batch. */
static void txt_run(sel_engine* e) {
    sel_txt* t = e->txt;
    const char* p = t->job;
    uint32_t i;

    for (i = 0; i < t->job_n; i++) {
        sel_txt_ent* r = &t->res[i];
        char buf[SEL_TXT_MAX];
        int ok = 0;

        buf[0] = '\0';
        if (t->job_kind[i] == (uint8_t)SEL_SONG_TEXT_TITLE) ok = sel_library_song_title(e->lib, p, buf, 256u);
        else if (t->job_kind[i] == (uint8_t)SEL_SONG_TEXT_GROUP) ok = sel_library_song_group(e->lib, p, buf, 160u);
        else ok = sel_library_song_meta(e->lib, p, buf, sizeof buf);
        memset(r, 0, sizeof *r);
        r->key = t->job_key[i];
        r->found = (uint8_t)(ok != 0);
        if (ok) memcpy(r->text, buf, sizeof r->text);
        p += strlen(p) + 1u;
    }
}

static void txt_post(sel_engine* e) {
    sel_txt* t = e->txt;
    uint32_t i;
    size_t off = 0u, out = 0u;

    if (t == NULL || e->lib == NULL || t->want_n == 0u || !lib_read_idle(&e->rd_txt)) return;
    t->job_n = 0u;
    t->job_epoch = t->epoch;
    for (i = 0; i < t->want_n; i++) {
        const char* p = t->want + off;
        size_t len = strlen(p) + 1u;

        if (txt_find(t, t->want_key[i]) == NULL) {
            memcpy(t->job + out, p, len);
            out += len;
            t->job_kind[t->job_n] = t->want_kind[i];
            t->job_key[t->job_n++] = t->want_key[i];
        }
        off += len;
    }
    t->want_n = 0u;
    t->want_len = 0u;
    if (t->job_n == 0u) return;
    lib_read_post(e, &e->rd_txt, txt_run);
}

static void txt_publish(sel_engine* e) {
    sel_txt* t = e->txt;
    uint32_t i;

    e->txt_reads++;
    if (t == NULL || t->job_epoch != t->epoch) return;
    for (i = 0; i < t->job_n; i++) {
        t->cache[t->head++ % (uint32_t)SEL_TXT_CACHE] = t->res[i];
    }
    e->txt_generation++;
}

/* I906e: the Queue page groups. Read thread: the album, else the source, of every snapshot path. */
static void grp_run(sel_engine* e) {
    const char* p = e->grp_snap;
    uint32_t i;
    char buf[160];

    e->grp_job_pool_n = 0u;
    for (i = 0; i < e->grp_snap_n; i++) {
        size_t need;

        e->grp_job_name[i] = 0u;
        buf[0] = '\0';
        if (*p != '\0' && sel_library_song_group(e->lib, p, buf, sizeof buf) && buf[0] != '\0') {
            need = strlen(buf) + 1u;
            if (e->grp_job_pool_n + need > e->grp_job_pool_cap) {
                size_t nc = e->grp_job_pool_cap != 0u ? e->grp_job_pool_cap * 2u : 4096u;
                char* np;

                while (nc < e->grp_job_pool_n + need) nc *= 2u;
                np = (char*)realloc(e->grp_job_pool, nc);
                if (np == NULL) break;
                e->grp_job_pool = np;
                e->grp_job_pool_cap = nc;
            }
            memcpy(e->grp_job_pool + e->grp_job_pool_n, buf, need);
            e->grp_job_name[i] = (uint32_t)e->grp_job_pool_n + 1u;
            e->grp_job_pool_n += need;
        }
        p += strlen(p) + 1u;
    }
}

static void grp_post(sel_engine* e, uint32_t key) {
    size_t total = 0u, off = 0u;
    uint32_t i, n = e->queue.count;
    char* snap;

    for (i = 0; i < n; i++) total += strlen(sel_queue_path(&e->queue, i)) + 1u;
    snap = (char*)malloc(total + 1u);
    free(e->grp_job_name);
    e->grp_job_name = (uint32_t*)malloc(((size_t)n + 1u) * sizeof *e->grp_job_name);
    if (snap == NULL || e->grp_job_name == NULL) {
        free(snap);
        free(e->grp_job_name);
        e->grp_job_name = NULL;
        return;
    }
    for (i = 0; i < n; i++) {
        const char* path = (e->queue.entries[i].flags & SEL_QUEUE_FLAG_DIVIDER) != 0u ? "" : sel_queue_path(&e->queue, i);
        size_t len = strlen(path) + 1u;

        memcpy(snap + off, path, len);
        off += len;
    }
    free(e->grp_snap);
    e->grp_snap = snap;
    e->grp_snap_n = n;
    e->grp_job_key = key;
    e->grp_job_epoch = e->grp_epoch;
    lib_read_post(e, &e->rd_grp, grp_run);
}

static void grp_publish(sel_engine* e) {
    e->grp_reads++;
    e->txt_generation++; /* the UI asks again, a stale answer included */
    if (e->grp_job_epoch != e->grp_epoch) return;
    free(e->grp_pool);
    free(e->grp_name);
    e->grp_pool = e->grp_job_pool;
    e->grp_name = e->grp_job_name;
    e->grp_job_pool = NULL;
    e->grp_job_name = NULL;
    e->grp_job_pool_n = 0u;
    e->grp_job_pool_cap = 0u;
    e->grp_n = e->grp_snap_n;
    e->grp_key = e->grp_job_key;
    e->grp_valid = 1u;
}

int sel_engine_queue_groups(sel_engine* e, uint32_t key, const char** pool, const uint32_t** name) {
    if (e == NULL || e->lib == NULL) return 0;
    if (e->grp_valid && e->grp_key == key && e->grp_n == e->queue.count) {
        if (pool != NULL) *pool = e->grp_pool != NULL ? e->grp_pool : "";
        if (name != NULL) *name = e->grp_name;
        return 1;
    }
    if (lib_read_idle(&e->rd_grp)) grp_post(e, key);
    return -1;
}

static int view_queue_name(void* ctx, const char* path, char* out, size_t cap) {
    return sel_engine_queue_name((sel_engine*)ctx, path, out, cap);
}

static void view_src(const sel_engine* e, sel_view_src* s) {
    s->queue = e->view.pub.source == SEL_VIEW_QUERY ? &e->qview : &e->queue;
    s->browse = &e->browse;
    s->meta = e->view.pub.source == SEL_VIEW_QUERY ? e->qmeta : NULL;
    s->meta_off = e->qmeta_off;
    s->meta_rows = e->qmeta_rows;
    s->playing = e->q_playing;
    s->title_format = e->prefs.value[SEL_PREF_VIEW_TITLE_FORMAT];
    s->prefs_generation = e->prefs.generation;
    s->votes = e->lib != NULL ? view_votes : NULL;
    s->votes_ctx = (void*)e;
    s->votes_generation = e->votes_generation;
    s->art_generation = e->art_generation;
    s->stars = e->lib != NULL ? view_stars : NULL;
    s->stars_ctx = (void*)e;
    s->stars_generation = e->stars.generation;
    s->art_id = e->lib != NULL ? view_art_id : NULL;
    s->art_artist = e->lib != NULL ? view_art_artist : NULL;
    s->art_ctx = (void*)e;
    s->name = view_queue_name;
    s->name_ctx = (void*)e;
    s->name_generation = e->txt_generation;
}

/* VIEW_ROWS carries the window position only; the rows are read from the
 * snapshot view. VIEW_CHANGED adds the style name. */
static void emit_view(sel_engine* e, sel_evt_id id) {
    sel_message m;
    sel_tag* t = e->view_tags[e->view_slot++ & 3u];
    const sel_view_state* v = &e->view.pub;
    t[0].tag = SEL_UI_ROW_COUNT;
    t[0].value = v->row_count;
    t[1].tag = SEL_UI_CURSOR;
    t[1].value = v->cursor;
    t[2].tag = SEL_UI_WINDOW_START;
    t[2].value = v->window_start;
    t[3].tag = SEL_UI_WINDOW_ROWS;
    t[3].value = v->window_rows;
    t[4].tag = SEL_TAG_END;
    t[4].value = 0;
    evt_init(&m, id);
    if (id == SEL_EVT_VIEW_CHANGED) {
        evt_str(&m, sel_view_style_name(&e->view));
    }
    evt_tags(&m, t);
    emit(e, &m);
}

/* Pump thread, after the snapshot: tells the front end what moved. */
static void view_sync(sel_engine* e) {
    sel_view_src s;
    int structure;
    view_src(e, &s);
    if (sel_view_changed(&e->view, &s, &structure)) {
        emit_view(e, structure ? SEL_EVT_VIEW_CHANGED : SEL_EVT_VIEW_ROWS);
        if (structure) {
            emit_view(e, SEL_EVT_VIEW_ROWS);
        }
    }
}

/* Copies the last result's metadata with an offset per row, so the query view shows
 * title, artist, format and duration instead of keys. Rows past the buffer have none.
 * I912: a result is bounded by its text bytes, not by rows, so a big catalogue returns more rows than
 * qmeta_off holds (queue capacity). The query view holds at most that many rows (qview has the same
 * capacity), so the snapshot stops there too. */
static void stats_get_live(const sel_engine* e, sel_engine_stats* out);
static void publish_aux(sel_engine* e, sel_snap_aux* a);
static void snapshot_meta(sel_engine* e) {
    uint32_t i, at = 0;
    uint32_t rows = e->res_count < e->qview.capacity ? e->res_count : e->qview.capacity;

    memcpy(e->qmeta, e->res_meta, e->res_meta_used);
    e->qmeta_rows = rows;
    for (i = 0; i < rows; i++) {
        uint32_t f, start = at;
        for (f = 0; f < 7u && at < e->res_meta_used; f++) {
            at += (uint32_t)strlen(e->qmeta + at) + 1u;
        }
        e->qmeta_off[i] = f == 7u ? start : UINT32_MAX;
    }
}

/* VIEW_SOURCE query lists the rows of the last library search; queue and browse switch back.
 * The query list is a snapshot, so later searches do not move a view that is showing it. */
static void view_source_apply(sel_engine* e, const sel_message* m) {
    const char* what = m->args[0].v.s;
    sel_view_src s;
    uint32_t i;

    if (strncmp(what, "home:", 5) == 0) { /* "home:<chip>" selects the Home format chip: all, music, modules, chiptunes */
        static const char* const chip_name[SEL_HOME_CHIPS] = {"all", "music", "modules", "chiptunes"};
        uint32_t c;
        e->home_chip = SEL_HOME_CHIP_ALL;
        for (c = 0; c < SEL_HOME_CHIPS; c++) {
            if (strcmp(what + 5, chip_name[c]) == 0) e->home_chip = c;
        }
        what = "home";
    }
    if (strcmp(what, "playlist") == 0) {
        what = "queue"; /* the playlist being played is the queue; playlist folders arrive with I19x */
    }
    if (strcmp(what, "query") == 0) {
        sel_queue_clear(&e->qview);
        snapshot_meta(e);
        const char* key = e->res_text; /* I959: walk the keys in order; sel_engine_result_key(e, i) rescans from the start, O(n^2) over 200k rows (62 s on the UI thread) */
        for (i = 0; i < e->res_count; i++, key += strlen(key) + 1u) {
            uint32_t id;
            if (!sel_queue_insert(&e->qview, SEL_QUEUE_NONE, key, &id)) {
                sel_engine_report_error(e, "queue_full", "VIEW_SOURCE");
                break;
            }
        }
    } else if (strcmp(what, "home") == 0) {
        home_reload(e);
    } else if (strcmp(what, "search") == 0) {
        snapshot_meta(e);
        search_reload(e);
    } else if (strcmp(what, "folders") == 0) {
        if (e->lib == NULL) {
            sel_engine_report_error(e, "no_library", "VIEW_SOURCE");
            return;
        }
        lib_read_post(e, &e->rd_folders, folders_read_run);
        e->lists_check = 1; /* I1234: lists_sync_due runs on the answer, which carries the tree */
    } else if (strcmp(what, "queue") != 0 && strcmp(what, "browse") != 0) {
        sel_engine_report_error(e, "unsupported", "VIEW_SOURCE");
        return;
    }
    if (strcmp(what, "query") == 0) {
        e->view.cursor_of[SEL_VIEW_QUERY] = 0; /* a new result list starts at its first row */
        e->view.id_of[SEL_VIEW_QUERY] = 0;
        if (e->view.pub.source == SEL_VIEW_QUERY) {
            e->view.pub.cursor = 0;
            e->view.pub.cursor_id = 0;
        }
    }
    view_src(e, &s);
    e->view.active = 1;
    sel_view_show(&e->view, &s, what);
    view_src(e, &s);
    sel_view_refresh(&e->view, &s);
    e->view.force_changed = 1;
}

/* I829: VIEW_SOURCE search|query after a LIBRARY_SEARCH that has not landed waits for its answer (lib_reads_collect shows it). */
static void cmd_VIEW_SOURCE(sel_engine* e, const sel_message* m) {
    const char* what = m->args[0].v.s;

    if ((strcmp(what, "search") == 0 || strcmp(what, "query") == 0) &&
        (!lib_read_idle(&e->rd_search) || e->rd_search.again)) {
        copy_str(e->rd_view, sizeof e->rd_view, what);
        return;
    }
    view_source_apply(e, m);
}

/* A landed read's rows changed: rebuild the window when the view shows that source. */
static void view_reread(sel_engine* e, uint32_t source) {
    sel_view_src s;

    if (!e->view.active || e->view.pub.source != source) return;
    view_src(e, &s);
    sel_view_refresh(&e->view, &s);
    e->view.force_changed = 1;
}

/* I906b: starts the formats and composers reads the commands of this pump asked for, after the last command ran: a SOURCES command
 * behind them would meet the running read as a busy library and send its rows twice (a different frame on every run). */
static void lib_reads_flush(sel_engine* e) {
    if (e->rd_post_stats) {
        e->rd_post_stats = 0;
        lib_read_post(e, &e->rd_stats, stats_read_run);
    }
    if (e->rd_post_formats) {
        e->rd_post_formats = 0;
        lib_read_post(e, &e->rd_formats, formats_read_run);
    }
    if (e->rd_post_composers) {
        e->rd_post_composers = 0;
        composers_post(e);
    }
#if defined(SEL_LI_THREAD)
    /* I1522-SHELVES: at the start and after the last change of a scan, never per scan batch. shortcut: threaded hosts only, an inline
     * host (Amiga) would run the whole-catalogue group query in the pump and has no TV client; drop the guard if one gets a TV shelf. */
    if (!e->top_clean && e->lib != NULL && !e->scan_running && !e->sync_running) { /* SYNC-SPEED-D4F7: a sync is a long batch writer too */
        e->top_clean = 1;
        lib_read_post(e, &e->rd_top, top_composers_read_run);
    }
#endif
}

/* Pump side of the posted reads (I829): applies each landed answer, then starts the read that waited behind it. */
static void lib_reads_collect(sel_engine* e) {
    wq_collect(e);
    if (lib_read_take(&e->rd_wq) && e->wq_run != e->wq_tail) lib_read_post(e, &e->rd_wq, wq_drain);
    wq_collect(e);
    if (lib_read_take(&e->rd_home)) {
        e->lib_reads_applied++;
        /* I1091 (I1038): Home, Folders and Search share one text-backed row store (view ftext/frows). A model's answer writes it only while
         * that model is the shown source; entering Home posts a fresh read (view_source_apply), so a dropped answer is never missed. */
        if (e->view.pub.source == SEL_VIEW_HOME) {
            home_apply(e, e->rd_home_text);
            view_reread(e, SEL_VIEW_HOME);
        } else {
            e->hidden_read_drops++;
        }
        if (e->rd_home.again) home_reload(e);
    }
    if (lib_read_take(&e->rd_search)) {
        uint32_t fts = 0;
        int more = e->rd_search.again;

        e->lib_reads_applied++;
        e->res_count = 0;
        if (e->rd_res_text != NULL) { /* the answer becomes the result list; the old list is the next read's buffer */
            char* t = e->res_text;
            e->res_text = e->rd_res_text;
            e->rd_res_text = t;
            t = e->res_meta;
            e->res_meta = e->rd_res_meta;
            e->rd_res_meta = t;
        }
        if (search_finish(e, &e->rd_job, e->rd_search_ok, "LIBRARY_SEARCH", &fts)) emit_search_result(e, e->rd_q, fts);
        if (more) {
            copy_str(e->rd_q, sizeof e->rd_q, e->rd_q_next);
            lib_read_post(e, &e->rd_search, search_read_run);
        } else if (e->rd_view[0] != '\0') {
            char what[sizeof e->rd_view];
            sel_message q;

            copy_str(what, sizeof what, e->rd_view);
            e->rd_view[0] = '\0';
            memset(&q, 0, sizeof q);
            q.argc = 1;
            q.args[0].v.s = what;
            view_source_apply(e, &q);
        }
    }
    if (e->cur != SEL_SLOT_NONE && e->slot[e->cur].cat_retry == e->slot[e->cur].subsong + 1u && !sel_library_busy(e->lib)) {
        hw_length_apply(e, &e->slot[e->cur]); /* I434f: the catalogue length that start_subsong could not wait for */
    }
    if (lib_read_take(&e->rd_coll)) {
        e->lib_reads_applied++;
        coll_publish(e);
        if (e->rd_coll.again) coll_post(e);
    }
    if (lib_read_take(&e->rd_panel)) {
        e->lib_reads_applied++;
        panel_publish(e);
        if (e->rd_panel.again) panel_post(e);
    }
    if (lib_read_take(&e->rd_flags)) {
        e->lib_reads_applied++;
        flags_publish(e);
    }
    if (lib_read_take(&e->rd_radio)) {
        e->lib_reads_applied++;
        radio_publish(e);
    }
    if (lib_read_take(&e->rd_play)) {
        e->lib_reads_applied++;
        play_meta_publish(e);
    }
    if (lib_read_take(&e->rd_art)) {
        e->lib_reads_applied++;
        art_publish(e);
    }
    if (lib_read_take(&e->rd_vote)) {
        e->lib_reads_applied++;
        vote_publish(e);
    }
    if (lib_read_take(&e->rd_pw)) pw_post(e); /* I1549b: keys that came while the last prewarm ran */
#if !defined(__amigaos__) && !defined(AMIGA)
    if (lib_read_take(&e->rd_save)) save_take(e); /* I1540-HANG; on Amiga the save ran inline in save_post */
#endif
    vote_post(e);
    if (lib_read_take(&e->rd_star)) {
        e->lib_reads_applied++;
        star_publish(e);
    }
    star_post(e);
    if (lib_read_take(&e->rd_total)) {
        e->lib_reads_applied++;
        e->total_reads++;
        e->songs_counted_at = e->rdt_at;
        e->state.library_songs = e->rdt_rc == SEL_FOLDER_OK ? e->rdt_total : 0u;
        e->state.library_playlists = e->rdt_playlists;
    }
    if (lib_read_take(&e->rd_fetch)) { /* I1416b: the answer of a LIBRARY_FETCH */
        if (e->fetch_rc < 0) {
            sel_engine_report_error(e, "md5_mismatch", e->fetch_key);
        } else if (e->fetch_rc == 0) {
            if (!sel_cache_watch_cancelled(&e->fetch_watch)) sel_engine_report_error(e, "fetch_failed", e->fetch_key);
        } else {
            emit_library_path(e, e->fetch_out, e->fetch_files);
        }
    }
    art_post(e);
    if (lib_read_take(&e->rd_txt)) {
        e->lib_reads_applied++;
        txt_publish(e);
    }
    txt_post(e);
    support_take(e);
    pi_find_take(e);
    /* Only the pump clears pk_reload, so load + store needs no read-modify-write (68020 gcc has no inline exchange and
     * no libatomic): a take that sets the flag after the load is covered by the reload below, one after the store by
     * the next pump. */
    if (__atomic_load_n(&e->pk_reload, __ATOMIC_ACQUIRE) != 0) {
        __atomic_store_n(&e->pk_reload, 0, __ATOMIC_RELEASE);
        e->pk_reloads++;
        folders_reload_posted(e);
    }
    if (lib_read_take(&e->rd_grp)) {
        e->lib_reads_applied++;
        grp_publish(e);
    }
    if (lib_read_take(&e->rd_stats)) {
        e->lib_reads_applied++;
        if (e->rd_stats_want) {
            e->stats_queries++;
            memcpy(e->stats, e->rd_stats_buf, sizeof e->stats);
            e->stats_open = 1;
        }
        if (e->rd_stats.again) lib_read_post(e, &e->rd_stats, stats_read_run);
    }
    if (lib_read_take(&e->rd_formats)) {
        e->lib_reads_applied++;
        if (e->rd_fmt_blk != NULL) {
            composer_release(e->host, &e->formats);
            e->formats = e->rd_fmt_blk;
            e->rd_fmt_blk = NULL;
        } else { /* I1556: never silent; the Formats tiles keep the last good list (the shared empty one before any) */
            char rc[16];
            snprintf(rc, sizeof rc, "%d", -e->rd_fmt_rc);
            emit_log(e, "formats_read_failed rc", rc);
            if (e->formats == NULL) e->formats = k_composers_empty;
        }
        if (e->rd_formats.again) lib_read_post(e, &e->rd_formats, formats_read_run);
    }
    if (lib_read_take(&e->rd_composers)) {
        e->lib_reads_applied++;
        composer_release(e->host, &e->composers);
        e->composers = e->rd_comp_blk;
        e->rd_comp_blk = NULL;
        if (e->rd_comp_want[0] != '\0') {
            composer_release(e->host, &e->composer_page);
            e->composer_page = e->rd_comp_page_blk;
        } else {
            composer_release(e->host, &e->rd_comp_page_blk);
        }
        e->rd_comp_page_blk = NULL;
        if (e->rd_composers.again) composers_post(e);
    }
    if (lib_read_take(&e->rd_top)) {
        composer_release(e->host, &e->top_composers);
        e->top_composers = e->rd_top_blk;
        e->rd_top_blk = NULL;
        composer_release(e->host, &e->top_parties);
        e->top_parties = e->rd_party_blk;
        e->rd_party_blk = NULL;
        if (e->rd_top.again) lib_read_post(e, &e->rd_top, top_composers_read_run);
    }
    if (lib_read_take(&e->rd_folders)) {
        e->lib_reads_applied++;
        if (e->lists_check) { /* I1234: the view-open answer: due PLAYLISTS_ONLY sources and those whose folder is missing sync */
            e->lists_check = 0;
            lists_sync_due(e);
        }
        if (e->view.pub.source == SEL_VIEW_FOLDERS) { /* I1091: the shared row store, see the Home landing; VIEW_SOURCE folders posts a fresh read */
            e->folder_view_rows += sel_view_set_folders(&e->view, e->rd_fold_text);
            view_reread(e, SEL_VIEW_FOLDERS);
        } else {
            e->hidden_read_drops++;
        }
        if (e->rd_folders.again) lib_read_post(e, &e->rd_folders, folders_read_run);
        if (e->collection_kind == (uint32_t)SEL_LIB_ITEM_PLAYLIST && e->coll.kind == (uint32_t)SEL_LIB_ITEM_PLAYLIST) { /* I994d3: the open playlist page follows the playlist */
            coll_follow_post(e);
        }
    }
}

/* I1077c: ONE place moves library_serial. The store counts committed write transactions (sel_library_write_gen, a sqlite commit hook), so
 * no write path (likes, playlists, ratings, syncs, the CLI, a remote client) can skip it. A move is published once per pump (coalesced); while a scan or
 * a sync runs it is published at most every SEL_LIB_GEN_MIN_MS, and always when the task ends (lib_gen_flush). A change made only by pin batches
 * (I406b) also moves library_pins, so the Search page that listed those hits keeps its results (I1038). */
#define SEL_LIB_GEN_MIN_MS 500u
/* SYNC-SPEED-D4F7: each publish re-reads the open page, folders, formats, composers, stats and sources rows through the one library worker
 * the sync batches queue on; on a 776k-song library that took most of every 500 ms window (AMP 25-50 rows/s in the app, 700 in the CLI). */
#define SEL_LIB_GEN_SYNC_MS 5000u

static void lib_gen_poll(sel_engine* e) {
    uint32_t g, p, t, now;

    if (e->lib == NULL) return;
    g = sel_library_write_gen(e->lib);
    p = sel_library_pin_gen(e->lib);
    t = sel_library_touch_gen(e->lib);
    if (g != e->write_gen_seen) {
        if (!e->gen_pending) e->gen_pins_only = 1, e->gen_touch_only = 1;
        if (g - e->write_gen_seen != p - e->pin_gen_seen) e->gen_pins_only = 0;
        if (g - e->write_gen_seen != t - e->touch_gen_seen) e->gen_touch_only = 0;
        e->gen_pending = 1;
        /* I1522-YTNAME3: a pin batch wrote songs rows (a queued or played search hit, youtube:<id>). The queue asked its title before the
         * row existed and the text cache holds that miss; without this the queue shows youtube:<id> until the next scan or restart. */
        if (p != e->pin_gen_seen) txt_changed(e);
        e->write_gen_seen = g;
        e->pin_gen_seen = p;
        e->touch_gen_seen = t;
    }
    if (!e->gen_pending) return;
    now = e->host->clock_ms(e->host);
    if (!e->gen_flush && (e->scan_running || e->sync_running) &&
        now - e->gen_pub_ms < (e->sync_running && !e->scan_running ? SEL_LIB_GEN_SYNC_MS : SEL_LIB_GEN_MIN_MS)) return;
    e->gen_pending = 0;
    e->gen_flush = 0;
    e->gen_pub_ms = now;
    e->gen_publishes++;
    e->library_changes++;
    e->state.library_serial = e->library_changes;
    if (e->gen_pins_only) e->state.library_pins++;
    if (!e->gen_touch_only) e->follow_all = 1;
    e->gen_pins_only = 0;
    e->gen_touch_only = 0;
}

/* I1077c: the engine's own models follow library_serial, so no UI has to ask: the open collection page of any kind (follow mode: identical content is
 * dropped, I994d3a; a playlist page follows through the folders read), the folders view, the formats, composers and stats when open, and the SOURCES
 * rows once a client has asked for them (state.sources_serial). Each re-read goes through its lib_read slot, whose .again coalesces a second change. */
static void lib_models_follow(sel_engine* e) {
    int recents_only; /* I1130a: only Recents touches since the last pass (the opened table): the page open's own touch must not rebuild that page */

    if (e->lib == NULL || e->followed_serial == e->library_changes) return;
    e->followed_serial = e->library_changes;
    e->models_followed++;
    recents_only = !e->follow_all;
    e->follow_all = 0;
    if (e->coll.serial != 0u && e->collection_kind < (uint32_t)SEL_LIB_ITEM_KINDS && e->collection_kind != (uint32_t)SEL_LIB_ITEM_PLAYLIST &&
        (!recents_only || e->collection_kind == (uint32_t)SEL_LIB_ITEM_RECENT)) {
        coll_follow_post(e);
    }
    if (!recents_only && e->cur != SEL_SLOT_NONE && e->slot[e->cur].path != NULL) { /* I1440j3: a landed DeepSID fetch is a library write: the open SID song's Song Information reads again */
        char skey[SEL_DEFERRED_PATH_MAX];
        if (sel_song_key_of(e->slot[e->cur].path, skey, sizeof skey) && strncmp(skey, "hvsc:", 5) == 0) panel_reload(e);
    }
    lib_read_post(e, &e->rd_folders, folders_read_run);
    e->top_clean = 0; /* I1522-SHELVES: lib_reads_flush re-reads the top composers once no scan runs */
    /* I1086b: the Search hits are a model too: the shown query runs again, no client resend. I1091: in place (search_refresh), so a write at a
     * click (a pin, the history row of the play) never publishes an empty Search page under the scrolled results. */
    if (!recents_only && e->view.active && e->view.pub.source == SEL_VIEW_SEARCH && e->search_wait_query[0] != '\0' && e->search_wait_source[0] != '\0') {
        search_refresh(e);
    }
    /* I1086: the Home shelves are a model too: re-read in place (lib_reads_collect applies the answer and view_reread rebuilds the window when
     * Home is the view source); no client has to re-enter the page for it. */
    if (e->view.pub.source == SEL_VIEW_HOME) home_reload(e);
    if (e->formats != NULL) lib_read_post(e, &e->rd_formats, formats_read_run);
    if (e->composers_open) composers_post(e);
    if (e->stats_open) lib_read_post(e, &e->rd_stats, stats_read_run);
    if (e->sources_asked) {
        cmd_SOURCES(e, NULL);
        e->state.sources_serial++;
    }
}

const char* sel_view_source_label(uint32_t source) {
    return source == SEL_VIEW_QUEUE ? "queue" : source == SEL_VIEW_BROWSE ? "browse" : source == SEL_VIEW_QUERY ? "query" : source == SEL_VIEW_FOLDERS ? "folders" : source == SEL_VIEW_HOME ? "home" : source == SEL_VIEW_SEARCH ? "search" : "unknown";
}

static const char* view_cursor_key_live(sel_engine* e) {
    const sel_view_state* v = &e->view.pub;
    const sel_queue* q = v->source == SEL_VIEW_QUERY ? &e->qview : &e->queue;
    uint32_t at;

    if (v->source == SEL_VIEW_BROWSE) {
        /* The path rules (AmigaDOS "Work:" + "songs" = "Work:songs") live in sel_browse_join only. */
        at = v->cursor;
        if (at >= e->browse.count || e->browse.entries[at].is_dir ||
            !sel_browse_join(e->browse_cursor, sizeof e->browse_cursor, e->browse.path, sel_browse_name(&e->browse, at))) {
            return NULL;
        }
        return e->browse_cursor;
    }
    if (v->source == SEL_VIEW_FOLDERS || v->source == SEL_VIEW_HOME || v->source == SEL_VIEW_SEARCH || v->row_count == 0) {
        return NULL;
    }
    at = sel_queue_index_of(q, v->cursor_id);
    return at == SEL_QUEUE_NONE ? NULL : sel_queue_path(q, at);
}

/* Path of the song on visible view row `row` (index into view.rows, not the listing), written to out: a queue or query row
 * is looked up by its entry id in the list the view shows, a browse file row is joined by sel_browse_join (the one place
 * the platform's path rules live). 0 for a directory, node, heading or home row, or when the path does not fit. A UI that
 * paints song rows (the desktop song menu, I371) asks for each row it registers. */
typedef struct source_name_ctx {
    const char* id;
    char* out;
    size_t cap;
} source_name_ctx;

static void source_name_row(void* ctx, const char* id, const char* name, const char* home, int remote) {
    source_name_ctx* c = (source_name_ctx*)ctx;
    (void)home;
    (void)remote;
    if (strcmp(id, c->id) == 0) snprintf(c->out, c->cap, "%s", name);
}

static uint32_t library_items_match(sel_engine* e, uint32_t kind_mask, uint32_t offset, sel_engine_library_item* out, uint32_t max,
                                    uint32_t* total, const char* match, int* rc);

uint32_t sel_engine_library_items(sel_engine* e, uint32_t kind_mask, uint32_t offset, sel_engine_library_item* out, uint32_t max,
                                  uint32_t* total) {
    return library_items_match(e, kind_mask, offset, out, max, total, NULL, NULL);
}

/* rc (may be NULL) gets the library's failure code (negative), 0 when the read worked: a failed read is not an empty list. */
static uint32_t library_items_match(sel_engine* e, uint32_t kind_mask, uint32_t offset, sel_engine_library_item* out, uint32_t max,
                                    uint32_t* total, const char* match, int* rc) {
    sel_library_item* rows;
    uint32_t i, n;
    int got;
    if (total != NULL) *total = 0;
    if (rc != NULL) *rc = 0;
    if (e->lib == NULL || max == 0u) return 0u;
    rows = (sel_library_item*)malloc((size_t)max * sizeof *rows);
    if (rows == NULL) {
        if (rc != NULL) *rc = -7; /* SQLITE_NOMEM */
        return 0u;
    }
    got = sel_library_items_match(e->lib, kind_mask, offset, rows, max, total, match);
    if (got < 0 && rc != NULL) *rc = got;
    SEL_COUNT_ADD(&e->library_items_calls, 1u);
    n = got > 0 ? (uint32_t)got : 0u;
    for (i = 0; i < n; i++) {
        sel_engine_library_item* o = &out[i];
        memset(o, 0, sizeof *o);
        o->kind = rows[i].kind;
        o->id = rows[i].kind == SEL_LIB_ITEM_PLAYLIST ? (uint32_t)strtoul(rows[i].key, NULL, 10) : 0u;
        snprintf(o->key, sizeof o->key, "%s", rows[i].key);
        snprintf(o->name, sizeof o->name, "%s", rows[i].name);
        snprintf(o->sub, sizeof o->sub, "%s", rows[i].sub);
        o->songs = rows[i].songs;
        o->added = rows[i].added;
        o->last_played = rows[i].last_played;
        o->opened = rows[i].opened;
        o->art_id = rows[i].art_id;
        o->pinned = rows[i].pinned;
        snprintf(o->format, sizeof o->format, "%s", rows[i].format);
        if (rows[i].kind == SEL_LIB_ITEM_SOURCE) {
            source_name_ctx c;
            c.id = rows[i].key;
            c.out = o->name;
            c.cap = sizeof o->name;
            (void)sel_source_each(source_name_row, &c);
            { /* MAC-MIXCLOUD-SIDEBAR-COUNT: a search-only source (Mixcloud, YouTube) never syncs, so its song count is no catalogue
               * count. RETEST8-SRC-8C4F: also not when played songs gave it rows (Johan saw "18 songs" on Mixcloud, "997" on YouTube). */
                const sel_source* s = sel_source_find(rows[i].key);
                if (s != NULL && s->search != NULL && s->sync == NULL) snprintf(o->sub, sizeof o->sub, "%s", SEL_UIM_SUB_SEARCH_ONLY);
            }
        }
        /* I678c: Creator (design section 5): playlists the owner, albums the artist, artists, composers and sources their own name. */
        snprintf(o->creator, sizeof o->creator, "%s",
                 rows[i].kind == SEL_LIB_ITEM_PLAYLIST || rows[i].kind == SEL_LIB_ITEM_ALBUM ? rows[i].sub : o->name);
    }
    free(rows);
    return n;
}

/* ---- I787: the async Your Library read (the sidebar never waits on a category query) ---- */
#if defined(SEL_LI_THREAD)
static void* library_items_job(void* arg) {
    sel_engine* e = (sel_engine*)arg;

    e->li_n = library_items_match(e, e->li_mask, 0u, e->li_rows, e->li_max, &e->li_total, e->li_match, &e->li_rc);
    __atomic_store_n(&e->li_state, 2, __ATOMIC_RELEASE);
    return NULL;
}
#endif

int sel_engine_library_items_post(sel_engine* e, uint32_t kind_mask, uint32_t max) {
    return sel_engine_library_items_post_match(e, kind_mask, max, NULL);
}

int sel_engine_library_items_post_match(sel_engine* e, uint32_t kind_mask, uint32_t max, const char* match) {
    if (e->lib == NULL || max == 0u || __atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) != 0) return 0;
    e->li_rows = (sel_engine_library_item*)malloc((size_t)max * sizeof *e->li_rows);
    if (e->li_rows == NULL) return 0;
    e->li_mask = kind_mask;
    e->li_max = max;
    snprintf(e->li_match, sizeof e->li_match, "%s", match != NULL ? match : "");
    e->li_n = 0u;
    e->li_total = 0u;
    e->li_rc = 0;
    e->li_wait_ms = 0u;
    sel_library_items_cancel(e->lib, 0); /* B39-REGRESSION-8C4F: a cancel of the last read never ends this one */
#if defined(SEL_LI_THREAD)
    __atomic_store_n(&e->li_state, 1, __ATOMIC_RELEASE);
    if (pthread_create(&e->li_thread, NULL, library_items_job, e) == 0) return 1;
#endif
    /* No thread (Amiga, or creation failed): answer in this call, the caller takes it at once. */
    e->li_n = library_items_match(e, kind_mask, 0u, e->li_rows, max, &e->li_total, e->li_match, &e->li_rc);
    __atomic_store_n(&e->li_state, 2, __ATOMIC_RELEASE);
    return 1;
}

/* B39-REGRESSION-8C4F: ends the posted read early (the chip moved on); it answers with a failure, which the caller drops as stale. Call
 * from the thread that posts and takes, so a cancel never outlives its read (take clears it). */
void sel_engine_library_items_cancel(sel_engine* e) {
    if (e->lib != NULL && __atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) == 1) sel_library_items_cancel(e->lib, 1);
}

int sel_engine_library_items_busy(sel_engine* e) {
    return __atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) != 0;
}

int sel_engine_library_items_ready(sel_engine* e) {
    return __atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) == 2;
}

int sel_engine_library_items_take(sel_engine* e, uint32_t* kind_mask, sel_engine_library_item* out, uint32_t max, uint32_t* n,
                                  uint32_t* total) {
    uint32_t got;

    if (__atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) != 2) return 0;
#if defined(SEL_LI_THREAD)
    (void)pthread_join(e->li_thread, NULL);
#endif
    got = e->li_n < max ? e->li_n : max;
    if (out != NULL) memcpy(out, e->li_rows, (size_t)got * sizeof *out);
    if (kind_mask != NULL) *kind_mask = e->li_mask;
    if (n != NULL) *n = got;
    if (total != NULL) *total = e->li_total;
    free(e->li_rows);
    e->li_rows = NULL;
    sel_library_items_cancel(e->lib, 0);
    __atomic_store_n(&e->li_state, 0, __ATOMIC_RELEASE);
    if (e->li_rc < 0) { /* MAC-SIDEBAR-FLASH: never silent, and the caller keeps the list it shows (the I1556 formats pattern) */
        char rc[16];
        snprintf(rc, sizeof rc, "%d", -e->li_rc);
        emit_log(e, "library_items_read_failed rc", rc);
        return -1;
    }
    return 1;
}

/* ---- I678f: the lists of the album, artist and composer pages (design doc section 8) ---- */
int sel_engine_song_title(sel_engine* e, const char* ref, char* out, size_t cap) {
    return e->lib != NULL && sel_library_song_title(e->lib, ref, out, cap);
}

int sel_engine_song_group(sel_engine* e, const char* ref, char* out, size_t cap) {
    return e->lib != NULL && sel_library_song_group(e->lib, ref, out, cap);
}

int sel_engine_song_meta(sel_engine* e, const char* ref, char* out, size_t cap) {
    return e->lib != NULL && sel_library_song_meta(e->lib, ref, out, cap);
}

int sel_engine_song_briefs(sel_engine* e, const char* keys, char* out, size_t cap, uint32_t* done) {
    if (done != NULL) *done = 0;
    return e->lib != NULL && sel_library_song_briefs(e->lib, keys, out, cap, done);
}

/* I948a: song_briefs as a posted read (the I787 items-slot pattern): the page posts the keys and takes the answer on a later turn, so a
 * busy library never turns every frame into a re-poll. The thread waits for the library; the UI thread never does. */
#if defined(SEL_LI_THREAD)
static void* song_briefs_job(void* arg) {
    sel_engine* e = (sel_engine*)arg;

    e->br_ok = e->lib != NULL && sel_library_song_briefs(e->lib, e->br_keys, e->br_out, e->br_cap, &e->br_done);
    __atomic_store_n(&e->br_state, 2, __ATOMIC_RELEASE);
    return NULL;
}
#endif

int sel_engine_song_briefs_post(sel_engine* e, const char* keys, size_t keys_len, size_t cap) {
    if (e->lib == NULL || keys == NULL || cap == 0u || __atomic_load_n(&e->br_state, __ATOMIC_ACQUIRE) != 0) return 0;
    e->br_keys = (char*)malloc(keys_len + 2u);
    e->br_out = (char*)malloc(cap);
    if (e->br_keys == NULL || e->br_out == NULL) {
        free(e->br_keys);
        free(e->br_out);
        e->br_keys = NULL;
        e->br_out = NULL;
        return 0;
    }
    memcpy(e->br_keys, keys, keys_len);
    e->br_keys[keys_len] = '\0';
    e->br_keys[keys_len + 1u] = '\0';
    e->br_cap = cap;
    e->br_done = 0u;
    e->br_ok = 0;
#if defined(SEL_LI_THREAD)
    __atomic_store_n(&e->br_state, 1, __ATOMIC_RELEASE);
    if (pthread_create(&e->br_thread, NULL, song_briefs_job, e) == 0) return 1;
#endif
    /* No thread (Amiga, or creation failed): answer in this call, the caller takes it at once. */
    e->br_ok = sel_library_song_briefs(e->lib, e->br_keys, e->br_out, e->br_cap, &e->br_done);
    __atomic_store_n(&e->br_state, 2, __ATOMIC_RELEASE);
    return 1;
}

int sel_engine_song_briefs_busy(sel_engine* e) {
    return __atomic_load_n(&e->br_state, __ATOMIC_ACQUIRE) != 0;
}

int sel_engine_song_briefs_take(sel_engine* e, char* out, size_t cap, uint32_t* done, int* ok) {
    size_t n;

    if (__atomic_load_n(&e->br_state, __ATOMIC_ACQUIRE) != 2) return 0;
#if defined(SEL_LI_THREAD)
    (void)pthread_join(e->br_thread, NULL);
#endif
    n = e->br_cap < cap ? e->br_cap : cap;
    if (out != NULL && e->br_ok) memcpy(out, e->br_out, n);
    if (done != NULL) *done = e->br_done;
    if (ok != NULL) *ok = e->br_ok;
    free(e->br_keys);
    free(e->br_out);
    e->br_keys = NULL;
    e->br_out = NULL;
    __atomic_store_n(&e->br_state, 0, __ATOMIC_RELEASE);
    return 1;
}

/* I961c: the keys of playlist `id` as a posted read (the song_briefs pattern above): a worker thread waits for the library, the page
 * posts, then takes the answer on a later turn. The UI thread never waits on the library for it. */
static void playlist_keys_read(sel_engine* e) {
    uint32_t n = 0;

    /* I1058a: fetch an unfetched HippoPlayer list on this worker thread before reading its keys. */
    e->pk_filled = e->lib != NULL && sel_hippo_ensure_playlist(e->lib, e->pk_id) == 1;
    e->pk_ok = e->lib != NULL && sel_library_playlist_keys(e->lib, e->pk_id, e->pk_out, (uint32_t)e->pk_cap, &n) == SEL_FOLDER_OK;
    e->pk_n = e->pk_ok ? n : 0u;
    __atomic_store_n(&e->pk_state, 2, __ATOMIC_RELEASE);
}

#if defined(SEL_LI_THREAD)
static void* playlist_keys_job(void* arg) {
    playlist_keys_read((sel_engine*)arg);
    return NULL;
}
#endif

int sel_engine_playlist_keys_post(sel_engine* e, uint32_t id, size_t cap) {
    if (e->lib == NULL || cap < 2u || __atomic_load_n(&e->pk_state, __ATOMIC_ACQUIRE) != 0) return 0;
    e->pk_out = (char*)malloc(cap);
    if (e->pk_out == NULL) return 0;
    e->pk_out[0] = '\0';
    e->pk_id = id;
    e->pk_cap = cap;
    e->pk_n = 0u;
    e->pk_ok = 0;
#if defined(SEL_LI_THREAD)
    __atomic_store_n(&e->pk_state, 1, __ATOMIC_RELEASE);
    if (pthread_create(&e->pk_thread, NULL, playlist_keys_job, e) == 0) return 1;
#endif
    playlist_keys_read(e); /* no thread (Amiga, or creation failed): answered in this call */
    return 1;
}

int sel_engine_playlist_keys_busy(sel_engine* e) {
    return __atomic_load_n(&e->pk_state, __ATOMIC_ACQUIRE) != 0;
}

int sel_engine_playlist_keys_take(sel_engine* e, uint32_t* id, char* out, size_t cap, uint32_t* n, int* ok) {
    if (__atomic_load_n(&e->pk_state, __ATOMIC_ACQUIRE) != 2) return 0;
#if defined(SEL_LI_THREAD)
    (void)pthread_join(e->pk_thread, NULL);
#endif
    if (id != NULL) *id = e->pk_id;
    if (out != NULL && e->pk_ok) memcpy(out, e->pk_out, e->pk_cap < cap ? e->pk_cap : cap);
    if (n != NULL) *n = e->pk_n;
    if (ok != NULL) *ok = e->pk_ok;
    free(e->pk_out);
    e->pk_out = NULL;
    if (e->pk_filled) { /* I1058e: the list now has songs, so the tree count is stale; posted, never read here (I829) */
        e->pk_filled = 0;
        if (e->snap != NULL && e->snap_mode == 1u) {
            __atomic_store_n(&e->pk_reload, 1, __ATOMIC_RELEASE); /* I1082e: the UI thread never posts an engine read; the pump does */
        } else {
            folders_reload_posted(e);
        }
    }
    __atomic_store_n(&e->pk_state, 0, __ATOMIC_RELEASE);
    return 1;
}

int sel_engine_lib_nowait(int on) {
    return sel_library_nowait(on);
}

const char* sel_engine_lib_site(const char* tag) {
    return sel_library_site(tag);
}

uint32_t sel_engine_lib_deferred(void) {
    return sel_library_deferred();
}

static int view_row_path_live(sel_engine* e, uint32_t row, char* out, size_t cap) {
    const sel_view_state* v = &e->view.pub;
    const sel_queue* q = v->source == SEL_VIEW_QUERY ? &e->qview : &e->queue;
    const char* path;
    uint32_t at;

    if (row >= v->row_n || cap == 0u) {
        return 0;
    }
    if (v->source == SEL_VIEW_BROWSE) {
        at = v->window_start + row;
        return at < e->browse.count && !e->browse.entries[at].is_dir &&
               sel_browse_join(out, cap, e->browse.path, sel_browse_name(&e->browse, at));
    }
    if (v->rows[row].kind != (uint32_t)SEL_ROW_QUEUE) {
        return 0;
    }
    at = sel_queue_index_of(q, v->rows[row].id);
    path = at == SEL_QUEUE_NONE ? NULL : sel_queue_path(q, at);
    if (path == NULL || strlen(path) >= cap) {
        return 0;
    }
    memcpy(out, path, strlen(path) + 1u);
    return 1;
}

/* ---- SONGS_* bulk verbs (I632b, multi-select plan section 4) --------------------------------------------------------------
 * One verb resolves a whole selection ("0-11,40,52-60") against the engine's own list, so the order, the single history
 * snapshot and the single QUEUE_CHANGED hold however many songs it names. The ranges text may be longer than one command line:
 * SONGS_RANGES stages chunks that the next SONGS_* verb prepends to its own. The count of songs handled is the sentinel
 * songs_runs / songs_done in the engine stats, the same way PLAYLIST_IMPORT reports (import_added). */

enum { SONGS_QUEUE, SONGS_VIEW, SONGS_PLAYLIST, SONGS_COLLECTION, SONGS_HITS };

typedef struct songs_sel {
    int kind;
    uint32_t plid;
    uint32_t count;        /* rows in the list */
    uint32_t* idx;         /* the selected row indices, ascending */
    uint32_t n;
    char* keys;            /* playlist: the keys, NUL separated */
    const char** key_at;   /* playlist: key of row i */
    char* pbuf;            /* the selected songs' paths, NUL separated, in list order (resolved before any verb moves a row) */
    const char** plist;    /* path of the j-th song of the selection; rows that name no song are left out */
    uint32_t pn;
    uint32_t skipped;      /* selected rows that name no song: group, folder, playlist, album, heading and divider rows */
} songs_sel;

static void songs_sel_free(songs_sel* s) {
    free(s->idx);
    free(s->keys);
    free(s->key_at);
    free(s->pbuf);
    free(s->plist);
    memset(s, 0, sizeof *s);
}

static void cmd_SONGS_RANGES(sel_engine* e, const sel_message* m) {
    size_t n = strlen(m->args[0].v.s);
    char* grown = (char*)realloc(e->songs_ranges, e->songs_ranges_len + n + 2u);
    if (grown == NULL) {
        sel_engine_report_error(e, "no_memory", "SONGS_RANGES");
        return;
    }
    e->songs_ranges = grown;
    if (e->songs_ranges_len > 0u && n > 0u) e->songs_ranges[e->songs_ranges_len++] = ',';
    memcpy(e->songs_ranges + e->songs_ranges_len, m->args[0].v.s, n + 1u);
    e->songs_ranges_len += n;
}

static void songs_unstage(sel_engine* e) {
    free(e->songs_ranges);
    e->songs_ranges = NULL;
    e->songs_ranges_len = 0u;
}

static int songs_resolve(sel_engine* e, const char* verb, songs_sel* s);

/* Binds the verb's list, checks the version and expands the ranges. 0: nothing to do (an ERROR was reported, or stale). */
static int songs_open_ex(sel_engine* e, const char* verb, const char* list, uint32_t version, const char* inline_ranges,
                         int64_t tail_from, songs_sel* s);

static int songs_open(sel_engine* e, const char* verb, const char* list, uint32_t version, const char* inline_ranges,
                      songs_sel* s) {
    return songs_open_ex(e, verb, list, version, inline_ranges, -1, s);
}

/* tail_from >= 0 (PLAY_CONTEXT): the selection is the rows tail_from .. last, instead of the ranges text. */
static int songs_open_ex(sel_engine* e, const char* verb, const char* list, uint32_t version, const char* inline_ranges,
                         int64_t tail_from, songs_sel* s) {
    uint32_t pass, have;
    char* text = NULL;
    const char* p;
    size_t sl = e->songs_ranges_len, il = strlen(inline_ranges);
    uint32_t lo, hi, prev_hi = 0;
    int first = 1, rc;

    memset(s, 0, sizeof *s);
    if (strcmp(list, "queue") == 0) {
        s->kind = SONGS_QUEUE;
        s->count = e->queue.count;
        have = e->queue.version;
    } else if (strcmp(list, "view") == 0) {
        sel_view_src vs;
        const sel_view_state* v = &e->view.pub;
        s->kind = SONGS_VIEW;
        view_src(e, &vs);
        sel_view_refresh(&e->view, &vs);
        s->count = v->row_count;
        have = v->version;
    } else if (strncmp(list, "playlist:", 9) == 0 && list[9] >= '0' && list[9] <= '9') {
        uint32_t n = 0, i;
        char* k;
        s->kind = SONGS_PLAYLIST;
        s->plid = (uint32_t)strtoul(list + 9, NULL, 10);
        {
            sel_view_src vs;
            view_src(e, &vs);
            sel_view_refresh(&e->view, &vs);
            have = e->view.pub.version; /* fgen is in its signature: every playlist change reloads the folder rows */
        }
        s->keys = (char*)malloc(PLAYLIST_KEYS_CAP);
        if (e->lib == NULL || s->keys == NULL || sel_library_playlist_keys(e->lib, s->plid, s->keys, PLAYLIST_KEYS_CAP, &n) != SEL_FOLDER_OK) {
            sel_engine_report_error(e, "bad_list", verb);
            songs_sel_free(s);
            songs_unstage(e);
            return 0;
        }
        s->key_at = (const char**)malloc(((size_t)n + 1u) * sizeof *s->key_at);
        if (s->key_at == NULL) {
            sel_engine_report_error(e, "no_memory", verb);
            songs_sel_free(s);
            songs_unstage(e);
            return 0;
        }
        for (i = 0, k = s->keys; i < n; i++, k += strlen(k) + 1u) s->key_at[i] = k;
        s->count = n;
    } else if (strcmp(list, "collection") == 0 || strcmp(list, "hits") == 0) {
        /* I994b: the open collection page (version = its serial) or the source-search hit list (version = search_serial). Both are
         * flat lists of song keys: key_at points into the page rows / hit table, a row that names no song is a NULL entry. */
        uint32_t i, stride = 2u;
        const char* r;
        if (list[0] == 'c') {
            const sel_collection_page* pg = &e->coll;
            s->kind = SONGS_COLLECTION;
            have = pg->serial;
            if (pg->serial == 0u || pg->rows == NULL) {
                sel_engine_report_error(e, "bad_list", verb);
                songs_unstage(e);
                return 0;
            }
            stride = pg->drill == (uint32_t)SEL_DRILL_PAGE_GROUPS || pg->drill == (uint32_t)SEL_DRILL_PAGE_ROOT ? 3u : 2u;
            s->count = pg->songs;
            s->key_at = (const char**)calloc((size_t)s->count + 1u, sizeof *s->key_at);
            if (s->key_at == NULL) {
                sel_engine_report_error(e, "no_memory", verb);
                songs_sel_free(s);
                songs_unstage(e);
                return 0;
            }
            for (i = 0, r = pg->rows; i < s->count; i++) {
                uint32_t c;
                if (stride == 2u) s->key_at[i] = r; /* a drill group page lists groups, not songs: those rows stay NULL */
                for (c = 0; c < stride; c++) r += strlen(r) + 1u;
            }
            if (pg->order != NULL) { /* I994d1: the list is the shown rows in shown order, so start and every range index are shown positions */
                const char** shown = (const char**)calloc((size_t)pg->shown + 1u, sizeof *shown);
                if (shown == NULL) {
                    sel_engine_report_error(e, "no_memory", verb);
                    songs_sel_free(s);
                    songs_unstage(e);
                    return 0;
                }
                for (i = 0; i < pg->shown; i++) shown[i] = s->key_at[pg->order[i]];
                free((void*)s->key_at);
                s->key_at = shown;
                s->count = pg->shown;
            }
            e->songs_collection_opens++;
        } else {
            s->kind = SONGS_HITS;
            have = e->search_serial;
            if (search_table_busy(e)) { /* the worker is filling the table: the list the UI saw is gone */
                e->songs_stale++;
                sel_engine_report_error(e, "stale", verb);
                songs_unstage(e);
                return 0;
            }
            s->count = search_total(e);
            s->key_at = (const char**)calloc((size_t)s->count + 1u, sizeof *s->key_at);
            if (s->key_at == NULL) {
                sel_engine_report_error(e, "no_memory", verb);
                songs_sel_free(s);
                songs_unstage(e);
                return 0;
            }
            for (i = 0; i < s->count; i++) s->key_at[i] = search_hit_at(e, i, NULL)->key;
            e->songs_hits_opens++;
        }
    } else {
        sel_engine_report_error(e, "bad_list", verb);
        songs_unstage(e);
        return 0;
    }
    if (version != have) {
        e->songs_stale++;
        sel_engine_report_error(e, "stale", verb);
        songs_sel_free(s);
        songs_unstage(e);
        return 0;
    }
    text = (char*)malloc(sl + il + 32u);
    if (text == NULL) {
        sel_engine_report_error(e, "no_memory", verb);
        songs_sel_free(s);
        songs_unstage(e);
        return 0;
    }
    text[0] = '\0';
    if (sl > 0u) memcpy(text, e->songs_ranges, sl + 1u);
    if (il > 0u) {
        if (sl > 0u) strcat(text, ",");
        strcat(text, inline_ranges);
    }
    songs_unstage(e);
    if (tail_from >= 0) {
        if ((uint64_t)tail_from >= s->count) {
            sel_engine_report_error(e, "range", verb);
            free(text);
            songs_sel_free(s);
            return 0;
        }
        snprintf(text, sl + il + 32u, "%u-%u", (unsigned)tail_from, (unsigned)(s->count - 1u));
    }
    for (pass = 0; pass < 2u; pass++) {
        s->n = 0;
        first = 1;
        p = text;
        while ((rc = sel_ranges_next(&p, &lo, &hi)) == 1) {
            uint32_t i;
            if (hi >= s->count || (!first && lo <= prev_hi)) {
                rc = -1;
                break;
            }
            for (i = lo; i <= hi; i++) {
                if (pass == 1u) s->idx[s->n] = i;
                s->n++;
            }
            prev_hi = hi;
            first = 0;
        }
        if (rc < 0) {
            sel_engine_report_error(e, "range", verb);
            free(text);
            songs_sel_free(s);
            return 0;
        }
        if (pass == 0u) {
            s->idx = (uint32_t*)malloc(((size_t)s->n + 1u) * sizeof *s->idx);
            if (s->idx == NULL) {
                sel_engine_report_error(e, "no_memory", verb);
                free(text);
                songs_sel_free(s);
                return 0;
            }
        }
    }
    free(text);
    if (!songs_resolve(e, verb, s)) {
        songs_sel_free(s);
        return 0;
    }
    e->songs_skipped = s->skipped;
    return 1;
}

/* The path of selected row `i` into out; 0 when the row names no song (a divider, a directory, an album or heading row). */
static int songs_row_path(sel_engine* e, const songs_sel* s, uint32_t i, char* out, size_t cap) {
    const char* path = NULL;
    uint32_t at = s->idx[i];
    if (s->kind == SONGS_PLAYLIST || s->kind == SONGS_COLLECTION || s->kind == SONGS_HITS) {
        path = s->key_at[at];
    } else if (s->kind == SONGS_QUEUE) {
        path = row_is_divider(&e->queue, at) ? NULL : sel_queue_path(&e->queue, at);
    } else {
        const sel_view_state* v = &e->view.pub;
        if (v->source == SEL_VIEW_BROWSE) {
            return at < e->browse.count && !e->browse.entries[at].is_dir &&
                   sel_browse_join(out, cap, e->browse.path, sel_browse_name(&e->browse, at));
        }
        if (v->source == SEL_VIEW_HOME || v->source == SEL_VIEW_SEARCH) {
            const sel_view_row* r = &e->view.frows[at];
            path = r->kind == SEL_ROW_HOME && !r->album && !r->composer ? r->key : NULL;
        } else if (v->source == SEL_VIEW_FOLDERS) {
            return 0; /* folder and playlist rows only: a playlist is not a song, its songs are listed under playlist:<id> */
        } else if (v->style == SEL_VIEW_STYLE_TREE || v->style == SEL_VIEW_STYLE_DRILLDOWN) {
            /* The row index counts group nodes too: the view maps it to a queue entry, a node row names no song. */
            sel_view_src vs;
            uint32_t qi;
            view_src(e, &vs);
            if (!sel_view_song_at(&e->view, &vs, at, &qi)) return 0;
            path = sel_queue_path(vs.queue, qi);
        } else {
            const sel_queue* q = v->source == SEL_VIEW_QUERY ? &e->qview : &e->queue;
            path = row_is_divider(q, at) ? NULL : sel_queue_path(q, at);
        }
    }
    if (path == NULL || strlen(path) >= cap) return 0;
    memcpy(out, path, strlen(path) + 1u);
    return 1;
}

/* Resolves every selected row to its path once, up front: a verb that inserts or removes moves the rows under the indices. */
static int songs_resolve(sel_engine* e, const char* verb, songs_sel* s) {
    char path[SEL_DEFERRED_PATH_MAX];
    size_t used = 0, cap = 0;
    uint32_t i, j;
    s->plist = (const char**)malloc(((size_t)s->n + 1u) * sizeof *s->plist);
    if (s->plist == NULL) {
        sel_engine_report_error(e, "no_memory", verb);
        return 0;
    }
    for (i = 0; i < s->n; i++) {
        size_t l;
        if (!songs_row_path(e, s, i, path, sizeof path)) continue;
        l = strlen(path) + 1u;
        if (used + l > cap) {
            char* grown = (char*)realloc(s->pbuf, cap = (used + l) * 2u);
            if (grown == NULL) {
                sel_engine_report_error(e, "no_memory", verb);
                return 0;
            }
            s->pbuf = grown;
        }
        memcpy(s->pbuf + used, path, l);
        used += l;
        s->pn++;
    }
    s->skipped = s->n - s->pn;
    for (i = 0, j = 0; j < s->pn; j++, i += (uint32_t)strlen(s->pbuf + i) + 1u) s->plist[j] = s->pbuf + i;
    return 1;
}

static void songs_done(sel_engine* e, const char* verb, uint32_t done) {
    char msg[64];
    e->songs_runs++;
    e->songs_done = done;
    snprintf(msg, sizeof msg, "%s %u skipped %u", verb, (unsigned)done, (unsigned)e->songs_skipped);
    emit_log(e, "songs", msg);
}

/* Inserts the selection into the queue as one history step and one QUEUE_CHANGED. at == SEL_QUEUE_NONE appends. Returns the
 * songs inserted; *first receives the queue position of the first one. */
static uint32_t songs_insert(sel_engine* e, const char* verb, const songs_sel* s, uint32_t at, uint32_t* first) {
    uint32_t i, done = 0, id;
    sel_history_record(&e->history, &e->queue);
    for (i = 0; i < s->pn; i++) {
        if (!engine_queue_insert(e, &e->queue, at == SEL_QUEUE_NONE ? SEL_QUEUE_NONE : at + done, s->plist[i], &id)) {
            sel_engine_report_error(e, "queue_full", verb);
            break;
        }
        if (done == 0u) *first = at == SEL_QUEUE_NONE ? sel_queue_index_of(&e->queue, id) : at;
        done++;
    }
    if (done == 0u) {
        sel_history_forget(&e->history);
    } else {
        emit_queue_changed(e);
    }
    return done;
}

static uint32_t songs_after_playing(const sel_engine* e) {
    return e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) + 1u : e->q_hint;
}

static void songs_play_next(sel_engine* e, const char* verb, const char* list, uint32_t version, const char* ranges) {
    songs_sel s;
    uint32_t first = 0;
    if (!songs_open(e, verb, list, version, ranges, &s)) return;
    songs_done(e, verb, songs_insert(e, verb, &s, songs_after_playing(e), &first));
    songs_sel_free(&s);
}

static void cmd_SONGS_PLAY_NEXT(sel_engine* e, const sel_message* m) {
    songs_play_next(e, "SONGS_PLAY_NEXT", m->args[0].v.s, m->args[1].v.u, m->args[2].v.s);
}

static void cmd_SONGS_QUEUE_ADD(sel_engine* e, const sel_message* m) {
    songs_sel s;
    uint32_t first = 0;
    if (!songs_open(e, "SONGS_QUEUE_ADD", m->args[0].v.s, m->args[1].v.u, m->args[2].v.s, &s)) return;
    songs_done(e, "SONGS_QUEUE_ADD", songs_insert(e, "SONGS_QUEUE_ADD", &s, queue_handadd_end(e), &first));
    songs_sel_free(&s);
}

/* D4: the songs join the queue after the playing one, in list order, and the first starts. Rows of the queue itself are
 * already queued: the first selected one starts where it is. */
static void cmd_SONGS_PLAY(sel_engine* e, const sel_message* m) {
    songs_sel s;
    uint32_t first = 0, done = 0, i;
    if (!songs_open(e, "SONGS_PLAY", m->args[0].v.s, m->args[1].v.u, m->args[2].v.s, &s)) return;
    if (s.kind == SONGS_QUEUE) {
        for (i = 0; i < s.n; i++) {
            if (!row_is_divider(&e->queue, s.idx[i])) {
                if (done++ == 0u) first = s.idx[i];
            }
        }
        if (done > 0u) queue_start(e, first);
    } else {
        done = songs_insert(e, "SONGS_PLAY", &s, songs_after_playing(e), &first);
        if (done > 0u) queue_start(e, first);
    }
    songs_done(e, "SONGS_PLAY", done);
    songs_sel_free(&s);
}

/* I994a: PLAY_CONTEXT list version start [name]. The clicked row plays now, the rows after it in the list continue after the
 * hand-added songs. One history step, one QUEUE_CHANGED. The old context's remaining rows are replaced; when the queue is full
 * the oldest played context rows go first, then the context is cut at capacity (the clicked row is inserted first). */
static void cmd_PLAY_CONTEXT(sel_engine* e, const sel_message* m) {
    static const char verb[] = "PLAY_CONTEXT";
    songs_sel s;
    sel_queue* q = &e->queue;
    uint32_t i, done = 0, first = 0, from, id, need_text = 0, dropped;
    size_t nl;
    int random_start = m->args[2].v.u == SEL_CONTEXT_START_RANDOM;

    if (!songs_open_ex(e, verb, m->args[0].v.s, m->args[1].v.u, "", random_start ? 0 : (int64_t)m->args[2].v.u, &s)) return;
    if (s.kind == SONGS_QUEUE) { /* the queue is its own context: start the row where it is, touch nothing else */
        if (s.n > 0u && !row_is_divider(q, s.idx[0])) {
            queue_start(e, s.idx[0]);
            done = 1u;
        }
        songs_done(e, verb, done);
        songs_sel_free(&s);
        return;
    }
    if (s.pn == 0u) {
        songs_done(e, verb, 0u);
        songs_sel_free(&s);
        return;
    }
    if (random_start) { /* the engine picks the start row (shuffle button): that row plays first, row 0 takes its place */
        uint32_t r = sel_xorshift32(sel_shuffle_seed(e->host->clock_ms(e->host) ^ e->rng)) % s.pn;
        const char* t = s.plist[0];

        e->rng = sel_xorshift32(e->rng + r + 1u);
        s.plist[0] = s.plist[r];
        s.plist[r] = t;
        e->context_random_starts++;
    }
    if (expand_hit(e, s.plist[0], 1)) { /* I285k step 2: the clicked row is a playlist hit */
        songs_done(e, verb, 1u);
        songs_sel_free(&s);
        return;
    }
    sel_history_record(&e->history, q);
    /* 1. the old context's remaining rows go (entries after the playing one; all from the hint when nothing plays) */
    from = e->q_playing ? sel_queue_index_of(q, e->q_playing) + 1u : e->q_hint;
    for (i = from; i < q->count;) {
        if ((q->entries[i].flags & SEL_QUEUE_FLAG_CONTEXT) != 0u) queue_take(e, q->entries[i].id);
        else i++;
    }
    /* 2. make room: oldest played context rows first (section 7) */
    for (i = 0; i < s.pn; i++) need_text += (uint32_t)strlen(s.plist[i]) + 1u;
    if (q == &e->queue) (void)queue_reserve(e, s.pn, need_text); /* I1373-2: grow instead of dropping played rows */
    for (i = 0; i < q->count && i < from && (q->count + s.pn > q->capacity || need_text > q->text_bytes - q->text_used);) {
        if ((q->entries[i].flags & SEL_QUEUE_FLAG_CONTEXT) != 0u && q->entries[i].id != e->q_playing) {
            queue_take(e, q->entries[i].id);
            from--;
        } else {
            i++;
        }
    }
    /* 3. the clicked row right after the playing entry, then the rest at the end (everything after is hand-added) */
    if (!engine_queue_insert(e, q, from, s.plist[0], &id)) {
        sel_history_forget(&e->history);
        sel_engine_report_error(e, "queue_full", verb);
        songs_sel_free(&s);
        return;
    }
    first = from;
    q->entries[first].flags |= SEL_QUEUE_FLAG_CONTEXT;
    done = 1u;
    for (i = 1; i < s.pn; i++) {
        if (!engine_queue_insert(e, q, q->count, s.plist[i], &id)) break;
        q->entries[q->count - 1u].flags |= SEL_QUEUE_FLAG_CONTEXT;
        done++;
    }
    /* I406b: the search hits that enter the queue are handed to the library, as queue_insert does; YT-IDS-D4F7: all of them in one
     * writer op (I1549b's op per hit filled the ring, and the rows past the cap showed their youtube:<id> key). */
    (void)search_pin_keys(e, (const char* const*)s.plist, done, 0, "PLAY_CONTEXT");
    dropped = s.pn - done;
    if (dropped > 0u) {
        sel_engine_report_error(e, "queue_full", verb);
    }
    nl = strlen(m->argc > 3 ? m->args[3].v.s : "");
    if (nl >= SEL_CTX_NAME_MAX) {
        nl = SEL_CTX_NAME_MAX - 1u;
        while (nl > 0u && (((unsigned char)m->args[3].v.s[nl]) & 0xC0u) == 0x80u) nl--; /* cut on a UTF-8 boundary */
    }
    if (nl > 0u) memcpy(e->ctx_name, m->args[3].v.s, nl);
    e->ctx_name[nl] = '\0';
    e->context_plays++;
    e->context_rows += done;
    e->ctx_start_id = q->entries[first].id;
    emit_queue_changed(e);
    queue_start(e, first);
    songs_done(e, verb, done);
    songs_sel_free(&s);
}

/* I951: the batch appends run on the writer thread. The selected paths travel NUL separated in op->res (pn of them); u1 = playlist id,
 * n1 = appended. The list is already resolved, so the songs_sel is freed on the command thread. */
static void wq_songs_playlist_add_run(sel_library* lib, sel_wq_op* op) {
    const char* p = (const char*)op->res;
    uint32_t i;
    op->rc = SEL_FOLDER_OK;
    if (op->u1 == 0u) { /* playlist 0: a new, empty playlist named op->s[0] (the song menu's New Playlist item); the queue is not copied into it */
        op->rc = sel_library_playlist_add(lib, op->s[0], 0u, "", &op->u1);
        if (op->rc != SEL_FOLDER_OK) return;
    }
    for (i = 0; i < op->u2; i++, p += strlen(p) + 1u) {
        op->rc = sel_library_playlist_add_song(lib, op->u1, p);
        if (op->rc != SEL_FOLDER_OK) return;
        op->n1++;
    }
}

static void wq_songs_playlist_add_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, "SONGS_PLAYLIST_ADD");
    if (op->n1 > 0) folders_reload_posted(e);
    songs_done(e, "SONGS_PLAYLIST_ADD", (uint32_t)op->n1);
}

/* Copies `n` strings of a songs_sel into a NUL separated host buffer owned by the op; 0 when it cannot be had. */
static int songs_wq_paths(sel_engine* e, sel_wq_op* op, const char* const* list, uint32_t n) {
    size_t total = 1u;
    uint32_t i;
    char* w;
    for (i = 0; i < n; i++) total += strlen(list[i]) + 1u;
    op->res = e->host->mem_alloc(e->host, total, SEL_MEM_FAST);
    if (op->res == NULL) return 0;
    for (w = (char*)op->res, i = 0; i < n; i++) {
        size_t len = strlen(list[i]) + 1u;
        memcpy(w, list[i], len);
        w += len;
    }
    *w = '\0';
    return 1;
}

static void wq_songs_discard(sel_engine* e, sel_wq_op* op) {
    e->host->mem_free(e->host, op->buf); /* the op was not submitted: wq_op_free will not see it */
    op->buf = NULL;
}

static void cmd_SONGS_PLAYLIST_ADD(sel_engine* e, const sel_message* m) {
    songs_sel s;
    sel_wq_op* op;
    if (!folder_ready(e, "SONGS_PLAYLIST_ADD")) return;
    if (!songs_open(e, "SONGS_PLAYLIST_ADD", m->args[1].v.s, m->args[2].v.u, m->args[3].v.s, &s)) return;
    op = wq_new(e, wq_songs_playlist_add_run, wq_songs_playlist_add_done,
                m->argc > 4 && m->args[4].v.s[0] != '\0' ? m->args[4].v.s : "New Playlist", NULL, NULL); /* PLAYLIST-NEW-NAME-8C4F: optional name */
    if (op != NULL && s.pn > 0u && !songs_wq_paths(e, op, s.plist, s.pn)) {
        wq_songs_discard(e, op);
        op = NULL;
    }
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "SONGS_PLAYLIST_ADD");
        songs_done(e, "SONGS_PLAYLIST_ADD", 0u);
    } else if (s.pn == 0u) { /* nothing to write: finish as the old loop did */
        wq_songs_discard(e, op);
        songs_done(e, "SONGS_PLAYLIST_ADD", 0u);
    } else {
        op->u1 = (uint32_t)m->args[0].v.u;
        op->u2 = s.pn;
        wq_submit(e);
    }
    songs_sel_free(&s);
}

/* I951: playlist removal (u1 = playlist, u2 = count, res = row indices high to low) and library removal (res = paths, u2 = count) run
 * on the writer thread; n1 = removed. */
static void wq_songs_remove_pl_run(sel_library* lib, sel_wq_op* op) {
    const uint32_t* idx = (const uint32_t*)op->res;
    uint32_t i;
    op->rc = SEL_FOLDER_OK;
    for (i = 0; i < op->u2; i++) {
        op->rc = sel_library_playlist_remove_song(lib, op->u1, idx[i]);
        if (op->rc != SEL_FOLDER_OK) return;
        op->n1++;
    }
}

static void wq_songs_remove_pl_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, "SONGS_REMOVE");
    if (op->n1 > 0) folders_reload_posted(e);
    songs_done(e, "SONGS_REMOVE", (uint32_t)op->n1);
}

static void wq_songs_remove_lib_run(sel_library* lib, sel_wq_op* op) {
    const char* p = (const char*)op->res;
    uint32_t i;
    op->rc = SEL_FOLDER_OK;
    for (i = 0; i < op->u2; i++, p += strlen(p) + 1u) {
        uint32_t removed = 0;
        op->rc = sel_library_song_remove(lib, p, &removed);
        if (op->rc != SEL_FOLDER_OK) return;
        op->n1++;
    }
}

static void wq_songs_remove_lib_done(sel_engine* e, sel_wq_op* op) {
    if (op->rc != SEL_FOLDER_OK) folder_report(e, op->rc, "SONGS_REMOVE");
    if (op->n1 > 0) library_catalogue_changed(e);
    songs_done(e, "SONGS_REMOVE", (uint32_t)op->n1);
}

/* Queues a SONGS_REMOVE write; 1 when it was submitted (songs_done then comes from the done callback), 0 when the caller finishes now. */
static int songs_remove_queue(sel_engine* e, const songs_sel* s, int playlist) {
    sel_wq_op* op;
    uint32_t i, count = playlist ? s->n : s->pn;
    if (count == 0u) return 0;
    op = wq_new(e, playlist ? wq_songs_remove_pl_run : wq_songs_remove_lib_run, playlist ? wq_songs_remove_pl_done : wq_songs_remove_lib_done,
                NULL, NULL, NULL);
    if (op != NULL) {
        int ok;
        if (playlist) {
            uint32_t* idx = (uint32_t*)e->host->mem_alloc(e->host, count * sizeof *idx, SEL_MEM_FAST);
            ok = idx != NULL;
            if (ok) {
                for (i = 0; i < count; i++) idx[i] = s->idx[count - 1u - i]; /* high to low: the lower indices stay valid */
                op->res = idx;
            }
        } else {
            ok = songs_wq_paths(e, op, s->plist, count);
        }
        if (!ok) {
            wq_songs_discard(e, op);
            op = NULL;
        }
    }
    if (op == NULL) {
        sel_engine_report_error(e, "library_busy", "SONGS_REMOVE");
        return 0;
    }
    op->u1 = s->plid;
    op->u2 = count;
    wq_submit(e);
    return 1;
}

static void cmd_SONGS_REMOVE(sel_engine* e, const sel_message* m) {
    songs_sel s;
    uint32_t i, done = 0;
    if (!songs_open(e, "SONGS_REMOVE", m->args[0].v.s, m->args[1].v.u, m->args[2].v.s, &s)) return;
    if (s.kind == SONGS_QUEUE) {
        uint32_t* ids = (uint32_t*)malloc(((size_t)s.n + 1u) * sizeof *ids);
        if (ids == NULL) {
            sel_engine_report_error(e, "no_memory", "SONGS_REMOVE");
        } else {
            for (i = 0; i < s.n; i++) ids[i] = e->queue.entries[s.idx[i]].id;
            if (s.n > 0u) sel_history_record(&e->history, &e->queue);
            for (i = 0; i < s.n; i++) {
                if (queue_take(e, ids[i]) != SEL_QUEUE_NONE) done++;
            }
            if (done > 0u) emit_queue_changed(e);
            free(ids);
        }
    } else if (folder_ready(e, "SONGS_REMOVE")) {
        if (songs_remove_queue(e, &s, s.kind == SONGS_PLAYLIST)) { /* songs_done follows from the writer's done callback */
            songs_sel_free(&s);
            return;
        }
    }
    songs_done(e, "SONGS_REMOVE", done);
    songs_sel_free(&s);
}

static void cmd_VIEW_SHOW(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    view_src(e, &s);
    e->view.active = 1;
    if (!sel_view_show(&e->view, &s, m->args[0].v.s)) {
        sel_engine_report_error(e, "unknown_view", m->args[0].v.s);
    }
}

/* UI_SWITCH <id>: the engine owns no UI, so it only holds the request; the shell takes it after its next pump. */
static void cmd_UI_SWITCH(sel_engine* e, const sel_message* m) {
    const char* id = m->args[0].v.s;
    if (id == NULL || strlen(id) >= sizeof e->ui_switch) {
        sel_engine_report_error(e, "range", "UI_SWITCH");
        return;
    }
    strcpy(e->ui_switch, id);
}

int sel_engine_in_batch(const sel_engine* e) {
    return e->in_batch != 0u;
}

int sel_engine_take_quit(sel_engine* e) {
    int q = e->quit != 0u;
    e->quit = 0;
    return q;
}

void sel_engine_set_ui_view_styles(sel_engine* e, uint32_t mask) {
    e->ui_view_styles = mask != 0u ? mask : SEL_VIEW_STYLES_CLASSIC;
}

int sel_engine_take_ui_switch(sel_engine* e, char* id, size_t cap) {
    if (e->ui_switch[0] == '\0' || strlen(e->ui_switch) >= cap) {
        return 0;
    }
    strcpy(id, e->ui_switch);
    e->ui_switch[0] = '\0';
    return 1;
}

static void cmd_VIEW_CURSOR(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    view_src(e, &s);
    e->view.active = 1;
    if (!sel_view_cursor(&e->view, &s, m->args[0].v.s)) {
        sel_engine_report_error(e, "range", "VIEW_CURSOR");
    }
}

static void cmd_VIEW_WINDOW(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    view_src(e, &s);
    e->view.active = 1;
    if (!sel_view_window(&e->view, &s, m->args[0].v.u)) {
        sel_engine_report_error(e, "range", "VIEW_WINDOW");
    }
}

/* 1 when the active UI offers the style named `name` (an unknown name is left to sel_view_set_style to refuse). */
static int view_style_offered(const sel_engine* e, const char* name) {
    uint32_t i;
    for (i = 0; i < SEL_VIEW_STYLE_COUNT; i++) {
        if (strcmp(name, sel_view_style_label(i)) == 0) {
            return (e->ui_view_styles & SEL_VIEW_STYLE_BIT(i)) != 0u;
        }
    }
    return 1;
}

static void cmd_VIEW_STYLE(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    view_src(e, &s);
    if (!view_style_offered(e, m->args[0].v.s) || !sel_view_set_style(&e->view, &s, m->args[0].v.s)) {
        sel_engine_report_error(e, "unsupported_style", m->args[0].v.s);
        return;
    }
    e->view.active = 1;
    e->view.force_changed = 1;
}

static void cmd_VIEW_GROUP(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    view_src(e, &s);
    if (!sel_view_set_group(&e->view, &s, m->args[0].v.s)) {
        sel_engine_report_error(e, "unsupported", "VIEW_GROUP");
        return;
    }
    e->view.active = 1;
    e->view.force_changed = 1;
}

static void view_expand(sel_engine* e, const sel_message* m, int on, const char* name) {
    sel_view_src s;
    view_src(e, &s);
    e->view.active = 1;
    if (!sel_view_expand(&e->view, &s, m->args[0].v.u, on)) {
        sel_engine_report_error(e, "range", name);
        return;
    }
    e->view.force_changed = 1;
}

static void cmd_VIEW_EXPAND(sel_engine* e, const sel_message* m) {
    view_expand(e, m, 1, "VIEW_EXPAND");
}

static void cmd_VIEW_COLLAPSE(sel_engine* e, const sel_message* m) {
    view_expand(e, m, 0, "VIEW_COLLAPSE");
}

static void cmd_VIEW_DRILL(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    view_src(e, &s);
    e->view.active = 1;
    if (!sel_view_drill(&e->view, &s, m->args[0].v.u, m->args[1].v.s)) {
        sel_engine_report_error(e, "range", "VIEW_DRILL");
        return;
    }
    e->view.force_changed = 1;
}

/* Enter a directory, play a file, or start a queue entry. */
static void cmd_VIEW_ACTIVATE(sel_engine* e, const sel_message* m) {
    sel_view_src s;
    sel_view_state* v = &e->view.pub;
    uint32_t at;
    (void)m;
    e->view.active = 1;
    view_src(e, &s);
    sel_view_refresh(&e->view, &s);
    if (v->row_count == 0) {
        return;
    }
    at = v->cursor;
    if (v->source == SEL_VIEW_HOME || v->source == SEL_VIEW_SEARCH) {
        /* I191a: a song row joins the queue and starts (like a query row); an album row runs the album search
         * and shows it through VIEW_SOURCE query. Headings and the count line carry no key. */
        const sel_view_row* r = &e->view.frows[at];
        if (r->kind != SEL_ROW_HOME || r->key == NULL || strncmp(r->key, "action:", 7) == 0) { /* I1481: an action row is the UI's button, not a song */
            return;
        }
        if (r->composer) { /* I479: the Composers page's own request opens the composer's songs */
            sel_message q;
            memset(&q, 0, sizeof q);
            q.argc = 1;
            q.args[0].v.s = r->key;
            cmd_COMPOSERS_SHOW(e, &q);
            return;
        }
        if (r->album) {
            /* worst case: two quoted terms with every byte escaped, plus album:"" artist:"" and the NUL */
            char text[(SEL_QUERY_TEXT_MAX - 1) * 2 + 20];
            size_t o = 0;
            const char* k;
            /* I473: the album identity is name and artist, the art_ref "<album>\x1f<artist>" the row carries (I471). A row without an
             * artist opens the name alone. */
            const char* ref = r->art_ref != NULL ? r->art_ref : r->key;
            const char* us = strchr(ref, '\x1f');
            const char* part_end = us != NULL ? us : ref + strlen(ref);
            /* The query grammar escapes a quote or backslash inside quotes with a backslash. */
            o += (size_t)snprintf(text, sizeof text, "album:\"");
            for (k = ref; k < part_end; k++) {
                if (o + 4 > sizeof text) { /* an album name over SEL_QUERY_TEXT_MAX; never truncate */
                    sel_engine_report_error(e, "too_complex", "VIEW_ACTIVATE");
                    return;
                }
                if (*k == '"' || *k == '\\') {
                    text[o++] = '\\';
                }
                text[o++] = *k;
            }
            text[o++] = '"';
            if (us != NULL && us[1] != '\0') {
                o += (size_t)snprintf(text + o, sizeof text - o, " artist:\"");
                for (k = us + 1; *k != '\0'; k++) {
                    if (o + 4 > sizeof text) {
                        sel_engine_report_error(e, "too_complex", "VIEW_ACTIVATE");
                        return;
                    }
                    if (*k == '"' || *k == '\\') {
                        text[o++] = '\\';
                    }
                    text[o++] = *k;
                }
                text[o++] = '"';
            }
            text[o] = '\0';
            run_search_post(e, text, "VIEW_ACTIVATE", RS_VIEW);
        } else {
            uint32_t before = e->queue.count;
            queue_insert(e, before, r->key, "VIEW_ACTIVATE");
            if (e->queue.count > before) {
                queue_start(e, before);
            }
        }
        return;
    }
    if (v->source == SEL_VIEW_FOLDERS) {
        /* A playlist row loads the playlist into the queue and starts its first song; a folder row has
         * nothing to start (the tree is always shown open). */
        const sel_view_row* r = &e->view.frows[at];
        if (r->kind == SEL_ROW_PLAYLIST) playlist_play(e, r->id, "VIEW_ACTIVATE");
        return;
    }
    if (v->source != SEL_VIEW_BROWSE) {
        uint32_t qi;
        if (sel_view_enter(&e->view, &s, &qi)) {
            if (v->source == SEL_VIEW_QUERY) {
                /* A query row plays like PLAY_QUERY of one song: it joins the queue and starts. */
                uint32_t before = e->queue.count;
                queue_insert(e, before, sel_queue_path(&e->qview, qi), "VIEW_ACTIVATE");
                if (e->queue.count > before) {
                    queue_start(e, before);
                }
                return;
            }
            queue_start(e, qi);
        } else {
            e->view.force_changed = 1;
        }
        return;
    }
    {
        char path[SEL_BROWSE_PATH_MAX];
        char leaf[256];
        const char* name = sel_browse_name(&e->browse, at);
        int up = strcmp(name, "..") == 0;
        copy_str(leaf, sizeof leaf, sel_browse_basename(e->browse.path));
        if (!sel_browse_join(path, sizeof path, e->browse.path, name)) {
            sel_engine_report_error(e, "browse_failed", "VIEW_ACTIVATE");
            return;
        }
        if (e->browse.entries[at].is_dir) {
            if (browse_to(e, path, "VIEW_ACTIVATE")) {
                uint32_t found = up ? sel_browse_find(&e->browse, leaf) : 0;
                e->view.land = found < e->browse.count ? found : 0;
            }
        } else {
            uint32_t before = e->queue.count;
            queue_insert(e, before, path, "VIEW_ACTIVATE");
            if (e->queue.count > before) {
                queue_start(e, before);
            }
        }
    }
}

static void cmd_not_implemented(sel_engine* e, const sel_message* m) {
    sel_engine_report_error(e, "not_implemented", sel_cmd_name(m->id));
}

static void dispatch(sel_engine* e, const sel_message* m) {
    if (m->id != SEL_CMD_PLAY) {
        e->open_failed = 0; /* only the command right after a failed OPEN is the half of its pair */
    }
    switch ((sel_cmd_id)m->id) {
#define SEL_CASE(id)                                                                          \
    case SEL_CMD_##id:                                                                        \
        cmd_##id(e, m);                                                                       \
        break;
        SEL_CMD_IMPLEMENTED(SEL_CASE)
#undef SEL_CASE
    default:
        cmd_not_implemented(e, m);
        break;
    }
}

int sel_engine_cmd_implemented(uint32_t cmd_id) {
    switch ((sel_cmd_id)cmd_id) {
#define SEL_CASE(id) case SEL_CMD_##id:
        SEL_CMD_IMPLEMENTED(SEL_CASE)
#undef SEL_CASE
        return 1;
    default:
        return 0;
    }
}

/* ---- lifecycle ------------------------------------------------------- */

static int browse_name_claimed(void* ctx, const char* name) {
    const sel_engine* e = ctx;

    return sel_registry_claims_name(e->registry_count, e->registry_get, name);
}

static const char* g_create_why = "engine state";

const char* sel_engine_create_failure(void) {
    return g_create_why;
}

sel_engine* sel_engine_create(const sel_host* host, const sel_engine_config* cfg) {
    sel_engine* e = host->mem_alloc(host, sizeof *e, SEL_MEM_FAST);
    g_create_why = "engine state";
    uint32_t cmd_depth = cfg && cfg->cmd_queue_depth ? cfg->cmd_queue_depth : 64;
    uint32_t evt_depth = cfg && cfg->evt_queue_depth ? cfg->evt_queue_depth : 256;
    uint32_t queue_cap, queue_text;
    if (e == NULL) {
        return NULL;
    }
    memset(e, 0, sizeof *e);
    e->ui_view_styles = SEL_VIEW_STYLES_CLASSIC;
    e->search_timeout_ms = SEARCH_TIMEOUT_MS;
    e->search_timeout_one_ms = SEARCH_ONE_TIMEOUT_MS;
    e->sf_wait = -1;
    e->host = host;
    e->rp_host = *host;
    e->rp_host.config_get = rp_config_get;
    e->rp_host.ctx = e;
    e->pl_host = *host;
    e->pl_host.config_get = pl_config_get;
    e->pl_host.ctx = e;
    e->state.volume = 100;
    e->state.ctx_name = e->ctx_name; /* I994e: never NULL, even before the first publish */
    sel_loudness_gain_set(&e->loud, 0, SEL_GAIN_UNITY);
    sel_timer_init(&e->timer);
    (void)local_ms(e); /* primes the C library time zone state outside the render path */
    e->loops = 1;
    e->fade_ms = 3000;
    e->silence_ms = 5000;
    copy_str(e->state.options[SEL_OPT_REPEAT], SEL_OPTION_VALUE_MAX, "off");
    copy_str(e->state.options[SEL_OPT_LOOPS], SEL_OPTION_VALUE_MAX, "1");
    copy_str(e->state.options[SEL_OPT_FADE_MS], SEL_OPTION_VALUE_MAX, "3000");
    copy_str(e->state.options[SEL_OPT_MAX_SONG_MS], SEL_OPTION_VALUE_MAX, "0");
    copy_str(e->state.options[SEL_OPT_SILENCE_MS], SEL_OPTION_VALUE_MAX, "5000");
    copy_str(e->state.options[SEL_OPT_CROSSFADE], SEL_OPTION_VALUE_MAX, "0");
    e->nx = SEL_SLOT_NONE;
    e->nx_slot = SEL_SLOT_NONE;
    e->state.mixed_path = 1;
    e->rate = 44100;
    e->mixed_path = 1;
    e->resampler = SEL_MIX_RESAMPLE_LINEAR;
    sel_mix_stage_init(&e->stage, e->rate);
    sel_viz_tap_init(&e->viz);
    e->state.viz = sel_viz_current(&e->viz);
    e->state.tv_viz = sel_viz_tv_current(&e->viz);
    {
        /* The 256-point FFT is skipped below a 68030; an absent probe means a desktop. */
        int64_t cpu = cfg ? sel_tag_find(cfg->machine, SEL_MACHINE_CPU, SEL_CPU_DESKTOP) : SEL_CPU_DESKTOP;
        e->viz_spectrum = cpu == SEL_CPU_UNKNOWN || cpu >= SEL_CPU_68030;
    }
    if (cfg) {
        e->registry_count = cfg->registry_count;
        e->registry_get = cfg->registry_get;
        e->registry_hidden_text = cfg->registry_hidden_text;
        e->registry_last_reject = cfg->registry_last_reject;
        sel_source_set_plugins(cfg->registry_count, cfg->registry_get, host);
        e->lib = cfg->library;
        if (e->lib != NULL) {
            /* The Radios list is seeded by apps/selecta/main.c (every UI, skipped on scripted and --exec runs), not here: an engine
             * seed ran for tests and CLI too and took playlist id 1 from their fixtures (CTFIX8-D4F7). */
            sel_library_set_registry(e->lib, cfg->registry_count, cfg->registry_get);
        }
        e->write_gen_seen = sel_library_write_gen(e->lib); /* I1077c: commits made before the engine existed (open, migrate) are not changes */
        e->pin_gen_seen = sel_library_pin_gen(e->lib);
        e->touch_gen_seen = sel_library_touch_gen(e->lib);
    }
    {
        /* FAST_RAM is a uintptr_t: a 4 GB or 8 GB host would wrap to 0 in a plain uint32_t cast and get the
         * smallest queue. Saturate instead. */
        unsigned long long fast = cfg ? (unsigned long long)sel_tag_find(cfg->machine, SEL_MACHINE_FAST_RAM, 0) : 0;
        sel_queue_default_sizes(fast > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)fast, &queue_cap, &queue_text);
    }
    if (cfg && cfg->queue_capacity) {
        queue_cap = cfg->queue_capacity;
    }
    if (cfg && cfg->queue_text_bytes) {
        queue_text = cfg->queue_text_bytes;
    }
    e->pool_cap = queue_cap;
    e->pool_text = queue_text;
    if (cfg && (cfg->queue_capacity || cfg->queue_text_bytes)) {
        e->queue_fixed = 1;
    } else {
        sel_queue_default_sizes(0, &queue_cap, &queue_text); /* I1373-2: the play queue and what follows it start small and grow */
    }
    sel_prefs_init(&e->prefs);
    if (cfg) {
    }
    if (cfg && cfg->config_dir && strlen(cfg->config_dir) < sizeof e->config_dir) {
        strcpy(e->config_dir, cfg->config_dir);
        (void)sel_prefs_load(&e->prefs, e->config_dir);
        if (e->lib != NULL) {
            sel_library_set_sources_off(e->lib, e->prefs.value[SEL_PREF_LIBRARY_SOURCES_OFF]);
            sel_library_set_hide_duplicates(e->lib, e->prefs.value[SEL_PREF_LIBRARY_HIDE_DUPLICATES]);
            sel_library_scrape_set_enabled(e->lib, strcmp(e->prefs.value[SEL_PREF_LIBRARY_SCRAPE_ARTWORK], "on") == 0);
        sel_library_demozoo_set_enabled(e->lib, strcmp(e->prefs.value[SEL_PREF_ART_DEMOZOO], "on") == 0);
        }
        sel_devilbox_set_config_dir(e->config_dir);
        sel_library_rating_push(e->lib); /* ratings left over from a run without the server (I173, I173c) */
        sel_library_hash_kick(e->lib);   /* local md5 for the duplicate redirect of OPEN (I184a) */
        sel_library_scrape_kick(e->lib); /* albums still without a cover, once per start (I1003a) */
        sel_library_genre_kick(e->lib); /* songs scanned or cached before without a genre, once per start (I1392b) */
    }
    apply_stage_prefs(e, 1);
    apply_pi_tls_prefs(e);
    copy_str(e->state.output, SEL_OUTPUT_NAME_MAX, "null");
    e->audio_list = cfg != NULL ? (const char*)sel_tag_find(cfg->machine, SEL_MACHINE_AUDIO, 0) : NULL;
    e->has_fpu = sel_machine_has_fpu(cfg != NULL ? cfg->machine : NULL);
    e->cur = SEL_SLOT_NONE;
    e->audio_slot = SEL_SLOT_NONE;
    e->act = SEL_SLOT_NONE;
    /* I1325: each allocation names itself in g_create_why, so the shell can say which step ran out of memory. */
#define CREATE_STEP(name, ok) \
    do {                      \
        g_create_why = (name); \
        if (!(ok)) {          \
            sel_engine_destroy(e); \
            return NULL;      \
        }                     \
    } while (0)
    CREATE_STEP("command queue", sel_spsc_init_arena(&e->cmd_q, host, cmd_depth, SEL_CMD_ARENA_BYTES));
    CREATE_STEP("event queue", sel_spsc_init(&e->evt_q, host, evt_depth));
    CREATE_STEP("swap ring", sel_spsc_init(&e->swap_q, host, SEL_SWAP_RING_DEPTH));
    CREATE_STEP("return ring", sel_spsc_init(&e->ret_q, host, SEL_SWAP_RING_DEPTH));
    CREATE_STEP("play queue", sel_queue_init(&e->queue, host, queue_cap, queue_text));
    CREATE_STEP("queue view", sel_queue_init(&e->qview, host, e->pool_cap, e->pool_text));
    CREATE_STEP("history", sel_history_init(&e->history, host, queue_cap, queue_text));
    CREATE_STEP("order table", (e->order = host->mem_alloc(host, (size_t)queue_cap * sizeof *e->order, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("order seen", (e->order_seen = host->mem_alloc(host, queue_cap, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("playlist entries", (e->pl_entries = host->mem_alloc(host, (size_t)queue_cap * sizeof *e->pl_entries, SEL_MEM_FAST)) != NULL);
    e->pl_entries_cap = queue_cap;
    CREATE_STEP("playlist text", (e->pl_text = host->mem_alloc(host, (size_t)queue_text + 16u, SEL_MEM_FAST)) != NULL);
    e->pl_text_cap = (size_t)queue_text + 16u;
    CREATE_STEP("playlist file", (e->pl_file = host->mem_alloc(host, (size_t)queue_text + 16u, SEL_MEM_FAST)) != NULL);
    e->pl_file_cap = (size_t)queue_text + 16u;
    CREATE_STEP("result text", (e->res_text = host->mem_alloc(host, (size_t)e->pool_text + 16u, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("result meta", (e->res_meta = host->mem_alloc(host, (size_t)e->pool_text + 16u, SEL_MEM_FAST)) != NULL);
#if defined(SEL_LI_THREAD)
    CREATE_STEP("reader result text", (e->rd_res_text = host->mem_alloc(host, (size_t)e->pool_text + 16u, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("reader result meta", (e->rd_res_meta = host->mem_alloc(host, (size_t)e->pool_text + 16u, SEL_MEM_FAST)) != NULL);
#endif
    CREATE_STEP("home text", (e->rd_home_text = host->mem_alloc(host, SEL_VIEW_HOME_TEXT_MAX, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("queue meta", (e->qmeta = host->mem_alloc(host, (size_t)e->pool_text + 16u, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("queue meta offsets", (e->qmeta_off = host->mem_alloc(host, (size_t)e->pool_cap * sizeof *e->qmeta_off, SEL_MEM_FAST)) != NULL);
    CREATE_STEP("browser", sel_browse_init(&e->browse, host, cfg && cfg->browse_entries ? cfg->browse_entries : e->pool_cap,
                                           cfg && cfg->browse_text_bytes ? cfg->browse_text_bytes : e->pool_text));
    CREATE_STEP("view window", sel_view_init(&e->view, host, SEL_VIEW_WINDOW_MAX));
#undef CREATE_STEP
    if (cfg && cfg->library != NULL) {
        /* I1373: the search buckets (one 40-hit landing per searchable source, about 373 KB on the host) are not allocated here any more:
         * the first SOURCE_SEARCH allocates them (search_buckets_ensure in search_run), so a 16 MB Amiga starts without them. */
        sel_source_register_builtin();
    }
    e->browse.name_ok = browse_name_claimed; /* the folder browser lists folders and files a replayer claims (I218i) */
    e->browse.name_ctx = e;
    return e;
}

void sel_engine_mark_audio_thread(sel_engine* e) {
    SEL_THREAD_MARK_AUDIO(e);
}

void sel_engine_unmark_audio_thread(sel_engine* e) {
    SEL_THREAD_UNMARK_AUDIO(e);
}

/* I1019c: buckets still queued (never started) when the last engine was destroyed; process-wide because the engine is gone when it is read. */
static uint32_t g_quit_queue_dropped;
uint32_t sel_engine_quit_queue_dropped(void) {
    return g_quit_queue_dropped;
}

void sel_engine_destroy(sel_engine* e) {
    if (e) {
        SEL_THREAD_NOT_AUDIO(e);
        lib_read_end(&e->rd_pw); /* I1549b: a prewarm in flight would park a pipe after the clear */
        lib_read_end(&e->rd_save); /* I1540-HANG: a save in flight finishes its download (it ran on the writer before) */
        sel_live_prewarm_clear();
        uint32_t i;
        if (e->snap != NULL) {
            free(e->aux_pool);
            free(e->aux_off);
            sel_snap_free(e->snap);
            e->host->mem_free(e->host, e->snap);
            e->snap = NULL;
        }
        SEL_ATOMIC_INC_REL(&e->fetch_cancel); /* I1416b */
        SEL_ATOMIC_INC_REL(&e->cancel_gen); /* I285h: a live head wait (a silent yt-dlp pipe) polls cancel_gen, not open_cancel */
        SEL_ATOMIC_INC_REL(&e->open_cancel); /* I1415m: ends the read thread's in-flight song download; lib_read_end(&e->rd_play) below waits for it */
        video_stop(e); /* I285g-5 */
#if defined(SEL_LI_THREAD)
        while (__atomic_load_n(&e->vid_orphans, __ATOMIC_ACQUIRE) > 0) sched_yield(); /* I1540-HANG: orphaned lookups use pl_host */
#endif
        sel_viz_tap_free(&e->viz);
        if (__atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) != 0) { /* I787: end the in-flight sidebar read */
#if defined(SEL_LI_THREAD)
            (void)pthread_join(e->li_thread, NULL);
#endif
            free(e->li_rows);
        }
        if (__atomic_load_n(&e->pi_state, __ATOMIC_ACQUIRE) != 0) { /* I1530c: end the in-flight Find (at most 1 s) */
#if defined(SEL_LI_THREAD)
            (void)pthread_join(e->pi_thread, NULL);
#endif
        }
        if (__atomic_load_n(&e->sup_state, __ATOMIC_ACQUIRE) != 0) { /* I1223f: end the in-flight support download */
#if defined(SEL_LI_THREAD)
            (void)pthread_join(e->sup_thread, NULL);
#endif
        }
        if (__atomic_load_n(&e->br_state, __ATOMIC_ACQUIRE) != 0) { /* I948a: end the in-flight song_briefs read */
#if defined(SEL_LI_THREAD)
            (void)pthread_join(e->br_thread, NULL);
#endif
            free(e->br_keys);
            free(e->br_out);
        }
        for (i = 0; i < SEL_SLOT_COUNT; i++) { /* I906f2c: a closing slot queues its leveler gain, so it closes before the queue drains */
            close_slot(e, &e->slot[i]);
        }
        lib_read_end(&e->rd_wq); /* I906f: queued writes still run, their answers are dropped */
        wq_drain(e);
        while (e->wq_head != e->wq_tail) {
            wq_op_free(e, &e->wq[e->wq_head % SEL_WQ_N]);
            e->wq_head++;
        }
        lib_read_end(&e->rd_home); /* I829: the posted reads use the library */
        lib_read_end(&e->rd_search);
        lib_read_end(&e->rd_folders);
        lib_read_end(&e->rd_formats);
        lib_read_end(&e->rd_composers);
        lib_read_end(&e->rd_top);
        lib_read_end(&e->rd_stats);
        lib_read_end(&e->rd_coll);
        lib_read_end(&e->rd_panel);
        lib_read_end(&e->rd_radio);
        lib_read_end(&e->rd_flags);
        lib_read_end(&e->rd_play);
        for (i = 0; i < SEL_PLAY_META_N; i++) play_meta_free_module(e, &e->pm[i]);
        lib_read_end(&e->rd_vote);
        lib_read_end(&e->rd_star);
        lib_read_end(&e->rd_art);
        lib_read_end(&e->rd_txt);
        lib_read_end(&e->rd_fetch);
        lib_read_end(&e->rd_grp);
        free(e->grp_snap);
        free(e->skc_tab);
        free(e->fl_buf);
        free(e->fl_res);
        free(e->grp_job_pool);
        free(e->grp_job_name);
        free(e->grp_pool);
        free(e->grp_name);
        free(e->txt);
        e->txt = NULL;
        lib_read_end(&e->rd_total);
        composer_release(e->host, &e->rdc_blk);
        composer_release(e->host, &e->rdc_titles);
        if (e->rdc_ord != NULL) e->host->mem_free(e->host, e->rdc_ord);
        composer_release(e->host, &e->rd_fmt_blk);
        composer_release(e->host, &e->rd_comp_blk);
        composer_release(e->host, &e->rd_comp_page_blk);
        composer_release(e->host, &e->rd_top_blk);
        composer_release(e->host, &e->rd_party_blk);
        if (e->search_bucket) e->host->mem_free(e->host, e->search_bucket);
        if (e->rd_res_text) e->host->mem_free(e->host, e->rd_res_text);
        if (e->rd_res_meta) e->host->mem_free(e->host, e->rd_res_meta);
        if (e->rd_home_text) e->host->mem_free(e->host, e->rd_home_text);
        g_quit_queue_dropped = 0;
        for (i = 0; i < e->search_buckets; i++) {
            g_quit_queue_dropped += e->search_bucket[i].state == SEARCH_QUEUED ? 1u : 0u;
        }
        /* I1019c: sentinel, read after destroy by `selecta --stats` */
        e->search_buckets = 0; /* I1019a: no queued source may start after the cancel below */
#if defined(SEL_LI_THREAD)
        search_jobs_end(e);
#endif
        if (e->scan_running || e->sync_running || e->search_running) {
            sel_library_task_cancel(e->lib); /* the scan task uses this engine; end it first (I336) */
        }
        if (e->addf_buf != NULL) e->host->mem_free(e->host, e->addf_buf);
        free(e->songs_ranges);
        sel_spsc_free(&e->cmd_q, e->host);
        sel_spsc_free(&e->evt_q, e->host);
        sel_spsc_free(&e->swap_q, e->host);
        sel_spsc_free(&e->ret_q, e->host);
        sel_queue_free(&e->queue, e->host);
        sel_history_free(&e->history, e->host);
        composer_release(e->host, &e->composers);
        composer_release(e->host, &e->top_composers);
        composer_release(e->host, &e->top_parties);
        composer_release(e->host, &e->composer_page);
        composer_release(e->host, &e->coll_rows);
        composer_release(e->host, &e->coll_titles);
        if (e->coll_ord != NULL) e->host->mem_free(e->host, e->coll_ord);
        composer_release(e->host, &e->formats);
        if (e->order) {
            e->host->mem_free(e->host, e->order);
        }
        if (e->order_seen) {
            e->host->mem_free(e->host, e->order_seen);
        }
        if (e->pl_entries) {
            e->host->mem_free(e->host, e->pl_entries);
        }
        if (e->pl_text) {
            e->host->mem_free(e->host, e->pl_text);
        }
        if (e->pl_file) {
            e->host->mem_free(e->host, e->pl_file);
        }
        if (e->res_text) {
            e->host->mem_free(e->host, e->res_text);
        }
        if (e->res_meta) {
            e->host->mem_free(e->host, e->res_meta);
        }
        if (e->qmeta) {
            e->host->mem_free(e->host, e->qmeta);
        }
        if (e->qmeta_off) {
            e->host->mem_free(e->host, e->qmeta_off);
        }
        sel_queue_free(&e->qview, e->host);
        sel_dsp_chain_free(&e->dsp);
        sel_browse_free(&e->browse, e->host);
        sel_view_free(&e->view, e->host);
        sel_net_set_cancel(NULL, 0u); /* the pump registered &e->cancel_gen on this thread; it must not outlive e (every pump re-registers) */
        e->host->mem_free(e->host, e);
    }
}

int sel_engine_send(sel_engine* e, const sel_message* cmd) {
    SEL_THREAD_NOT_AUDIO(e);
    if (cmd->kind == SEL_MSG_CMD && (cmd->id == SEL_CMD_STOP || cmd->id == SEL_CMD_OPEN)) {
        SEL_ATOMIC_INC_REL(&e->cancel_gen); /* a pump blocked in a URL fetch gives up (I195a); counted before the push so the pump sees it */
    }
    return sel_spsc_push(&e->cmd_q, cmd);
}

/* Pump thread: copies the song and queue facts into the snapshot. */
/* Takes lyrics text for the open song (I193): synced when it carries LRC stamps, plain otherwise. */
static void lyrics_take(sel_engine* e, const char* text, size_t len, uint32_t source) {
    e->lyr_source = source;
    if (len > 0 && sel_lrc_parse(&e->lyr, text, len) > 0) {
        e->lyr_plain[0] = '\0';
        return;
    }
    if (len >= sizeof e->lyr_plain) len = sizeof e->lyr_plain - 1u;
    memcpy(e->lyr_plain, text, len);
    e->lyr_plain[len] = '\0';
}

/* Chooses the lyrics of a newly opened song on the pump thread: a .lrc next to it, else the tracker's song message,
 * else (library.lyrics_online) the DEViLBOX endpoint, asked on the library job thread. The answer is taken from the
 * handle by a later refresh. Local files are read here; the network never. */
static void lyrics_open(sel_engine* e, const sel_slot* sl, const sel_tag* meta) {
    char lrc_path[SEL_DEFERRED_PATH_MAX + 8u];
    FILE* f;
    const char* msg;

    e->lyr.count = 0;
    e->lyr_plain[0] = '\0';
    e->lyr_source = SEL_LYRIC_NONE;
    if (sl->path != NULL && sel_lrc_path(sl->path, lrc_path, sizeof lrc_path) && (f = fopen(lrc_path, "rb")) != NULL) {
        size_t n = fread(e->lyr_file, 1, sizeof e->lyr_file, f);

        fclose(f);
        if (n > 0) {
            lyrics_take(e, e->lyr_file, n, SEL_LYRIC_LRC);
            if (e->lib != NULL && strcmp(e->prefs.value[SEL_PREF_LIBRARY_LYRICS], "on") == 0) {
                e->lyr_fetches++; /* I193b: the job asks the endpoint and uploads this .lrc after a definite 404 */
                sel_library_lyrics_fetch(e->lib, sl->path, 1);
            }
            return;
        }
    }
    msg = (const char*)sel_tag_find(meta, SEL_META_MESSAGE, 0);
    if (msg != NULL && msg[0] != '\0') {
        lyrics_take(e, msg, strlen(msg), SEL_LYRIC_MESSAGE);
        return;
    }
    if (e->lib != NULL && sl->path != NULL && strcmp(e->prefs.value[SEL_PREF_LIBRARY_LYRICS], "on") == 0) {
        e->lyr_fetches++;
        sel_library_lyrics_fetch(e->lib, sl->path, 0);
    }
}

/* Takes a finished DEViLBOX answer for the open song, once per answer. */
/* I285o3 (design section 5): asks the playing song's source for its extras about once a second until they arrive or 30 s pass.
 * The youtube hook only opens a small spool file, so this runs on the pump. */
/* The extras of song key `key` through its source's hook (I285o3), on the pump; 1 when `out` is filled. */
static int song_extras_of(sel_engine* e, const char* key, sel_song_extras* out) {
    sel_sync_ctx sctx;
    sel_host shost;

    memset(&sctx, 0, sizeof sctx);
    sctx.scfg.host = &e->pl_host;
    sctx.scfg.lib = e->lib;
    sel_sync_host_bind(&shost, &e->pl_host, &sctx);
    memset(out, 0, sizeof *out);
    return sel_source_extras(&shost, key, out) == 1;
}

/* I285n2f: a saved file's chapters from its `chapters` sticker into chap_ex. 1 read (found or not), 0 when the library was busy. */
static int chapters_sticker(sel_engine* e) {
    static char v[SEL_EXTRAS_CHAPTERS_MAX * (SEL_EXTRAS_TITLE_MAX + 12u)];
    char key[SEL_DEFERRED_PATH_MAX + 8];
    const char *p, *site;
    uint32_t d0;
    int was, got;

    song_key(e->chap_for, key, sizeof key);
    if (e->lib == NULL || key[0] == '\0') return 1;
    d0 = sel_library_deferred();
    was = sel_library_nowait(1);
    site = sel_library_site("chapters_sticker_read");
    got = sel_library_sticker_get(e->lib, key, "chapters", v, sizeof v);
    sel_library_site(site);
    sel_library_nowait(was);
    if (sel_library_deferred() != d0) return 0;
    for (p = got ? v : ""; *p != '\0' && e->chap_ex.chapter_count < SEL_EXTRAS_CHAPTERS_MAX;) {
        const char* tab = strchr(p, '\t');
        const char* nl = strchr(p, '\n');
        size_t tn;

        if (nl == NULL) nl = p + strlen(p);
        if (tab != NULL && tab < nl) {
            e->chap_ex.chapters[e->chap_ex.chapter_count].start_ms = (uint32_t)strtoul(p, NULL, 10);
            tn = (size_t)(nl - tab - 1);
            if (tn >= SEL_EXTRAS_TITLE_MAX) tn = SEL_EXTRAS_TITLE_MAX - 1u;
            memcpy(e->chap_ex.chapters[e->chap_ex.chapter_count].title, tab + 1, tn);
            e->chap_ex.chapters[e->chap_ex.chapter_count].title[tn] = '\0';
            e->chap_ex.chapter_count++;
        }
        p = *nl != '\0' ? nl + 1 : nl;
    }
    return 1;
}

static void chapters_poll(sel_engine* e) {
    uint64_t now;
    uint32_t i;

    if (e->chap_next_ms == 0) {
        return;
    }
    now = e->host->clock_ms(e->host); /* search_now_ms needs SEL_LI_THREAD (not on Amiga) */
    if (now < e->chap_next_ms) {
        return;
    }
    e->chap_next_ms = now + 1000u < e->chap_until_ms ? now + 1000u : 0;
    if (!song_extras_of(e, e->chap_for, &e->chap_ex)) {
        if (sel_source_key_pipe_seek(e->chap_for)) return; /* a pipe source: its info JSON is still on the way */
        if (!chapters_sticker(e)) { /* busy library: ask again in a second */
            e->chap_next_ms = now + 1000u;
            return;
        }
    }
    e->chap_next_ms = 0;
    e->chap_count = e->chap_ex.chapter_count < SEL_CHAPTERS_MAX ? e->chap_ex.chapter_count : SEL_CHAPTERS_MAX;
    for (i = 0; i < e->chap_count; i++) {
        e->chap[i].start_ms = e->chap_ex.chapters[i].start_ms;
        e->chap[i].title = e->chap_ex.chapters[i].title;
    }
    if (e->chap_count > 0) {
        e->yt_chapters = e->chap_count;
    }
    if (e->lib != NULL && (e->chap_ex.title[0] != '\0' || e->chap_ex.artist[0] != '\0' || e->chap_ex.duration_ms > 0)) {
        /* a yt-dlp pipe carries no tags: the library row learns title, uploader and length from the extras (empty fields only) */
        char key[SEL_DEFERRED_PATH_MAX + 8];
        sel_wq_op* op;

        song_key(e->chap_for, key, sizeof key);
        if (key[0] != '\0' && (op = wq_new4(e, wq_meta_fill_run, wq_meta_fill_done, key, e->chap_ex.title, e->chap_ex.artist, "")) != NULL) {
            op->n1 = (int32_t)e->chap_ex.duration_ms;
            op->u2 = (uint32_t)origin_site_key(key); /* D4F7: a played YouTube link with no library row gets one, so every list shows its title */
            wq_submit(e);
        }
    }
    if (e->lib != NULL && e->chap_ex.cover_url[0] != '\0') {
        char key[SEL_DEFERRED_PATH_MAX + 8];
        sel_wq_op* op;

        song_key(e->chap_for, key, sizeof key);
        /* a YouTube cover comes from its id (art_scrape yt_thumb) */
        if (key[0] != '\0' && strncmp(key, "youtube:", 8) != 0 &&
            (op = wq_new4(e, wq_cover_url_run, wq_cover_url_done, key, e->chap_ex.cover_url, "", "")) != NULL) {
            wq_submit(e);
        }
    }
}

static void lyrics_poll(sel_engine* e, const sel_slot* sl) {
    unsigned seq = sel_library_lyrics_seq(e->lib);
    static sel_lyrics_result r;

    if (seq == e->lyr_seen) return;
    e->lyr_seen = seq;
    sel_library_lyrics_result(e->lib, &r);
    if (r.status == SEL_DVB_LYRICS_HIT && e->lyr_source == SEL_LYRIC_NONE && sl->path != NULL &&
        strcmp(r.path, sl->path) == 0) {
        lyrics_take(e, r.text, strlen(r.text), SEL_LYRIC_DEVILBOX);
    }
}


/* I605: the song length database (<config_dir>/songlengths.bin) answers when the player published no duration.
 * The key is read once per song, the lookup once per subsong; a missing file, an unreadable path or an unknown
 * key leaves the duration 0. */
static uint32_t songlen_db_ms(sel_engine* e, sel_slot* sl) {
    char path[sizeof e->config_dir + 32];
    uint32_t ms = 0;
    if (sl->dbl_sub == sl->subsong + 1u) return sl->dbl_ms;
    if (sl->dbl_state == 0u) sl->dbl_state = sl->path != NULL && sel_uade_key_file(sl->path, sl->dbl_key) ? 1u : 2u;
    sl->dbl_sub = sl->subsong + 1u;
    sl->dbl_ms = 0;
    if (sl->dbl_state != 1u || e->config_dir[0] == '\0') return 0;
    snprintf(path, sizeof path, "%s/%s", e->config_dir, SEL_SONGLEN_NAME);
    if (sel_songlen_lookup(path, sl->dbl_key, sl->subsong, &ms, NULL)) sl->dbl_ms = ms;
    return sl->dbl_ms;
}

static void refresh_snapshot(sel_engine* e) {
    const sel_slot* sl = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    sel_song_state* song = &e->state.song;
    e->state.view = &e->view.pub;
    e->state.mixed_path = e->mixed_path;
    (void)sel_viz_set_delay(&e->viz, (e->out_latency_ms * 50u + 500u) / 1000u); /* one block is 20 ms */
    {
        /* I1390b2: the TV screen's picture lags the sound by the video path latency less than audio, so its frames
         * are delayed by audio latency minus video latency (never below 0). */
        uint32_t video_ms = (uint32_t)strtoul(e->prefs.value[SEL_PREF_TV_VIDEO_LATENCY_MS], NULL, 10);
        uint32_t tv_ms = e->out_latency_ms > video_ms ? e->out_latency_ms - video_ms : 0u;
        if (e->tv_streaming) {
            tv_ms = 0u; /* I1390d: the stream stamps frames at its audio frontier; the TV plays both on one clock */
        }
        (void)sel_viz_set_tv_delay(&e->viz, (tv_ms * 50u + 500u) / 1000u);
    }
    if (sel_viz_acquire(&e->viz)) {
        sel_viz_analyse(&e->viz, (int)e->viz_spectrum);
    }
    sel_viz_analyse_tv(&e->viz, (int)e->viz_spectrum);
    e->state.viz = sel_viz_current(&e->viz);
    e->state.tv_viz = sel_viz_tv_current(&e->viz);
    if (__atomic_load_n(&e->pat_ack, __ATOMIC_ACQUIRE) == __atomic_load_n(&e->pat_req, __ATOMIC_ACQUIRE) &&
        e->pat_res.seq != e->pat_pub.seq) {
        e->pat_pub = e->pat_res;
    }
    if (__atomic_load_n(&e->pm_pending, __ATOMIC_ACQUIRE) != 0 &&
        __atomic_load_n(&e->pat_ack, __ATOMIC_ACQUIRE) == __atomic_load_n(&e->pat_req, __ATOMIC_ACQUIRE)) {
        e->pat_order = e->pm_order;
        e->pat_row_lo = e->pm_row_lo;
        e->pat_rows = e->pm_rows;
        __atomic_store_n(&e->pat_req, e->pm_num, __ATOMIC_RELEASE);
        __atomic_store_n(&e->pm_pending, 0, __ATOMIC_RELEASE);
    }
    e->state.pattern = &e->pat_pub;
    memset(song, 0, sizeof *song);
    if (sl == NULL || sl->rp_state == NULL) {
        e->panel_state = NULL;
        e->panel_stale = 0;
        e->panel_rows = 0;
        e->si_have = 0;
    } else if (sl->rp_state != e->panel_state || e->panel_stale) {
        /* I185: the catalogue rows of a newly opened song come from the library, on this (pump) thread only. */
        if (sl->rp_state != e->panel_state) { /* I1388: a same-song re-read keeps the shown rows until the new read lands */
            e->panel_clears++;
            e->panel_rows = 0;
            e->si_have = 0;
            e->panel[0] = '\0';
        }
        e->panel_state = sl->rp_state;
        e->panel_stale = 0;
        if (e->lib != NULL && sl->path != NULL) {
            sel_library_demozoo_kick(e->lib, sl->path); /* I1303c: queued on the job thread, never a wait here */
            e->rdp_next_state = sl->rp_state; /* I906d: a posted read, never a wait on this thread */
            snprintf(e->rdp_next_path, sizeof e->rdp_next_path, "%s", sl->path);
            {
                const sel_play_meta* pm = play_meta_find(e, sl->path);
                snprintf(e->rdp_next_file, sizeof e->rdp_next_file, "%s", pm != NULL ? pm->cached : "");
            }
            panel_post(e);
        }
    }
    e->state.stats = e->stats_open ? e->stats : NULL;
    e->state.composers = e->composers_open ? e->composers : NULL;
    e->state.composer_page = e->composers_open ? e->composer_page : NULL;
    e->state.formats = e->formats;
    e->state.top_composers = e->top_composers;
    e->state.top_parties = e->top_parties;
    e->state.collection = e->coll.serial != 0u ? &e->coll : NULL;
    e->state.panel = e->panel_rows > 0 ? e->panel : NULL;
    e->state.panel_rows = e->panel_rows;
    e->state.songinfo = e->si_have ? &e->si : NULL;
    e->state.panel_serial = e->panel_loads;
    e->state.library_serial = e->library_changes;
    e->state.search_serial = e->search_serial;
    if (e->lib != NULL && e->songs_counted_at != e->library_changes + 1u && lib_read_idle(&e->rd_total)) {
        e->rdt_at = e->library_changes + 1u; /* I936: posted; the old count stays until the read lands */
        lib_read_post(e, &e->rd_total, total_run);
    }
    if (sl == NULL || sl->rp_state == NULL) {
        e->lyr_for[0] = '\0';
        e->lyr.count = 0;
        e->lyr_source = SEL_LYRIC_NONE;
        e->lyr_plain[0] = '\0';
        e->chap_for[0] = '\0';
        e->chap_count = 0;
        e->chap_next_ms = 0;
    }
    song->chapter_index = -1;
    song->sysfile_state = e->sf_wait >= 0 ? e->sf[e->sf_wait].state : SEL_SYSF_ST_NONE;
    song->sysfile_label = e->sf_wait >= 0 ? e->sf[e->sf_wait].decl.label : NULL;
    song->sysfile_name = e->sf_wait >= 0 ? e->sf[e->sf_wait].name : NULL;
    if (sl != NULL && sl->rp_state != NULL) {
        song->queue_id = e->q_playing;
        song->subsong = sl->subsong;
        song->subsong_count = sl->rp_info.subsong_count;
        song->position_ms = (uint32_t)((uint64_t)sl->song_frames * 1000u / e->rate);
        song->seekable = sl->rp_seekable == NULL || sl->rp_seekable(sl->rp_state) || (sl->path != NULL && sel_source_key_pipe_seek(sl->path)) ? 1u : 0u;
        song->meta = sl->rp_metadata ? sl->rp_metadata(sl->rp_state) : NULL;
        song->sid_feed = sl->rp_viz_sid != NULL ? 1u : 0u;
        if (sl->stream != NULL && sel_live_title(sl->stream, e->icy_title, sizeof e->icy_title)) {
            /* I196a: an ICY stream's current StreamTitle shadows the decoder's title (first match wins). */
            e->icy_tags[0].tag = SEL_META_TITLE;
            e->icy_tags[0].value = (uintptr_t)e->icy_title;
            e->icy_tags[1].tag = song->meta != NULL ? SEL_TAG_MORE : SEL_TAG_END;
            e->icy_tags[1].value = (uintptr_t)song->meta;
            song->meta = e->icy_tags;
        }
        if (sl->path != NULL && strncmp(sl->path, e->chap_for, sizeof e->chap_for) == 0 && e->chap_next_ms == 0 &&
            (e->chap_ex.title[0] != '\0' || e->chap_ex.artist[0] != '\0')) {
            /* I285-finish-2: decoder tags first (first match wins); the source extras fill what the stream lacks */
            const sel_tag* m = song->meta;
            uint32_t n = 0;

            if (m == NULL || sel_tag_find(m, SEL_META_TITLE, 0) == 0) {
                e->ex_tags[n].tag = SEL_META_TITLE;
                e->ex_tags[n++].value = (uintptr_t)e->chap_ex.title;
            }
            if (m == NULL || sel_tag_find(m, SEL_META_AUTHOR, 0) == 0) {
                e->ex_tags[n].tag = SEL_META_AUTHOR;
                e->ex_tags[n++].value = (uintptr_t)e->chap_ex.artist;
            }
            if (n > 0) {
                e->ex_tags[n].tag = m != NULL ? SEL_TAG_MORE : SEL_TAG_END;
                e->ex_tags[n].value = (uintptr_t)m;
                song->meta = e->ex_tags;
            }
        }
        if (sl->path != NULL && sl->path[0] != '/') {
            /* I1522-YTNAME4: a catalogue key (dlna:, youtube:) whose stream carries no title tag shows the catalogue title, the name its
             * queue row shows (sel_engine_queue_name), not the last part of the key. Cached read, never waits (RULES 1a). */
            const char* dt = song->meta != NULL ? (const char*)sel_tag_find(song->meta, SEL_META_TITLE, 0) : NULL;

            if ((dt == NULL || dt[0] == '\0') && sel_engine_song_text(e, SEL_SONG_TEXT_TITLE, sl->path, e->cat_title, sizeof e->cat_title) == 1 &&
                e->cat_title[0] != '\0') {
                e->cat_tags[0].tag = SEL_META_TITLE;
                e->cat_tags[0].value = (uintptr_t)e->cat_title;
                e->cat_tags[1].tag = song->meta != NULL ? SEL_TAG_MORE : SEL_TAG_END;
                e->cat_tags[1].value = (uintptr_t)song->meta;
                song->meta = e->cat_tags;
            }
        }
        if (song->meta != NULL) {
            song->meta = sel_meta_utf8(song->meta, e->state_meta, SEL_META_UTF8_TAGS, e->state_text, sizeof e->state_text);
        }
        song->duration_ms = song_length_ms(e, &e->slot[e->cur]);
        if (song->duration_ms == 0 && sl->path != NULL && strncmp(sl->path, e->chap_for, sizeof e->chap_for) == 0) {
            song->duration_ms = e->chap_ex.duration_ms;
        }
        song->path = sl->path;
        if (sl->video == NULL) {
            video_take(e, &e->slot[e->cur]); /* sl is the const view of this slot */
        }
        song->video_url = sl->video;
        song->bank_missing = sl->bank_missing;
        if (sl->path != NULL && strncmp(sl->path, e->lyr_for, sizeof e->lyr_for) != 0) {
            snprintf(e->lyr_for, sizeof e->lyr_for, "%s", sl->path);
            lyrics_open(e, sl, song->meta);
        }
        if (sl->path != NULL && strncmp(sl->path, e->chap_for, sizeof e->chap_for) != 0) {
            snprintf(e->chap_for, sizeof e->chap_for, "%s", sl->path);
            e->chap_count = 0;
            memset(&e->chap_ex, 0, sizeof e->chap_ex); /* the last song's title must not shadow this one */
            /* pipe sources poll their extras for 30 s; any other song reads its `chapters` sticker once (I285n2f, a saved file) */
            e->chap_next_ms = e->host->clock_ms(e->host) | 1u;
            e->chap_until_ms = sel_source_key_pipe_seek(sl->path) ? e->chap_next_ms + 30000u : e->chap_next_ms;
        }
        chapters_poll(e);
        song->chapter_count = e->chap_count;
        song->chapters = e->chap_count > 0 ? e->chap : NULL;
        while (song->chapter_index + 1 < (int32_t)e->chap_count && e->chap[song->chapter_index + 1].start_ms <= song->position_ms) {
            song->chapter_index++; /* like lyric_line: the last chapter started at or before the position */
        }
        if (sl->pos_valid) {
            song->pattern_pos.order = sl->pos_order;
            song->pattern_pos.row = sl->pos_row;
            song->pattern_pos.pattern = sl->pos_pattern;
        }
    }
    if (sl != NULL && sl->rp_state != NULL && e->lib != NULL) lyrics_poll(e, sl);
    e->state.lyric_source = e->lyr_source;
    e->state.lyric_text = e->lyr_plain[0] != '\0' ? e->lyr_plain : NULL;
    e->state.lyric_lines = e->lyr.count;
    e->state.lyric_line = e->lyr.count > 0 ? sel_lrc_index_at(&e->lyr, song->position_ms) : -1;
    e->state.lyric_current = e->state.lyric_line >= 0 ? sel_lrc_text(&e->lyr, (uint32_t)e->state.lyric_line) : NULL;
    e->state.lyric_prev = e->state.lyric_line > 0 ? sel_lrc_text(&e->lyr, (uint32_t)e->state.lyric_line - 1u) : NULL;
    e->state.lyric_next = e->lyr.count > 0 ? sel_lrc_text(&e->lyr, (uint32_t)(e->state.lyric_line + 1)) : NULL;
    e->state.queue = e->queue.entries;
    e->state.queue_text = e->queue.text;
    e->state.queue_text_bytes = e->queue.text_used;
    e->state.queue_count = e->queue.count;
    e->state.queue_playing = e->q_playing;
    e->state.queue_version = e->queue.version;
    star_queue_publish(e);
    e->state.ctx_name = e->ctx_name;
    e->state.players_off = e->registry_hidden_text != NULL ? e->registry_hidden_text() : NULL;
}

/* While the output is handed over to a HW-kind replayer no output pulls sel_engine_render, so the pump runs it
 * by the wall clock (I219): swaps, song time, end policy and the queue advance as with an output. */
static void hw_render(sel_engine* e, uint32_t frames) {
    int16_t scratch[256u * 2u];
    while (frames > 0u) {
        uint32_t n = frames < 256u ? frames : 256u;
        sel_engine_render(e, scratch, n);
        frames -= n;
    }
}

static void hw_clock(sel_engine* e) {
    uint32_t now, ms, frames;
    if (e->hw_stepped) {
        return;
    }
    now = e->host->clock_ms(e->host); /* monotonic: local time is whole seconds on the host and jumps at midnight (I219d) */
    ms = now - e->hw_clock_ms;
    if (ms > 1000u) {
        ms = 1000u;
    }
    frames = (uint32_t)(((uint64_t)ms * e->rate) / 1000u);
    if (frames == 0u) {
        return;
    }
    e->hw_clock_ms = now;
    hw_render(e, frames);
}

void sel_engine_set_hw_stepped(sel_engine* e, int stepped) {
    e->hw_stepped = stepped != 0;
}

void sel_engine_hw_step(sel_engine* e, uint32_t frames) {
    if (e->handed_over) {
        hw_render(e, frames);
    }
}

static int sources_pending_live(const sel_engine* e) {
    (void)e; /* I961c: SOURCES reads the library mirror and is never sent short; the UI call stays */
    return 0;
}

int sel_engine_reads_pending(const sel_engine* e) {
    return e->wq_head != e->wq_tail || !lib_read_idle(&e->rd_home) || !lib_read_idle(&e->rd_search) || !lib_read_idle(&e->rd_folders) || !lib_read_idle(&e->rd_formats) || !lib_read_idle(&e->rd_composers) || !lib_read_idle(&e->rd_stats) || !lib_read_idle(&e->rd_coll) || !lib_read_idle(&e->rd_panel) || !lib_read_idle(&e->rd_play) || !lib_read_idle(&e->rd_radio) || !lib_read_idle(&e->rd_flags) || !lib_read_idle(&e->rd_vote) || !lib_read_idle(&e->rd_pw) || !lib_read_idle(&e->rd_save) || e->save_n > 0u || !lib_read_idle(&e->rd_star) || e->stars.want_n > 0u || !lib_read_idle(&e->rd_fetch) || e->vw_n > 0u || (e->deferred && (e->pm_wait || (e->op_active && e->op_phase == SEL_OPEN_STARTING))) || /* I1415: the Starting pump still owes the open */ (e->lib != NULL && e->cur != SEL_SLOT_NONE && e->slot[e->cur].rp_state != NULL && (e->slot[e->cur].rp_state != e->panel_state || e->panel_stale)) || !lib_read_idle(&e->rd_art) || !lib_read_idle(&e->rd_txt) || !lib_read_idle(&e->rd_grp) || (e->txt != NULL && e->txt->want_n > 0u) || !lib_read_idle(&e->rd_total) || e->art_want_n > 0u || e->rd_panel.again ||
           e->rd_coll.again || e->rd_stats.again || e->rd_post_stats || e->rd_formats.again || e->rd_composers.again ||
           e->rd_search.again || e->rd_view[0] != '\0';
}

uint32_t sel_engine_pump_reads(sel_engine* e, sel_event_sink sink, void* ctx, unsigned timeout_ms) {
    uint32_t n = sel_engine_pump(e, sink, ctx);
    unsigned waited = 0;

    /* B39-REGRESSION-8C4F: while the I787 sidebar read runs it holds the one library worker, so every other posted read queues behind
     * it: an unbounded wait froze the clockless turn on a 30 s read and the chip click that cancels it was never read.
     * KIND-PAGES-WAIT-8C4F: not waiting at all let scripted clicks run before the queued reads landed, so the sidebar-read part of the
     * wait is capped at 500 ms: fixture reads finish well inside it, a stuck read still yields the turn.
     * CHIP-CANCELS-STALE-FLAKE-8C4F: the 500 ms is per sidebar read, not per call. Per call, a stuck read cost every turn 500 ms
     * twice (two pumps a shell turn), so a scripted click at 350 ms was read at about 2.3 s and its own read raced the quit. */
    while (sel_engine_reads_pending(e) && waited < timeout_ms) {
        int li_busy = __atomic_load_n(&e->li_state, __ATOMIC_ACQUIRE) == 1;
        unsigned slept;
        if (li_busy && e->li_wait_ms >= 500u) break; /* only a still-running read ends the wait; once it lands, queued reads are waited on again */
        slept = sel_pal_sleep_ms(1u);
        waited += slept;
        if (li_busy) e->li_wait_ms += slept;
        n += sel_engine_pump(e, sink, ctx);
    }
    return n;
}

uint32_t sel_engine_pump(sel_engine* e, sel_event_sink sink, void* ctx) {
    sel_message m;
    uint32_t delivered = 0;
    SEL_THREAD_NOT_AUDIO(e);
    if (e->handed_over) {
        hw_clock(e);
    }
    sel_net_set_cancel(&e->cancel_gen, SEL_ATOMIC_LOAD_ACQ(&e->cancel_served)); /* this thread's net waits end when send counts a newer STOP or OPEN (I195a) */
    while (sel_spsc_pop(&e->cmd_q, &m)) {
        if (m.kind == SEL_MSG_CMD && (m.id == SEL_CMD_STOP || m.id == SEL_CMD_OPEN)) {
            SEL_ATOMIC_INC_REL(&e->cancel_served); /* this canceller is being served: its own fetch starts at this generation and runs */
            {
                /* I285g-5: STOP and the next OPEN of another song kill the running video lookup at once; an OPEN of the song the lookup
                 * is for keeps it (video_start moves it to the new slot), else the re-open killed it and the song never got its video. */
                char vkey[SEL_DEFERRED_PATH_MAX];
                const char* okey = m.id == SEL_CMD_OPEN && m.argc >= 1 && m.args[0].type == SEL_ARG_STR && m.args[0].v.s != NULL
                                       ? stream_key_of_url(m.args[0].v.s, vkey, sizeof vkey)
                                       : NULL;
                if (!video_live_for(e, okey)) video_stop(e);
            }
            sel_net_set_cancel(&e->cancel_gen, SEL_ATOMIC_LOAD_ACQ(&e->cancel_served));
            if (sel_spsc_count(&e->cmd_q) > 0 && SEL_ATOMIC_LOAD_ACQ(&e->cancel_gen) == SEL_ATOMIC_LOAD_ACQ(&e->cancel_served)) {
                e->net_cancel_lost++; /* a canceller is queued behind this one yet no cancel is pending */
            }
        }
        if (m.kind == SEL_MSG_CMD && m.id < SEL_CMD_COUNT) {
            dispatch(e, &m);
        }
    }
    lib_reads_flush(e);
    scan_collect(e);
    sync_collect(e);
    search_collect(e);
    lib_reads_collect(e);
    lib_gen_poll(e);
    sf_poll(e);
    lib_models_follow(e);
    timer_pump(e);
    reclaim_slots(e);
    if (e->deferred) {
        begin_song(e, e->deferred, e->deferred_path, e->deferred_subsong, e->deferred_seek);
    }
    if (e->nx_slot != SEL_SLOT_NONE && e->audio_slot == e->nx_slot) {
        commit_next(e);
    } else {
        prepare_next(e);
    }
    prefetch_sync(e);
    if (e->lib != NULL && (e->pf_id != 0 || e->sm_key != 0)) {
        sel_library_prefetch_poll(e->lib); /* builds without threads run the parked request here, after playback started */
    }
    if (e->lib != NULL && e->cur == SEL_SLOT_NONE) {
        (void)sel_library_hash_poll(e->lib); /* builds without threads hash one file per idle tick (I184a) */
        (void)sel_library_scrape_poll(e->lib); /* builds without threads look up one album per idle tick (I1003a) */
    }
    if (e->cur != SEL_SLOT_NONE) {
        sel_slot* sl = &e->slot[e->cur];
        int advanced = 0;
        if (sl->ended && !sl->reported && e->nx_slot == SEL_SLOT_NONE) {
            sel_message ev;
            uint32_t reason = sl->pol.reason != SEL_END_NONE ? sl->pol.reason : (uint32_t)SEL_END_END;
            uint32_t next;
            sl->reported = 1;
            int again = e->repeat == 1u && reason == SEL_END_END && e->q_playing != 0;
            /* REPEAT one: the song restarts without ending; the finished round counts as a play. It is closed BEFORE
             * queue_start, which opens the next round's history: closing after it wiped hist_key, so RATE and LIKE
             * answered no_song for the whole repeated song. */
            if (again) hist_end(e, 0);
            if (again && queue_start(e, sel_queue_index_of(&e->queue, e->q_playing))) {
                advanced = 1;
            } else {
                next = queue_next_index(e);
                evt_init(&ev, SEL_EVT_SONG_ENDED);
                evt_str(&ev, k_end_reason_names[reason]);
                emit(e, &ev);
                hist_end(e, 0);
                if (strcmp(e->state.options[SEL_OPT_STOP_AFTER_CURRENT], "on") == 0) {
                    /* One-shot: stop here, the next PLAY or NEXT continues with the following entry. */
                    set_option(e, SEL_OPT_STOP_AFTER_CURRENT, "off");
                    e->q_hint = next < e->queue.count ? next : 0;
                    e->q_playing = 0;
                    e->song_over = 1;
                    set_play(e, SEL_STOPPED);
                } else if (next < e->queue.count && queue_start(e, next)) {
                    advanced = 1;
                } else {
                    queue_finish(e);
                }
            }
        }
        if (!advanced && sl->rp_state != NULL && sl->song_frames / e->rate != sl->pos_emitted) {
            emit_position(e, sl);
        }
        if (!advanced && sl->rp_state != NULL && e->state.play == SEL_PLAYING) {
            scrobble_check(e, sl);
        }
    }
    refresh_snapshot(e);
    vote_store(e);
    view_sync(e);
    while (sel_spsc_pop(&e->evt_q, &m)) {
        if (sink) {
            sink(ctx, &m);
        }
        delivered++;
    }
    e->result_used = 0; /* every RESULT line was delivered */
    e->result_overflow = 0;
    sel_spsc_release(&e->cmd_q); /* the popped commands' strings (events may point at them) are done with (I1082b) */
    if (e->snap != NULL) {
        sel_snap_aux aux;
        publish_aux(e, &aux);
        (void)sel_snap_publish(e->snap, &e->state, &aux); /* I1082d: the deep copy the UI thread reads */
    }
    return delivered;
}

/* I1082e: the answers of the class D accessors that read engine memory (stats, sync progress, cursor key, row paths) are computed
 * here, on the engine thread, and travel inside the snapshot. */
#define AUX_PATH_MAX 4096u
static void aux_str(char* dst, size_t cap, uint8_t* has, const char* src) {
    *has = src != NULL;
    snprintf(dst, cap, "%s", src != NULL ? src : "");
}

static int aux_put(sel_engine* e, uint32_t i, uint32_t* used, const char* s, size_t len) {
    if (*used + len + 1u > e->aux_pool_cap) {
        uint32_t cap = e->aux_pool_cap == 0u ? 4096u : e->aux_pool_cap * 2u;
        char* n;
        while (cap < *used + len + 1u) cap *= 2u;
        n = (char*)realloc(e->aux_pool, cap);
        if (n == NULL) return 0;
        e->aux_pool = n;
        e->aux_pool_cap = cap;
    }
    memcpy(e->aux_pool + *used, s, len + 1u);
    e->aux_off[i] = *used;
    *used += (uint32_t)len + 1u;
    return 1;
}

static void publish_aux(sel_engine* e, sel_snap_aux* a) {
    uint32_t n = e->view.pub.row_n, i, used = 0;
    const char* ck;
    char path[AUX_PATH_MAX];
    unsigned k;

    memset(a, 0, sizeof *a);
    stats_get_live(e, &a->stats);
    aux_str(a->s_replayer, sizeof a->s_replayer, &a->has_replayer, a->stats.replayer);
    aux_str(a->s_dup, sizeof a->s_dup, &a->has_dup, a->stats.dup_played);
    aux_str(a->s_member, sizeof a->s_member, &a->has_member, a->stats.archive_member);
    aux_str(a->s_loud, sizeof a->s_loud, &a->has_loud, a->stats.loudness_source);
    for (k = 0; k < SEL_STATS_SEARCH_SRC; k++) {
        aux_str(a->s_src[k], sizeof a->s_src[k], &a->has_src[k], a->stats.search_src_id[k]);
    }
    sync_progress_live(e, &a->sync);
    open_progress_live(e, &a->open);
    a->sources_pending = sources_pending_live(e);
    if (e->aux_off_cap < n + 1u) {
        uint32_t* o = (uint32_t*)realloc(e->aux_off, (size_t)(n + 1u) * sizeof *o);
        if (o == NULL) return;
        e->aux_off = o;
        e->aux_off_cap = n + 1u;
    }
    for (i = 0; i < n; i++) {
        e->aux_off[i] = SEL_SNAP_NO_PATH;
        path[0] = '\0';
        if (view_row_path_live(e, i, path, sizeof path) && !aux_put(e, i, &used, path, strlen(path))) return;
    }
    e->aux_off[n] = SEL_SNAP_NO_PATH;
    ck = view_cursor_key_live(e);
    if (ck != NULL && !aux_put(e, n, &used, ck, strlen(ck))) return;
    a->path_rows = n;
    a->path_off = e->aux_off;
    a->path_pool = e->aux_pool;
    a->path_bytes = used;
}

void sel_engine_sync_progress(const sel_engine* e, sel_sync_progress* out) {
    if (e->snap != NULL && e->snap_mode == 1u) {
        *out = sel_snap_aux_get(e->snap)->sync;
        return;
    }
    sync_progress_live(e, out);
}

void sel_engine_open_progress(const sel_engine* e, sel_open_progress* out) {
    if (e->snap != NULL && e->snap_mode == 1u) {
        *out = sel_snap_aux_get(e->snap)->open;
        return;
    }
    open_progress_live(e, out);
}

void sel_engine_stats_get(const sel_engine* e, sel_engine_stats* out) {
    if (e->snap != NULL && e->snap_mode == 1u) {
        *out = sel_snap_aux_get(e->snap)->stats;
        return;
    }
    stats_get_live(e, out);
}

int sel_engine_sources_pending(const sel_engine* e) {
    return e->snap != NULL && e->snap_mode == 1u ? sel_snap_aux_get(e->snap)->sources_pending : sources_pending_live(e);
}

const char* sel_engine_view_cursor_key(sel_engine* e) {
    if (e->snap != NULL && e->snap_mode == 1u) {
        const sel_snap_aux* a = sel_snap_aux_get(e->snap);
        return a->path_off != NULL && a->path_off[a->path_rows] != SEL_SNAP_NO_PATH ? a->path_pool + a->path_off[a->path_rows] : NULL;
    }
    return view_cursor_key_live(e);
}

int sel_engine_view_row_path(sel_engine* e, uint32_t row, char* out, size_t cap) {
    if (e->snap != NULL && e->snap_mode == 1u) {
        const sel_snap_aux* a = sel_snap_aux_get(e->snap);
        const char* p;
        if (row >= a->path_rows || cap == 0u || a->path_off[row] == SEL_SNAP_NO_PATH) return 0;
        p = a->path_pool + a->path_off[row];
        if (strlen(p) >= cap) return 0;
        memcpy(out, p, strlen(p) + 1u);
        return 1;
    }
    return view_row_path_live(e, row, out, cap);
}

const sel_state* sel_engine_state(const sel_engine* e) {
    return e->snap != NULL && e->snap_mode == 1u ? sel_snap_state(e->snap) : &e->state;
}

int sel_engine_publish_enable(sel_engine* e, unsigned mode) {
    if (mode == 0u || e->snap != NULL) {
        return mode == 0u && e->snap == NULL;
    }
    e->snap = (sel_snap*)e->host->mem_alloc(e->host, sizeof *e->snap, SEL_MEM_FAST);
    if (e->snap == NULL || !sel_snap_init(e->snap, e->host)) {
        e->snap = NULL;
        return 0;
    }
    e->snap_mode = mode;
    return 1;
}

int sel_engine_ui_acquire(sel_engine* e) {
    return e->snap != NULL && e->snap_mode == 1u ? sel_snap_acquire(e->snap) : 0;
}

void sel_engine_publish_stats(const sel_engine* e, uint32_t* publishes, uint32_t* bytes_max, uint32_t* us_max) {
    *publishes = e->snap != NULL ? SEL_ATOMIC_LOAD_ACQ(&e->snap->publishes) : 0u;
    *bytes_max = e->snap != NULL ? SEL_ATOMIC_LOAD_ACQ(&e->snap->bytes_max) : 0u;
    *us_max = e->snap != NULL ? SEL_ATOMIC_LOAD_ACQ(&e->snap->us_max) : 0u;
}

const sel_host* sel_engine_plugin_host(const sel_engine* e) {
    return &e->pl_host;
}

void sel_ui_wait_note(const char* what) {
#if defined(SEL_LIBRARY_UI_GUARD)
    sel_library_ui_wait_check(what, 0xFFFFFFFFu);
#else
    (void)what;
#endif
}

void sel_engine_set_mix(sel_engine* e, uint32_t rate, uint32_t resampler) {
    if (rate) {
        e->rate = rate;
    }
    e->resampler = resampler;
    sel_dsp_chain_set_rate(&e->dsp, e->host, e->rate);
    {
        sel_mix_stage old = e->stage;
        sel_mix_stage_init(&e->stage, e->rate);
        e->stage.paula_output = old.paula_output;
        e->stage.led_frames = old.led_frames;
        e->stage.width_frames = old.width_frames;
        sel_mix_stage_set_width(&e->stage, old.width);
        sel_mix_stage_set_led(&e->stage, old.led_on);
    }
}

void sel_engine_set_stage(sel_engine* e, uint32_t led_on, uint32_t width_percent) {
    sel_mix_stage_set_led(&e->stage, led_on);
#if defined(__amigaos__) || defined(AMIGA)
    (void)width_percent; /* I1504a: width stays at SEL_WIDTH_FULL, the stage skips mid/side */
#else
    sel_mix_stage_set_width(&e->stage, width_percent);
#endif
}

void sel_engine_set_paula_output(sel_engine* e, uint32_t on) {
    e->stage.paula_output = on != 0u;
}

void sel_engine_set_voice_sink(sel_engine* e, const sel_voices* sink) {
    e->voice_sink = sink;
}

/* Routing table (plan M2 phase 3, I121): a VOICE-kind replayer (voice_count > 0) whose voices fit the output's
 * backend (voice_max, 0 = no limit) plays through it; every other replayer, RENDER kind included, goes through the mixer. */
uint32_t sel_engine_voice_route(uint32_t voice_count, int has_sink, uint32_t voice_max) {
    return sel_engine_route(voice_count > 0u ? SEL_RP_KIND_VOICE : SEL_RP_KIND_RENDER, voice_count, has_sink, voice_max);
}

/* One row per replayer kind (I219): HW kind always takes the hardware over, whatever the output. */
uint32_t sel_engine_route(uint32_t kind, uint32_t voice_count, int has_sink, uint32_t voice_max) {
    static const struct {
        uint32_t kind;
        uint32_t route; /* the route when the voices fit the sink */
    } k_routes[] = {
        {SEL_RP_KIND_VOICE, SEL_ROUTE_DIRECT},
        {SEL_RP_KIND_RENDER, SEL_ROUTE_MIXER},
        {SEL_RP_KIND_HW, SEL_ROUTE_HANDOVER},
    };
    uint32_t i;
    for (i = 0; i < sizeof k_routes / sizeof k_routes[0]; i++) {
        if (k_routes[i].kind != kind) {
            continue;
        }
        if (k_routes[i].route == SEL_ROUTE_DIRECT &&
            (!has_sink || voice_count == 0u || (voice_max != 0u && voice_count > voice_max))) {
            return SEL_ROUTE_MIXER;
        }
        return k_routes[i].route;
    }
    return SEL_ROUTE_MIXER;
}

void sel_engine_set_output_switch(sel_engine* e, sel_engine_output_switch_fn fn, void* ctx) {
    e->out_switch = fn;
    e->out_switch_ctx = ctx;
}

void sel_engine_set_handover(sel_engine* e, sel_engine_handover_fn fn, void* ctx) {
    e->handover = fn;
    e->handover_ctx = ctx;
}

void sel_engine_set_flush(sel_engine* e, sel_engine_flush_fn fn, void* ctx) {
    e->flush = fn;
    e->flush_ctx = ctx;
}

uint32_t sel_engine_handed_over(const sel_engine* e) {
    return e->handed_over;
}

uint32_t sel_engine_routed_direct(const sel_engine* e) {
    return e->route_direct;
}

void sel_engine_output_opened(sel_engine* e, void* out) {
    sel_out_latency_query_fn query =
        e->out_hooks != NULL ? (sel_out_latency_query_fn)sel_tag_find(e->out_hooks, SEL_OUT_LATENCY_QUERY, 0) : NULL;
    e->out_latency_ms = query != NULL && out != NULL ? query(out) : 0u;
}

int sel_engine_tv_frame(sel_engine* e, const void* bgra, uint32_t w, uint32_t h, uint32_t stride) {
    int took = bgra != NULL && e->out_video_frame != NULL ? e->out_video_frame(bgra, w, h, stride) : 0;
    e->tv_streaming = took ? 1u : 0u;
    return took;
}

int sel_engine_tv_stream_url(sel_engine* e, char* out, size_t cap) {
    if (cap > 0u) {
        out[0] = '\0';
    }
    return e->out_stream_url != NULL && cap > 0u ? e->out_stream_url(out, cap) : 0;
}

void sel_engine_set_output(sel_engine* e, const sel_tag* out_hooks) {
    e->out_hooks = out_hooks;
    e->out_video_frame = (sel_out_video_frame_fn)sel_tag_find(out_hooks, SEL_OUT_VIDEO_FRAME, 0);
    e->out_stream_url = (sel_out_stream_url_fn)sel_tag_find(out_hooks, SEL_OUT_STREAM_URL, 0);
    e->tv_streaming = 0u;
    e->mixed_path = sel_tag_find(out_hooks, SEL_OUT_VOICES, 0) == 0;
    e->voice_max = (uint32_t)sel_tag_find(out_hooks, SEL_OUT_VOICE_MAX, 0);
    if (sel_tag_find(out_hooks, SEL_OUT_PAULA_HW, 0) != 0) {
        sel_engine_set_paula_output(e, 1);
    }
    if (sel_tag_find(out_hooks, SEL_OUT_HEADPHONES, 0) != 0 && e->mixed_path &&
        strcmp(e->prefs.value[SEL_PREF_DSP_CROSSFEED], "off") != 0) {
        sel_message m;
        memset(&m, 0, sizeof m);
        m.kind = SEL_MSG_CMD;
        m.id = SEL_CMD_DSP;
        m.argc = 2;
        m.args[0].type = SEL_ARG_STR;
        m.args[0].v.s = "crossfeed";
        m.args[1].type = SEL_ARG_STR;
        m.args[1].v.s = "on";
        cmd_DSP(e, &m);
    }
}

static void stats_get_live(const sel_engine* e, sel_engine_stats* out) {
    const sel_slot* sl = e->audio_slot < SEL_SLOT_COUNT ? &e->slot[e->audio_slot] : NULL;
    out->ticks = sl ? sl->ticks : 0;
    out->voice_ops = sl ? sl->mixer.voice_ops : 0;
    out->mixed_frames = sl ? sl->mixer.mixed_frames : 0;
    out->replayer = sl ? sl->rp_name : NULL;
    out->render_kind = sl ? (sl->rp_render != NULL) : 0;
    out->replayer_render_calls = sl ? sl->rp_render_calls : 0;
    out->rp_mute_calls = sl ? sl->rp_mute_calls : 0;
    out->rp_cfg_applied = sl && sl->rp_cfg_applied != NULL && sl->rp_state != NULL ? sl->rp_cfg_applied(sl->rp_state) : 0;
    out->rendered_frames = sl ? sl->rendered_frames : 0;
    out->out_latency_ms = e->out_latency_ms;
    out->viz_delay_blocks = sel_viz_delay(&e->viz);
    out->tv_delay_blocks = sel_viz_tv_delay(&e->viz);
    out->seek_path = e->seek_path;
    out->seek_skipped_frames = e->seek_skipped;
    out->songs_opened = e->songs_opened;
    out->hw_handovers = e->hw_handovers;
    out->hw_starts = e->hw_starts;
    out->sysfile_missing_reports = e->sf_missing_reports;
    out->sysfile_fetches = e->sf_fetches;
    out->sysfile_installed = e->sf_installed;
    out->sysfile_reopens = e->sf_reopens;
    out->sysfile_state = e->sf_wait >= 0 ? e->sf[e->sf_wait].state : SEL_SYSF_ST_NONE;
    out->dup_redirects = e->dup_redirects;
    out->dup_played = e->dup_played;
    out->archive_unpacks = e->archive_unpacks;
    out->source_searches = e->source_searches;
    out->lib_reads_applied = e->lib_reads_applied;
    out->lib_writes_done = e->wq_writes;
    out->source_pins = e->source_pins;
    out->pin_rows = e->lib != NULL ? sel_library_pin_rows(e->lib) : 0;
    out->search_worker_runs = e->search_worker_runs;
    out->search_peak = e->search_peak;
    out->search_wall_ms = e->search_wall_ms;
    out->search_catalogue_groups = e->search_catalogue_groups;
    out->search_cache_hits = e->search_cache_hits;
    out->search_src_n = 0;
    {
        uint32_t b;

        for (b = 0; b < e->search_buckets && out->search_src_n < SEL_STATS_SEARCH_SRC; b++) {
            if (e->search_bucket[b].state == SEARCH_DONE || e->search_bucket[b].state == SEARCH_FAILED) {
                out->search_src_id[out->search_src_n] = e->search_bucket[b].id;
                out->search_src_at_ms[out->search_src_n] = e->search_bucket[b].at_ms;
                out->search_src_hits[out->search_src_n] = e->search_bucket[b].n;
                out->search_src_ms[out->search_src_n++] = e->search_bucket[b].ms;
            }
        }
    }
    out->archive_member = e->archive_member;
    if (e->lib != NULL) {
        sel_hash_stats hs;

        sel_library_hash_stats(e->lib, &hs);
        out->hash_files = hs.files;
        out->hash_chunks = hs.chunks;
        out->hash_tick_max = hs.tick_max;
    } else {
        out->hash_files = out->hash_chunks = out->hash_tick_max = 0;
    }
    out->history_writes = e->history_writes;
    out->meta_fills = e->meta_fills;
    out->scrobble_due = e->scrobble_due;
    out->sample_plays = e->sample_plays;
    out->sample_frames = e->sample_frames;
    out->skip_excluded = e->skip_excluded;
    out->analyse_jobs = e->analyse_jobs;
    out->analyse_speed = e->analyse_speed;
    out->analyse_gated = e->analyse_gated;
    out->analyse_lufs_cdb = e->analyse_lufs_cdb;
    out->analyse_gain_cdb = e->analyse_gain_cdb;
    out->analyse_peak_cdb = e->analyse_peak_cdb;
    out->cue_sets = e->cue_sets;
    out->cue_gotos = e->cue_gotos;
    out->sticker_ops = e->sticker_ops;
    out->folder_ops = e->folder_ops;
    out->import_runs = e->import_runs;
    out->expand_runs = e->expand_runs;
    out->expand_id = e->expand_id;
    out->import_added = e->import_added;
    out->addf_runs = e->addf_runs;
    out->lib_publishes = e->gen_publishes;
    out->lib_models_followed = e->models_followed;
    out->addf_added = e->addf_added;
    out->stream_adds = e->stream_adds;
    out->pl_fail_runs = e->pl_fail_runs;
    out->pl_fail_reason = e->pl_fail_reason;
    out->songs_runs = e->songs_runs;
    out->songs_done = e->songs_done;
    out->songs_stale = e->songs_stale;
    out->context_plays = e->context_plays;
    out->songs_collection_opens = e->songs_collection_opens;
    out->songs_hits_opens = e->songs_hits_opens;
    out->context_random_starts = e->context_random_starts;
    out->context_rows = e->context_rows;
    out->songs_skipped = e->songs_skipped;
    out->import_missing = e->import_missing;
    out->links_parsed = e->links_parsed;
    out->links_made = e->links_made;
    out->sources_listed = e->sources_listed;
    out->sources_rows = e->sources_rows;
    out->library_items_calls = SEL_COUNT_GET(&e->library_items_calls);
    out->lib_touch_calls = e->lib_touch_calls;
    out->collection_opens = e->collection_opens;
    out->collection_queries = e->collection_queries;
    out->collection_orders = SEL_COUNT_GET(&e->collection_orders); /* I1082f: bumped by the library read thread */
    out->collection_views = e->collection_views;
    out->drill_rows = e->drill_rows;
    out->evt_dropped = e->evt_dropped;
    out->radio_appends = e->radio_appends;
    out->net_cancels = e->net_cancels;
    out->net_cancel_lost = e->net_cancel_lost;
    out->rating_pushes = sel_devilbox_pushes();
    out->rating_batches = sel_devilbox_batches();
    out->vote_posts = sel_devilbox_vote_posts();
    out->rating_pending = sel_library_rating_pending_count(e->lib); /* I958: a load of the writer's counter; stats are read every frame and never ask the library */
    out->lib_deferred = sel_library_deferred();
    out->radio_min_ahead = e->radio_min_ahead;
    out->home_rows = e->home_rows;
    out->home_item_shelves = e->home_item_shelves;
    out->folder_view_rows = e->folder_view_rows;
    out->hidden_read_drops = e->hidden_read_drops;
    out->lists_syncs = e->lists_syncs;
    out->panel_loads = e->panel_loads;
    out->panel_clears = e->panel_clears;
    out->panel_reads = e->panel_reads;
    out->play_meta_reads = e->play_meta_reads;
    out->open_fetch_ms_max = e->open_fetch_ms_max;
    out->open_rp_ms_max = e->open_rp_ms_max;
    out->open_prepare_ms_max = e->open_prepare_ms_max;
    out->open_fetch_reads = e->open_fetch_reads;
    out->open_unpack_reads = e->open_unpack_reads;
    out->vote_reads = e->vote_reads;
    out->art_reads = e->art_reads;
    out->total_reads = e->total_reads;
    out->text_reads = e->txt_reads;
    out->playlist_reloads = e->pk_reloads;
    out->group_reads = e->grp_reads;
    out->stats_queries = e->stats_queries;
    out->lyric_fetches = e->lyr_fetches;
    out->yt_chapters = e->yt_chapters;
    out->library_searches = e->searches;
    out->library_fts_queries = e->fts_queries;
    out->result_count = e->res_count;
    out->rp_config_applied = e->rp_config_applied;
    out->undo_depth = e->history.undo_count;
    out->redo_depth = e->history.redo_count;
    out->dsp_blocks = e->dsp.blocks;
    out->led_on = e->stage.led_on;
    out->led_frames = e->stage.led_frames;
    out->led_cutoff_hz = SEL_LED_CUTOFF_HZ;
    out->width_percent = e->stage.width;
    out->width_frames = e->stage.width_frames;
    out->width_mono = e->stage.width == 0u;
    {
        const sel_slot* ls = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
        out->loudness_source = ls != NULL && ls->loud_source != NULL ? ls->loud_source : "none";
        out->loudness_gain_q16 = ls != NULL && ls->loud_gain_q16 != 0u ? ls->loud_gain_q16 : (uint32_t)SEL_GAIN_UNITY;
    }
    out->limiter_hits = e->loud.hits;
    out->loudness_frames = e->loud.frames;
    out->leveler_frames = e->lev_frames;
    out->leveler_writes = e->lev_writes;
    out->xfade_frames = e->xfade_frames;
    out->slots_mixed = e->slots_mixed;
    out->mixed_path = e->mixed_path;
    out->mutes = e->mutes;
    out->fades = e->fades;
    out->crossfeed_on = (uint32_t)sel_dsp_chain_is_on(&e->dsp, "crossfeed");
    out->sleep_armed = e->timer.sleep_left_ms != 0u;
}

/* Closes one 20 ms block: reads and clears the mixer's per-voice taps, steps the
 * VU levels, copies the scopes oldest first and publishes the frame. */
static void viz_close(sel_engine* e, sel_slot* sl) {
    sel_viz_frame* f = sel_viz_begin(&e->viz, e->rate);
    sel_mixer* m = (sl != NULL && sl->rp_render == NULL) ? &sl->mixer : NULL;
    uint32_t count = m ? m->voice_count : 0;
    uint32_t hw_count = 0;
    uint32_t k;
    if (count > SEL_VIZ_MAX_VOICES) count = SEL_VIZ_MAX_VOICES;
    /* I1390b2: the pattern position travels with the frame so a delayed reader shows the row it hears; always
     * written, the triple buffer reuses frames. */
    f->pos_valid = (sl != NULL && sl->pos_valid) ? 1u : 0u;
    f->pos_order = f->pos_valid ? sl->pos_order : 0u;
    f->pos_row = f->pos_valid ? sl->pos_row : 0u;
    f->pos_pattern = f->pos_valid ? sl->pos_pattern : 0u;
    if (count == 0u && sl != NULL && sl->hw && sl->rp_viz_voices != NULL && e->state.play == SEL_PLAYING) {
        /* HW kind: no mixer to tap; the replayer reports its own wave into the scope rows (I434g). */
        hw_count = sl->rp_viz_voices(sl->rp_state, &f->scope[0][0], SEL_VIZ_SCOPE_FRAMES, 3u);
        if (hw_count > 3u) hw_count = 3u;
        count = hw_count;
    }
    if (m == NULL && count == 0u && sl != NULL && sl->rp_viz_notes != NULL && e->state.play == SEL_PLAYING) {
        /* RENDER kind: no mixer either; the replayer hands its per-voice notes (8c4f, empty Voice Lanes on openmpt). */
        count = sl->rp_viz_notes(sl->rp_state, f->pitch_q8, f->note_on, SEL_VIZ_MAX_VOICES);
        if (count > SEL_VIZ_MAX_VOICES) count = SEL_VIZ_MAX_VOICES;
        if (count != 0u && sl->rp_viz_ahead != NULL) { /* sel_viz_begin zeroed the frame: no hook, no lookahead */
            f->ahead_rows = sl->rp_viz_ahead(sl->rp_state, &f->ahead_pitch_q8[0][0], SEL_VIZ_AHEAD_ROWS, SEL_VIZ_AHEAD_VOICES,
                                             &f->ahead_row_q8, &f->ahead_phase_q8);
            if (f->ahead_rows > SEL_VIZ_AHEAD_ROWS) f->ahead_rows = SEL_VIZ_AHEAD_ROWS;
        }
    }
    f->voice_count = count;
    if (sl != NULL && sl->rp_viz_sid != NULL && e->state.play == SEL_PLAYING) {
        /* Register mirror (I434j): independent of the wave feed, classic mode has registers but no wave. */
        uint8_t regs[SEL_VIZ_SID_CHIPS][SEL_VIZ_SID_REGS];
        uint8_t env[SEL_VIZ_SID_CHIPS][3];
        uint32_t chips;
        memset(regs, 0, sizeof regs);
        memset(env, 0, sizeof env);
        chips = sl->rp_viz_sid(sl->rp_state, &regs[0][0], &env[0][0], SEL_VIZ_SID_CHIPS);
        if (chips > SEL_VIZ_SID_CHIPS) chips = SEL_VIZ_SID_CHIPS;
        for (k = 0; k < chips; k++) {
            sel_viz_sid_chip* c = &f->sid[k];
            memcpy(c->reg, regs[k], sizeof c->reg);
            memcpy(c->env, env[k], sizeof c->env);
            sel_viz_sid_glow(c, e->viz.sid_state[k].reg, &e->viz.sid_state[k]);
            e->viz.sid_state[k] = *c;
        }
        f->sid_chips = chips;
        if (chips == 0u) memset(e->viz.sid_state, 0, sizeof e->viz.sid_state);
    } else {
        memset(e->viz.sid_state, 0, sizeof e->viz.sid_state);
    }
    for (k = 0; k < SEL_VIZ_MAX_VOICES; k++) {
        int16_t peak = 0;
        if (k < hw_count) {
            uint32_t i;
            for (i = 0; i < SEL_VIZ_SCOPE_FRAMES; i++) {
                int32_t a = f->scope[k][i];
                if (a < 0) a = -a;
                if (a > peak) peak = (int16_t)(a > 32767 ? 32767 : a);
            }
        } else if (m != NULL && k < count) {
            sel_mixer_voice* v = &m->voices[k];
            uint32_t head = m->viz_head & (SEL_MIXER_SCOPE - 1u);
            uint32_t first = SEL_MIXER_SCOPE - head;
            peak = (int16_t)v->viz_peak;
            v->viz_peak = 0;
            f->pitch_q8[k] = v->playing ? v->pitch_q8 : 0;
            f->note_on[k] = (uint8_t)(v->viz_kick != 0);
            v->viz_kick = 0;
            memcpy(f->scope[k], &m->viz_scope[k][head], (size_t)first * sizeof(int16_t));
            memcpy(&f->scope[k][first], m->viz_scope[k], (size_t)head * sizeof(int16_t));
        }
        e->viz.vu[k] = sel_viz_vu_step(e->viz.vu[k], peak);
        f->peak[k] = peak;
        f->vu[k] = e->viz.vu[k];
    }
    sel_viz_publish(&e->viz);
}

/* Feeds the rendered, volume-scaled output to the post-mix ring and closes a
 * block each time rate / 50 frames have gone by, playing or not. */
static void viz_feed(sel_engine* e, sel_slot* sl, const int16_t* stereo, uint32_t frames) {
    uint32_t off = 0;
    while (off < frames) {
        uint32_t n = sel_viz_block_left(&e->viz, e->rate);
        if (n > frames - off) n = frames - off;
        if (sel_viz_pcm_push(&e->viz, stereo + (size_t)off * 2u, n)) {
            viz_close(e, sl);
        }
        off += n;
    }
}

/* Mixes the open song: the scheduler turns each tick's length into frames,
 * the mixer fills them. The tick that reports ENDED plays out, then the
 * song is flagged ended for the next pump (events are produced on the
 * command side only, keeping the event queue single-producer). */
/* Applies the end policy to the n frames just mixed at buf (design section 3, loop
 * detect, fade and silence): silence detection on the raw samples, the max-length
 * trigger, then the linear fade in 64-frame gain steps. Returns the frames kept;
 * sets sl->ended and sl->pol.reason when the song ends inside the chunk. Audio thread. */
static uint32_t policy_chunk(sel_engine* e, sel_slot* sl, int16_t* buf, uint32_t n) {
    sel_playpol* p = &sl->pol;
    uint32_t before = sl->song_frames - n;
    uint32_t keep = n;
    uint32_t reason = SEL_END_NONE;
    uint32_t fade_at = p->fade_on ? 0u : n;
    uint32_t i;
    if (e->silence_ms != 0u && !sl->hw) { /* a HW slot's buffer is zeros, not the song: nothing to judge (I250) */
        uint32_t need = (uint32_t)((uint64_t)e->silence_ms * e->rate / 1000u);
        for (i = 0; i < n; i++) {
            int32_t l = buf[i * 2u], r = buf[i * 2u + 1u];
            if (l > -SEL_SILENCE_LEVEL && l < SEL_SILENCE_LEVEL && r > -SEL_SILENCE_LEVEL && r < SEL_SILENCE_LEVEL) {
                if (++p->silent >= need) {
                    keep = i + 1u;
                    reason = SEL_END_SILENCE;
                    break;
                }
            } else {
                p->silent = 0;
            }
        }
    }
    if (!p->fade_on && e->max_song_ms != 0u) {
        uint64_t max_frames = (uint64_t)e->max_song_ms * e->rate / 1000u;
        if ((uint64_t)before + n > max_frames) {
            uint32_t off = max_frames > before ? (uint32_t)(max_frames - before) : 0u;
            if (off < keep) {
                p->fade_on = 1;
                e->fades++;
                p->fade_pos = 0;
                p->fade_total = (uint32_t)((uint64_t)e->fade_ms * e->rate / 1000u);
                p->fade_reason = SEL_END_MAX_LENGTH;
                fade_at = off;
            }
        }
    }
    if (p->fade_on) {
        uint32_t gain = 0;
        for (i = fade_at; i < keep; i++) {
            if (p->fade_pos >= p->fade_total) {
                keep = i;
                reason = p->fade_reason;
                break;
            }
            if (i == fade_at || (p->fade_pos & 63u) == 0u) {
                gain = (uint32_t)(((uint64_t)(p->fade_total - p->fade_pos) << 16) / p->fade_total);
            }
            buf[i * 2u] = (int16_t)(((int32_t)buf[i * 2u] * (int32_t)gain) >> 16);
            buf[i * 2u + 1u] = (int16_t)(((int32_t)buf[i * 2u + 1u] * (int32_t)gain) >> 16);
            p->fade_pos++;
        }
        if (reason == SEL_END_NONE && p->fade_pos >= p->fade_total) {
            reason = p->fade_reason;
        }
    }
    if (reason != SEL_END_NONE) {
        p->reason = reason;
        sl->ended = 1;
    }
    sl->song_frames -= n - keep;
    return keep;
}

/* A LOOPED tick: counts the pass; the pass that reaches `loops` starts the fade
 * (or ends the song at once when fade_ms is 0). REPEAT one never ends on a loop. */
static void policy_loop(sel_engine* e, sel_slot* sl) {
    sel_playpol* p = &sl->pol;
    if (e->repeat == 1u || p->fade_on) {
        return;
    }
    p->loops_seen++;
    if (p->loops_seen < e->loops) {
        return;
    }
    if (e->fade_ms == 0u) {
        sl->last_tick = 1;
        p->reason = SEL_END_LOOP;
        return;
    }
    p->fade_on = 1;
    e->fades++;
    p->fade_pos = 0;
    p->fade_total = (uint32_t)((uint64_t)e->fade_ms * e->rate / 1000u);
    p->fade_reason = SEL_END_LOOP;
}

/* The SEL_TICK_* flags of a replayer tick (or of a HW poll, I219b) enter the end policy here: ENDED ends after the
 * tick, LOOPED counts a pass. */
static void policy_tick_flags(sel_engine* e, sel_slot* sl, uint32_t flags) {
    if (flags & SEL_TICK_ENDED) {
        sl->last_tick = 1;
        sl->pol.reason = SEL_END_END;
    } else if (flags & SEL_TICK_LOOPED) {
        policy_loop(e, sl);
    }
}

int sel_engine_fade(const sel_engine* e, uint32_t* pos, uint32_t* total) {
    const sel_slot* sl = e->audio_slot < SEL_SLOT_COUNT ? &e->slot[e->audio_slot] : NULL;
    if (sl == NULL || !sl->pol.fade_on) {
        return 0;
    }
    *pos = sl->pol.fade_pos;
    *total = sl->pol.fade_total;
    return 1;
}

/* Hands slot `idx` back to the pump (RP_CLOSE runs there). Audio thread. */
static void return_slot(sel_engine* e, uint32_t idx) {
    sel_message back;
    memset(&back, 0, sizeof back);
    back.kind = SEL_MSG_CMD;
    back.id = SEL_RING_RETURN;
    back.argc = 1;
    back.args[0].type = SEL_ARG_UINT;
    back.args[0].v.u = idx;
    sel_spsc_push(&e->ret_q, &back);
}

/* Renders up to `frames` frames of one song into stereo, with the end policy applied;
 * fewer frames mean the song ended. Audio thread. */
static uint32_t render_slot(sel_engine* e, sel_slot* sl, int16_t* stereo, uint32_t frames) {
    uint32_t done = 0;
    {
        uint32_t want_mute = e->state.mute_mask;
        if (sl->rp_render == NULL && !sl->hw) {
            sl->mixer.mute_mask = want_mute;
        } else if (sl->rp_mute != NULL && sl->applied_mute != want_mute) {
            uint32_t k;
            for (k = 0; k < 32u; k++) {
                if (((sl->applied_mute ^ want_mute) >> k) & 1u) {
                    sl->rp_mute(sl->rp_state, k, (want_mute >> k) & 1u);
                    sl->rp_mute_calls++;
                }
            }
            sl->applied_mute = want_mute;
        }
        {
            uint32_t pq = e->state.pitch_q16 != 0u ? e->state.pitch_q16 : 65536u;
            uint32_t tq = (uint32_t)(((uint64_t)(100 + e->state.tempo_percent) << 16) / 100u);
            sl->mixer.pitch_q16 = pq;
            if (sl->rp_set_speed != NULL && (sl->applied_pitch != pq || sl->applied_tempo != tq)) {
                sl->rp_set_speed(sl->rp_state, pq, tq);
                sl->applied_pitch = pq;
                sl->applied_tempo = tq;
            }
        }
        while (sl->hw && done < frames && !sl->ended) { /* HW kind: silence here, the hardware plays (I219) */
            uint32_t got = frames - done;
            memset(stereo + (size_t)done * 2u, 0, (size_t)got * 2u * sizeof(int16_t));
            sl->song_frames += got;
            if (sl->rp_hw_poll != NULL) { /* the replayer's own song end, once per render chunk (I219b) */
                policy_tick_flags(e, sl, sl->rp_hw_poll(sl->rp_state));
            }
            sample_position(sl); /* the hardware player's order and row, as for a rendering replayer (I219h) */
            done += policy_chunk(e, sl, stereo + (size_t)done * 2u, got);
            if (!sl->ended && sl->last_tick) { /* no tick length to wait out on the hardware */
                sl->last_tick = 0;
                sl->ended = 1;
            }
        }
        while (sl->rp_render != NULL && done < frames && !sl->ended) {
            uint32_t want = frames - done;
            uint32_t got;
            seg_render(sl->rp_render, sl->rp_state, stereo + (size_t)done * 2u, want, &got);
            sl->rp_render_calls++;
            sl->rendered_frames += got;
            sl->song_frames += got;
            if (got > 0 && sl->stream != NULL && !sl->stream_noted) {
                sl->stream_noted = 1;
                sel_live_note_audio(sl->stream); /* I195b sentinel: bytes received when audio first played */
            }
            got = policy_chunk(e, sl, stereo + (size_t)done * 2u, got);
            done += got;
            sample_position(sl);
            if (got < want && !sl->ended) { /* short read: the song ended */
                sl->ended = 1;
                sl->pol.reason = SEL_END_END;
            }
        }
        while (sl->rp_render == NULL && !sl->hw && done < frames && !sl->ended) {
            uint32_t n;
            if (sl->frames_left == 0) {
                sel_tick_result r;
                if (!seg_tick(sl->rp_tick, sl->rp_state, &r)) sl->ended = 1; /* 8c4f */
                sl->ticks++;
                sample_position(sl); /* a voice replayer's order and row, once per tick (I282) */
                sl->frames_left = sel_scheduler_frames(&sl->sched, r.length);
                if (e->state.tempo_percent != 0) { /* TEMPO: tick rate is (100 + percent) percent */
                    sl->frames_left =
                        (uint32_t)(((uint64_t)sl->frames_left * 100u) / (uint32_t)(100 + e->state.tempo_percent));
                    if (sl->frames_left == 0u) {
                        sl->frames_left = 1u;
                    }
                }
                policy_tick_flags(e, sl, r.flags);
            }
            n = frames - done < sl->frames_left ? frames - done : sl->frames_left;
            sel_mixer_mix(&sl->mixer, stereo + (size_t)done * 2u, n);
            sl->frames_left -= n;
            sl->song_frames += n;
            n = policy_chunk(e, sl, stereo + (size_t)done * 2u, n);
            done += n;
            if (!sl->ended && sl->frames_left == 0 && sl->last_tick) {
                sl->last_tick = 0;
                sl->ended = 1;
            }
        }
    }
    return done;
}

#define SEL_XF_BLOCK 512u

/* The outgoing song ended (or its crossfade finished): the prepared song takes over. */
static void switch_to_next(sel_engine* e) {
    e->xf_reason = e->slot[e->act].pol.reason != SEL_END_NONE ? e->slot[e->act].pol.reason : (uint32_t)SEL_END_END;
    return_slot(e, e->act);
    e->act = e->nx;
    e->nx = SEL_SLOT_NONE;
    e->xf_on = 0;
    e->audio_slot = e->act;
}

/* Mixes up to `frames` frames: the current song, then (gapless) the prepared song right
 * after it, and during a crossfade both with an equal-power Q16 gain pair (design
 * section 5). The outgoing song's own fade still multiplies, so the gain stays continuous. */
static uint32_t render_mix(sel_engine* e, int16_t* stereo, uint32_t frames) {
    static int16_t scratch[SEL_XF_BLOCK * 2u]; /* only the audio thread touches it */
    uint32_t done = 0;
    while (done < frames && e->act < SEL_SLOT_COUNT) {
        sel_slot* sl = &e->slot[e->act];
        uint32_t want = frames - done;
        int16_t* out = stereo + (size_t)done * 2u;
        uint32_t n;
        if (e->nx < SEL_SLOT_COUNT && !e->xf_on && e->crossfade_ms != 0u && sl->pol.fade_on) {
            uint32_t xf = (uint32_t)((uint64_t)e->crossfade_ms * e->rate / 1000u);
            uint32_t rem = sl->pol.fade_total - sl->pol.fade_pos;
            if (rem <= xf) {
                e->xf_on = 1;
                e->xf_pos = 0;
                e->xf_total = rem;
            } else if (rem - xf < want) {
                want = rem - xf; /* the crossfade starts exactly where the remaining fade equals it */
            }
        }
        if (e->xf_on) {
            sel_slot* in = &e->slot[e->nx];
            uint32_t i, m;
            if (want > SEL_XF_BLOCK) {
                want = SEL_XF_BLOCK;
            }
            if (want > e->xf_total - e->xf_pos) {
                want = e->xf_total - e->xf_pos;
            }
            n = render_slot(e, sl, out, want);
            m = render_slot(e, in, scratch, want);
            slot_gain(e, sl, out, n);
            slot_gain(e, in, scratch, m);
            for (i = n; i < want; i++) { /* a short outgoing song leaves silence under its tail */
                out[i * 2u] = 0;
                out[i * 2u + 1u] = 0;
            }
            for (i = m; i < want; i++) {
                scratch[i * 2u] = 0;
                scratch[i * 2u + 1u] = 0;
            }
            for (i = 0; i < want; i++) {
                uint32_t idx = (uint32_t)(((uint64_t)(e->xf_pos + i) * SEL_XFADE_STEPS) / e->xf_total);
                int32_t go = (int32_t)sel_xfade_out_q16[idx];
                int32_t gi = (int32_t)sel_xfade_out_q16[SEL_XFADE_STEPS - idx];
                out[i * 2u] = (int16_t)(((int32_t)out[i * 2u] * go + (int32_t)scratch[i * 2u] * gi) >> 16);
                out[i * 2u + 1u] = (int16_t)(((int32_t)out[i * 2u + 1u] * go + (int32_t)scratch[i * 2u + 1u] * gi) >> 16);
            }
            e->xf_pos += want;
            e->xfade_frames += want;
            e->slots_mixed = 2u;
            done += want;
            if (e->xf_pos >= e->xf_total || sl->ended) {
                switch_to_next(e);
            }
            continue;
        }
        n = render_slot(e, sl, out, want);
        slot_gain(e, sl, out, n);
        done += n;
        if (sl->ended && e->nx < SEL_SLOT_COUNT) {
            switch_to_next(e); /* gapless: the next song fills the rest of this block */
        } else if (n < want) {
            break;
        }
    }
    if (done != 0u && e->slots_mixed == 0u) {
        e->slots_mixed = 1u;
    }
    return done;
}

static void answer_pattern(sel_engine* e, const sel_slot* sl);

/* Audio thread: mixes the audition sample (SAMPLE_PLAY) into the block, nearest-frame resampled from the sample's base
 * rate to the output rate, once through (loops are ignored), added with saturation. */
static void sample_mix(sel_engine* e, const sel_slot* sl, int16_t* stereo, uint32_t frames) {
    sel_rp_sample s;
    uint32_t i;
    uint64_t step;
    if (e->smp_seen != e->smp_gen) {
        e->smp_seen = e->smp_gen;
        e->smp_n = e->smp_want;
        e->smp_slot = e->act;
        e->smp_pos_q16 = 0;
        e->smp_active = 1;
    }
    if (!e->smp_active) {
        return;
    }
    memset(&s, 0, sizeof s);
    if (sl == NULL || e->act != e->smp_slot || sl->rp_state == NULL || sl->rp_sample_get == NULL ||
        !sl->rp_sample_get(sl->rp_state, e->smp_n, &s) || s.data == NULL || s.length == 0u || s.rate == 0u ||
        e->rate == 0u || (s.bits != 8u && s.bits != 16u) || s.channels == 0u) {
        e->smp_active = 0;
        return;
    }
    step = ((uint64_t)s.rate << 16) / e->rate;
    for (i = 0; i < frames; i++) {
        uint64_t at = e->smp_pos_q16 >> 16;
        int32_t l, r, v;
        if (at >= s.length) {
            e->smp_active = 0;
            break;
        }
        if (s.bits == 8u) {
            const int8_t* p = (const int8_t*)s.data + at * s.channels;
            l = p[0] * 256;
            r = s.channels > 1u ? p[1] * 256 : l;
        } else {
            const int16_t* p = (const int16_t*)s.data + at * s.channels;
            l = p[0];
            r = s.channels > 1u ? p[1] : l;
        }
        v = stereo[i * 2u] + l;
        stereo[i * 2u] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        v = stereo[i * 2u + 1u] + r;
        stereo[i * 2u + 1u] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        e->smp_pos_q16 += step;
        e->sample_frames++;
    }
}

uint32_t sel_engine_render(sel_engine* e, int16_t* stereo, uint32_t frames) {
    uint32_t done = 0;
    sel_message sw;
    sel_slot* sl;
    SEL_THREAD_AUDIO(e);
    e->render_calls++;
    e->loud_mixed = 0;
    e->loud_ref = SEL_GAIN_UNITY;
    if (stereo == NULL || frames == 0) {
        return frames;
    }
    while (sel_spsc_pop(&e->swap_q, &sw)) {
        uint32_t flag = sw.args[1].v.u;
        if (flag == 1u) { /* keep as the next song */
            e->nx = sw.args[0].v.u;
        } else if (flag == 2u) { /* drop the next song */
            if (e->nx == sw.args[0].v.u) {
                return_slot(e, e->nx);
                e->nx = SEL_SLOT_NONE;
                e->xf_on = 0;
            }
        } else {
            if (e->act < SEL_SLOT_COUNT) {
                return_slot(e, e->act);
            }
            e->xf_on = 0;
            e->act = sw.args[0].v.u;
            e->audio_slot = e->act;
        }
    }
    sel_timer_poll(&e->timer, local_ms(e), e->state.play == SEL_PLAYING,
                   (uint32_t)((uint64_t)SEL_SLEEP_RAMP_MS * e->rate / 1000u));
    {
        sl = e->act < SEL_SLOT_COUNT ? &e->slot[e->act] : NULL;
        if (sl != NULL && sl->hw && sl->rp_hw_pause != NULL && sl->applied_pause != (e->state.play != SEL_PLAYING)) {
            sl->applied_pause = e->state.play != SEL_PLAYING;
            sl->rp_hw_pause(sl->rp_state, sl->applied_pause); /* the replayer's own clock follows PAUSE (I219) */
        }
        if (sl != NULL && e->state.play == SEL_PLAYING) {
            e->loud_ref = loud_reference(e, frames);
            done = render_mix(e, stereo, frames);
            sel_timer_apply(&e->timer, stereo, done);
            if (e->state.volume != 100) {
                uint32_t i;
                for (i = 0; i < done * 2u; i++) {
                    stereo[i] = (int16_t)(((int32_t)stereo[i] * e->state.volume) / 100);
                }
            }
        }
    }
    if (done < frames) {
        memset(stereo + (size_t)done * 2u, 0, (size_t)(frames - done) * 2u * sizeof(int16_t));
    }
    sample_mix(e, sl, stereo, frames);
    sel_mix_stage_process(&e->stage, stereo, frames);
    sel_dsp_chain_process(&e->dsp, stereo, frames);
    e->loud.active = e->loud_mixed;
    e->loud.gain_q16 = e->loud_ref;
    sel_loudness_gain_process(&e->loud, stereo, frames);
    viz_feed(e, sl, stereo, frames);
    if (__atomic_load_n(&e->pat_ack, __ATOMIC_ACQUIRE) != __atomic_load_n(&e->pat_req, __ATOMIC_ACQUIRE)) {
        answer_pattern(e, sl);
    }
    return frames;
}

uint32_t sel_engine_render_calls(const sel_engine* e) {
    return e->render_calls;
}

/* Audio thread, after a render call: answers an outstanding pattern window request from the
 * slot being mixed. The replayer is read here because the audio thread owns it. */
static void answer_pattern(sel_engine* e, const sel_slot* sl) {
    sel_pattern_view* v = &e->pat_res;
    uint32_t req = __atomic_load_n(&e->pat_req, __ATOMIC_ACQUIRE), rows = e->pat_rows, ch;
    sel_rp_cell col[SEL_PATTERN_ROWS];
    memset(v, 0, sizeof *v);
    v->order = e->pat_order;
    v->row_lo = e->pat_row_lo;
    if (sl != NULL && sl->rp_state != NULL && sl->rp_tracker_info != NULL && sl->rp_tracker_cells != NULL &&
        sl->rp_tracker_info(sl->rp_state, v->order, &v->info) && v->info.channels > 0u) {
        v->valid = 1;
        v->row_n = rows > SEL_PATTERN_ROWS ? SEL_PATTERN_ROWS : rows;
        v->channels = v->info.channels > SEL_PATTERN_CHANNELS ? SEL_PATTERN_CHANNELS : v->info.channels;
        for (ch = 0; ch < v->channels; ch++) {
            uint32_t n = sl->rp_tracker_cells(sl->rp_state, v->order, ch, v->row_lo, v->row_lo + v->row_n, col,
                                              v->row_n);
            uint32_t r;
            for (r = 0; r < n && r < v->row_n; r++) {
                v->cell[r][ch] = col[r];
            }
        }
    }
    v->seq = req;
    __atomic_store_n(&e->pat_ack, req, __ATOMIC_RELEASE);
}

uint32_t sel_engine_pattern_request(sel_engine* e, uint32_t order, uint32_t row_lo, uint32_t rows) {
    if (e->snap != NULL && e->snap_mode == 1u) {
        /* UI thread: hand the request to the pump through the mailbox; the number is the seq the answer will carry. */
        if (__atomic_load_n(&e->pm_pending, __ATOMIC_ACQUIRE) != 0) {
            return 0;
        }
        if (__atomic_load_n(&e->pat_ack, __ATOMIC_ACQUIRE) != __atomic_load_n(&e->pat_req, __ATOMIC_ACQUIRE)) {
            return 0;
        }
        e->pm_order = order;
        e->pm_row_lo = row_lo;
        e->pm_rows = rows;
        e->pm_num = __atomic_load_n(&e->pat_req, __ATOMIC_ACQUIRE) + 1u;
        __atomic_store_n(&e->pm_pending, 1, __ATOMIC_RELEASE);
        return e->pm_num;
    }
    if (e->pat_ack != e->pat_req) {
        return 0;
    }
    e->pat_order = order;
    e->pat_row_lo = row_lo;
    e->pat_rows = rows;
    e->pat_req++;
    return e->pat_req;
}

/* Tracker pattern data of the open song. Calls the replayer on the caller's
 * thread, so the caller must be the thread that owns the replayer: the
 * script driver (one thread renders and pumps) today. A front end with a
 * separate audio thread needs the request path of M1.3 Phase 5. */
int sel_engine_tracker_info(const sel_engine* e, uint32_t order, sel_rp_tracker_info* out) {
    const sel_slot* sl = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    if (sl == NULL || sl->rp_state == NULL || sl->rp_tracker_info == NULL) {
        return 0;
    }
    return sl->rp_tracker_info(sl->rp_state, order, out);
}

uint32_t sel_engine_tracker_cells(const sel_engine* e, uint32_t order, uint32_t channel, uint32_t row_lo,
                                  uint32_t row_hi, sel_rp_cell* out, uint32_t cap) {
    const sel_slot* sl = e->cur == SEL_SLOT_NONE ? NULL : &e->slot[e->cur];
    if (sl == NULL || sl->rp_state == NULL || sl->rp_tracker_cells == NULL) {
        return 0;
    }
    return sl->rp_tracker_cells(sl->rp_state, order, channel, row_lo, row_hi, out, cap);
}

void sel_engine_sync_info(const sel_engine* e, sel_sync_info* out) {
    *out = e->sync_info;
}

void sel_engine_scan_info(const sel_engine* e, sel_scan_info* out) {
    *out = e->scan_info;
}

/* I1469: account log in and create account (design doc 9.2, D-M3-12). The worker writes only these statics, never the
 * engine, so a quit during a request never touches freed memory. The password copy is wiped when the request ends. */
static struct {
    int state; /* 0 idle, 1 running, 2 result ready; __atomic */
    int signup, ok;
    char user[64], password[128], error[160];
} g_acct;
/* 8c4f: the token state, read once and then kept by take and logout, so the per-row vote check every frame never
 * reads the keystore on the screen thread (rule 1a). -1 unknown, 0 no token, 1 token. */
static int g_acct_token = -1;

static void* acct_run(void* arg) {
    int status = 0;
    (void)arg;
    g_acct.ok = sel_devilbox_auth(g_acct.signup, g_acct.user, g_acct.password, &status, g_acct.error, sizeof g_acct.error);
    memset(g_acct.password, 0, sizeof g_acct.password);
    __atomic_store_n(&g_acct.state, 2, __ATOMIC_RELEASE);
    return NULL;
}

int sel_engine_account_post(sel_engine* e, int signup, const char* user, const char* password) {
    (void)e;
    if (user == NULL || password == NULL || __atomic_load_n(&g_acct.state, __ATOMIC_ACQUIRE) != 0) {
        return 0;
    }
    g_acct.signup = signup;
    snprintf(g_acct.user, sizeof g_acct.user, "%s", user);
    snprintf(g_acct.password, sizeof g_acct.password, "%s", password);
    __atomic_store_n(&g_acct.state, 1, __ATOMIC_RELEASE);
#ifdef SEL_LI_THREAD
    {
        pthread_t t;
        pthread_attr_t a;
        int rc;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        rc = pthread_create(&t, &a, acct_run, NULL);
        pthread_attr_destroy(&a);
        if (rc == 0) {
            return 1;
        }
    }
#endif
    (void)acct_run(NULL); /* no threads (Amiga): the request runs on the caller */
    return 1;
}

int sel_engine_account_take(sel_engine* e, int* ok, char* error, size_t cap) {
    if (__atomic_load_n(&g_acct.state, __ATOMIC_ACQUIRE) != 2) {
        return 0;
    }
    if (g_acct.ok) {
        __atomic_store_n(&g_acct_token, 1, __ATOMIC_RELEASE);
        sel_library_rating_push(e->lib); /* ratings clicked while logged out stay queued: send them now (I1500) */
    }
    if (ok != NULL) {
        *ok = g_acct.ok;
    }
    if (error != NULL && cap > 0u) {
        snprintf(error, cap, "%s", g_acct.error);
    }
    __atomic_store_n(&g_acct.state, 0, __ATOMIC_RELEASE);
    return 1;
}

int sel_engine_account_user(sel_engine* e, char* out, size_t cap) {
    (void)e;
    return sel_devilbox_user(out, cap);
}

void sel_engine_account_logout(sel_engine* e) {
    (void)e;
    (void)sel_devilbox_logout();
    __atomic_store_n(&g_acct_token, 0, __ATOMIC_RELEASE);
}

int sel_engine_account_wanted(sel_engine* e, const char* key) {
    (void)e;
    if (key == NULL || key[0] == '\0') {
        return 0;
    }
    /* 8c4f live fail: every song locks logged out, local files too. Johan 2026-11-30 overrides design 8's "local ratings stay
     * logged out": he voted on a local mp3 while logged out, the modland-only check let it through. */
    int t = __atomic_load_n(&g_acct_token, __ATOMIC_ACQUIRE);
    if (t < 0) {
        t = sel_devilbox_has_token() ? 1 : 0; /* no Touch ID here (I1470); read once, then cached */
        __atomic_store_n(&g_acct_token, t, __ATOMIC_RELEASE);
    }
    return !t;
}

/* I1544b: jam guest server hooks (engine.h). The reserve keeps order/history pools as big as the queue, as engine_queue_insert does;
 * shortcut: a guest add is not an undo step (sel_jam_add inserts directly); upgrade when undo must cover guest adds. */
struct sel_queue* sel_engine_jam_queue(sel_engine* e, uint32_t* from) {
    uint32_t at = e->q_playing ? sel_queue_index_of(&e->queue, e->q_playing) : SEL_QUEUE_NONE;

    *from = at != SEL_QUEUE_NONE ? at + 1u : 0u;
    (void)queue_reserve(e, 1u, SEL_DEFERRED_PATH_MAX); /* failure: sel_jam_add answers full */
    return &e->queue;
}

void sel_engine_jam_changed(sel_engine* e) {
    emit_queue_changed(e);
}

/* I1544d: JAM_START / JAM_END / JAM_KICK. The engine owns the session so every UI reads one state; the shell glue
 * (plugins/shared/jam/jam_host.c) opens the guest server while jam.active. A host remove is plain QUEUE_REMOVE: the
 * stale "Added by" row never matches again because queue ids are not reused. */
static void cmd_JAM_START(sel_engine* e, const sel_message* m) {
    (void)m;
    if (e->jam.active) {
        return;
    }
    if (sel_jam_start(&e->jam) != 0) {
        sel_engine_report_error(e, "entropy", "JAM_START");
        return;
    }
    emit_queue_changed(e);
}

static void cmd_JAM_END(sel_engine* e, const sel_message* m) {
    (void)m;
    sel_jam_end(&e->jam);
    e->jam_url[0] = '\0';
    emit_queue_changed(e);
}

static void cmd_JAM_KICK(sel_engine* e, const sel_message* m) {
    uint32_t from = 0u;
    sel_queue* q = sel_engine_jam_queue(e, &from);
    if (sel_jam_kick(&e->jam, q, from, m->args[0].v.u) < 0) {
        sel_engine_report_error(e, "range", "JAM_KICK");
        return;
    }
    emit_queue_changed(e);
}

sel_jam* sel_engine_jam(sel_engine* e) {
    return &e->jam;
}

const char* sel_engine_jam_url(const sel_engine* e) {
    return e->jam_url;
}

/* I1544d: guests search only remote sources the host has enabled and configured, never local files (decision 11.3);
 * the same test as the `*` fan-out plus sel_source_is_remote. */
int sel_engine_jam_allowed(sel_engine* e, const char* source_id) {
    const sel_source* src = source_id != NULL ? sel_source_find(source_id) : NULL;
    return src != NULL && sel_source_is_remote(src->id) && search_fanout_wants(e, src);
}

/* I1544d: runs an allowed source's search into `sink` on the calling (engine) thread.
 * shortcut: synchronous, so a slow service stalls the engine turn for that guest request; upgrade to the SOURCE_SEARCH
 * worker when guests search often or a source is slow. */
int sel_engine_jam_search(sel_engine* e, const char* source_id, const char* query, sel_search_sink* sink) {
    sel_sync_ctx sctx;
    sel_host shost;
    int rc;

    if (!sel_engine_jam_allowed(e, source_id) || query == NULL || sink == NULL) {
        return -1;
    }
    memset(&sctx, 0, sizeof sctx);
    sctx.scfg.host = &e->pl_host;
    sctx.scfg.lib = e->lib;
    sel_sync_host_bind(&shost, e->host, &sctx);
    rc = sel_source_search(&shost, source_id, query, sink);
    sel_sync_ctx_release(&sctx);
    return rc;
}

void sel_engine_jam_set_url(sel_engine* e, const char* url) {
    size_t n = url != NULL ? strlen(url) : 0u;
    if (n >= sizeof e->jam_url) {
        n = 0u; /* a cut URL would not open: show none */
    }
    memcpy(e->jam_url, url != NULL ? url : "", n);
    e->jam_url[n] = '\0';
}

/* I1543b: the follower's read of the host queue. SNAPSHOT_QUEUE from [count]: "version <v>" then "<id> <path>" per row
 * from position `from`; a follower pages with count so each reply fits the remote reply buffer. */
static void cmd_SNAPSHOT_QUEUE(sel_engine* e, const sel_message* m) {
    uint32_t from = m->args[0].v.u, count = m->argc > 1u ? m->args[1].v.u : e->queue.count, i;
    char line[SEL_RESULT_LINE_MAX + 1];

    snprintf(line, sizeof line, "version %lu", (unsigned long)e->queue.version);
    emit_result(e, line);
    for (i = from; i < e->queue.count && i - from < count; i++) {
        snprintf(line, sizeof line, "%lu %s", (unsigned long)e->queue.entries[i].id, sel_queue_path(&e->queue, i));
        emit_result(e, line);
    }
}

/* QUEUE_CHANGES <version>: "version <v>". shortcut: answers only whether the queue moved (the version differs) and the
 * follower re-reads it with SNAPSHOT_QUEUE; add per-row deltas when queues get long enough for that to matter. */
static void cmd_QUEUE_CHANGES(sel_engine* e, const sel_message* m) {
    char line[32];
    (void)m;
    snprintf(line, sizeof line, "version %lu", (unsigned long)e->queue.version);
    emit_result(e, line);
}

/* --- I1543b follower hooks: the glue (plugins/shared/jam/jam_host.c) drives these on the engine thread --- */
void sel_engine_jam_follow(sel_engine* e, const char* link) {
    snprintf(e->jam_follow_req, sizeof e->jam_follow_req, "%s", link != NULL ? link : "");
    e->jam_follow_req_set = 1;
}

int sel_engine_jam_follow_take(sel_engine* e, char* link, size_t cap) {
    if (!e->jam_follow_req_set) {
        return 0;
    }
    e->jam_follow_req_set = 0;
    snprintf(link, cap, "%s", e->jam_follow_req);
    return 1;
}

int sel_engine_jam_follow_state(const sel_engine* e, const char** host) {
    if (host != NULL) {
        *host = e->jam_follow_host;
    }
    return e->jam_follow_state;
}

void sel_engine_jam_follow_set_state(sel_engine* e, int state, const char* host) {
    if (host == NULL) {
        host = "";
    }
    if (state == e->jam_follow_state && strcmp(host, e->jam_follow_host) == 0) {
        return;
    }
    e->jam_follow_state = state;
    snprintf(e->jam_follow_host, sizeof e->jam_follow_host, "%s", host);
    emit_queue_changed(e); /* the UIs re-read the jam panel, like sel_engine_jam_changed */
}

const char* sel_engine_jam_link(const sel_engine* e) {
    return e->jam_link;
}

void sel_engine_jam_set_link(sel_engine* e, const char* link) {
    snprintf(e->jam_link, sizeof e->jam_link, "%s", link != NULL ? link : "");
}

/* One transport verb as if it came from a line, without the line parser (song keys hold spaces). */
static void jam_follow_run(sel_engine* e, uint32_t id, const char* s, uint32_t u, int has_arg) {
    sel_message m;
    memset(&m, 0, sizeof m);
    m.kind = SEL_MSG_CMD;
    m.id = id;
    m.argc = has_arg ? 1u : 0u;
    if (s != NULL) {
        m.args[0].v.s = s;
    } else {
        m.args[0].v.u = u;
    }
    switch (id) {
    case SEL_CMD_OPEN:
        cmd_OPEN(e, &m);
        break;
    case SEL_CMD_SEEK:
        cmd_SEEK(e, &m);
        break;
    case SEL_CMD_SUBSONG:
        cmd_SUBSONG(e, &m);
        break;
    case SEL_CMD_STOP:
        cmd_STOP(e, &m);
        break;
    case SEL_CMD_PAUSE_PLAYBACK:
        cmd_PAUSE_PLAYBACK(e, &m);
        break;
    default:
        break;
    }
}

void sel_engine_jam_follow_open(sel_engine* e, const char* key) {
    jam_follow_run(e, SEL_CMD_OPEN, key, 0u, 1);
}

void sel_engine_jam_follow_seek(sel_engine* e, uint32_t pos_ms) {
    char ms[16];
    snprintf(ms, sizeof ms, "%lu", (unsigned long)pos_ms);
    jam_follow_run(e, SEL_CMD_SEEK, ms, 0u, 1);
}

void sel_engine_jam_follow_subsong(sel_engine* e, uint32_t sub) {
    jam_follow_run(e, SEL_CMD_SUBSONG, NULL, sub, 1);
}

void sel_engine_jam_follow_stop(sel_engine* e) {
    jam_follow_run(e, SEL_CMD_STOP, NULL, 0u, 0);
}

void sel_engine_jam_follow_pause(sel_engine* e, int on) {
    jam_follow_run(e, SEL_CMD_PAUSE_PLAYBACK, on ? "on" : "off", 0u, 1);
}

/* Replaces the queue with `n` paths ("p\0p\0..."): the follower's mirror, and its own queue back on leave. */
int sel_engine_jam_queue_replace(sel_engine* e, const char* paths, uint32_t n) {
    uint32_t i, id;
    size_t text = 0;
    const char* p = paths;

    for (i = 0; i < n; i++) {
        text += strlen(p) + 1u;
        p += strlen(p) + 1u;
    }
    sel_queue_clear(&e->queue);
    e->q_playing = 0;
    if (!queue_reserve(e, n, (uint32_t)text)) {
        emit_queue_changed(e);
        return -1;
    }
    for (i = 0, p = paths; i < n; i++, p += strlen(p) + 1u) {
        (void)sel_queue_insert(&e->queue, SEL_QUEUE_NONE, p, &id);
    }
    emit_queue_changed(e);
    return 0;
}
