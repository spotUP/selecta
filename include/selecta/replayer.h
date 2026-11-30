/* Replayer plugin hooks, stored in the descriptor's PLUGIN_TAGS list under
 * the RP_* tags (design doc section 4). A VOICE replayer owns no clock: the
 * engine scheduler calls tick, the replayer drives sel_voices, the length it
 * returns is in the replayer's own timebase. No float crosses this
 * boundary. */
#ifndef SELECTA_REPLAYER_H
#define SELECTA_REPLAYER_H

#include <selecta/voices.h>

SEL_EXTERN_C_BEGIN

enum sel_rp_kind { SEL_RP_KIND_VOICE = 1, SEL_RP_KIND_RENDER = 2, SEL_RP_KIND_HW = 3 };

enum sel_probe_result { SEL_PROBE_NO = 0, SEL_PROBE_YES = 1, SEL_PROBE_UNSURE = 2 };

/* sel_tick_result.flags */
enum { SEL_TICK_LOOPED = 1, SEL_TICK_ENDED = 2 };

/* A byte stream that is still arriving (I195b), offered only to a replayer that declares SEL_RP_STREAMING. */
typedef struct sel_byte_stream {
    void* ctx;
    /* Copies up to `max` bytes that have already arrived; 0 when none is there yet. Never blocks (it runs on the
     * audio thread during RP_RENDER). */
    size_t (*read)(void* ctx, uint8_t* dst, size_t max);
    /* Like read, but waits for at least one byte; 0 only at the end of the stream or when the stream was
     * cancelled. Only for RP_OPEN (the command thread), never for RP_RENDER. */
    size_t (*read_wait)(void* ctx, uint8_t* dst, size_t max);
    /* 1 once every byte has been read and no more will come (end of stream, error or cancel). */
    int (*ended)(void* ctx);
    /* A stream backed by a local file (I184d) also reports its length and can reposition; a live stream leaves
     * both at 0 / NULL (length unknown, no seek). seek(ctx, 0) restarts at the file's first byte. Returns 1 on
     * success. Only for the command thread (RP_OPEN, RP_SEEK), the same rule as read_wait. */
    uint64_t total;
    int (*seek)(void* ctx, uint64_t pos);
    /* 1 when the bytes come over the network (I725f, HTTP Range): a seek is one new request, but reading is only as
     * fast as the link, so a replayer must not walk the file from the start to find a position. 0 for a local file. */
    int network;
    /* Bytes the stream consumed from the front of the source before the first byte a reader sees (an ID3v2 tag a live
     * stream skipped, sel_live_skip): the first byte read lies at this file offset; seek positions stay absolute. */
    uint64_t origin;
} sel_byte_stream;

/* The whole song in memory. `data` stays valid until RP_CLOSE returns. With `stream` set (SEL_RP_STREAMING
 * replayers only) `data`/`size` are a copy of the first bytes for RP_OPEN, and the song is read from `stream`
 * starting at its byte 0; the file size is unknown and the stream may never end (internet radio). */
typedef struct sel_song_source {
    const uint8_t* data;
    size_t size;
    const char* path; /* may be NULL */
    const sel_byte_stream* stream; /* NULL for a whole file */
} sel_song_source;

typedef struct sel_rp_info {
    uint32_t voice_count;
    uint32_t subsong_count;
    uint32_t default_subsong;
    uint32_t timebase_hz; /* unit of sel_tick_result.length */
} sel_rp_info;

typedef struct sel_tick_result {
    uint32_t length; /* until the next tick, in timebase units */
    uint32_t flags;  /* SEL_TICK_* */
} sel_tick_result;

/* Probe contract (I1078): the engine offers every opened file to every replayer's probe, on the UI thread, so a
 * probe is cheap and bounded. Time is independent of `size` beyond a header window (a few KiB; at most 1 MiB for
 * formats that must parse a whole small module); no scan of the whole buffer (no byte-by-byte signature search, no
 * "find a module anywhere inside"); no allocation proportional to `size`; no I/O. Answer SEL_PROBE_NO as soon as the
 * header window rules the format out. A 50 MB buffer of foreign data must be rejected within milliseconds
 * (tests/engine/replayer_probe_bound_test.c). */
typedef int (*sel_rp_probe_fn)(const uint8_t* data, size_t size, const char* name); /* RP_PROBE */
/* RP_OPEN: returns the replayer state or NULL; fills `info`. */
typedef void* (*sel_rp_open_fn)(const sel_song_source* src, const sel_host* host, sel_rp_info* info);
typedef void (*sel_rp_close_fn)(void* state);                                       /* RP_CLOSE */
/* RP_START: returns 1 on success. `voices` stays valid until close. */
typedef int (*sel_rp_start_fn)(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices);
typedef void (*sel_rp_tick_fn)(void* state, sel_tick_result* out);                  /* RP_TICK */
/* RP_METADATA: SEL_META_* tags, valid until close. */
typedef const sel_tag* (*sel_rp_metadata_fn)(void* state);
/* RP_SCAN_META (I1314): optional, manifest only. SEL_META_* tags for a file the manifest's probe answered YES for,
 * computed from the bytes alone (no module load, no open); NULL = the scan must open the song. `buf` holds strings. */
typedef const sel_tag* (*sel_rp_scan_meta_fn)(const uint8_t* data, size_t size, const char* path, char* buf,
                                              size_t buf_n);

/* RP_STRINGS (I774p): optional. Sample names, instrument names and the song message of the song in `data`, one per
 * line, written NUL-terminated into `buf`; returns the byte count, 0 = none or not loadable. No open, no state. */
typedef size_t (*sel_rp_strings_fn)(const uint8_t* data, size_t size, char* buf, size_t buf_n);

/* RP_RENDER (RENDER kind only; RP_START gets voices = NULL): interleaved
 * stereo int16 at the rate given to RP_START; returns frames written, less
 * than `frames` only at song end. */
typedef uint32_t (*sel_rp_render_fn)(void* state, int16_t* out, uint32_t frames);
/* RP_SEEK: optional. Returns 1 when the replayer seeked natively. */
typedef int (*sel_rp_seek_fn)(void* state, uint32_t ms);
/* RP_POSITION: optional. Fills order/row/pattern; 0 = not reported. */
typedef struct sel_rp_position {
    uint32_t order, row, pattern;
} sel_rp_position;
typedef int (*sel_rp_position_fn)(void* state, sel_rp_position* out);

/* RP_TRACKER_INFO: optional. The pattern layout for one order. `orders` is
 * the length of the order list, `patterns` the number of distinct patterns
 * (0 = the replayer does not know), `rows` the rows of the pattern played at
 * `order`, `channels` its columns. Returns 1 when `order` exists. */
typedef struct sel_rp_tracker_info {
    uint32_t orders, patterns, rows, channels;
} sel_rp_tracker_info;
typedef int (*sel_rp_tracker_info_fn)(void* state, uint32_t order, sel_rp_tracker_info* out);

/* One pattern cell. note: one scale for every adapter, libopenmpt's: 0 = none,
 * 1..120 with C-0 = 1, so a MOD period of 428 is note 61 (C-5) whichever
 * adapter plays it; an adapter whose engine counts differently converts. 254 = note cut, 255 = note off; instrument 0 = none; volume the volume column (0 = none);
 * effect and param as the format stores them (0, 0 = none). */
typedef struct sel_rp_cell {
    uint8_t note, instrument, volume, effect, param;
} sel_rp_cell;

/* RP_TRACKER_CELLS: optional. Writes the cells of `channel` for rows
 * row_lo .. row_hi - 1 of the pattern at `order` into `out` (at most `cap`),
 * in row order; returns how many. A row outside the pattern reads as an empty
 * cell. Like RP_POSITION it runs on the thread that owns the replayer
 * instance (the audio thread between render calls, or the pump thread while
 * the slot is unpublished). */
typedef uint32_t (*sel_rp_tracker_cells_fn)(void* state, uint32_t order, uint32_t channel, uint32_t row_lo,
                                            uint32_t row_hi, sel_rp_cell* out, uint32_t cap);

/* RP_MUTE: optional, RENDER and HW kinds. Mutes (`muted` 1) or unmutes (0) the
 * replayer's channel `channel` (0-based). A RENDER replayer mixes itself and a
 * HW replayer plays on its own clock, so the engine cannot silence a voice in its mixer; this hook is the only way.
 * VOICE-kind replayers need none: the engine mixer skips muted voices. Runs on
 * the audio thread between render calls. */
typedef void (*sel_rp_mute_fn)(void* state, uint32_t channel, uint32_t muted);

/* RP_SET_SPEED: optional, RENDER kind only. Sets the replayer's pitch factor
 * and tempo factor (both Q16, 65536 = 1.0) for PITCH and TEMPO. VOICE-kind
 * replayers need none: the engine scales the mixer step and the tick interval.
 * Runs on the audio thread between render calls. */
typedef void (*sel_rp_set_speed_fn)(void* state, uint32_t pitch_q16, uint32_t tempo_q16);

/* HW kind (I219). RP_START (voices NULL) takes the sound hardware and starts the replayer's own clock; the engine
 * has handed the output over first. RP_HW_PAUSE: `paused` 1 stops the clock and silences the hardware, 0 resumes.
 * RP_HW_RELEASE: stops playback and gives the hardware back; idempotent, and RP_CLOSE releases too. Both run on
 * the audio thread (pause) or the command thread (release), never both at once. */
typedef void (*sel_rp_hw_pause_fn)(void* state, uint32_t paused);
typedef void (*sel_rp_hw_release_fn)(void* state);
/* RP_HW_POLL (I219b): optional. Returns SEL_TICK_LOOPED / SEL_TICK_ENDED when the song wrapped or ended since the
 * last call, else 0. HW slots never tick, so this is their only way to end before max_song_ms. Audio thread. */
typedef uint32_t (*sel_rp_hw_poll_fn)(void* state);
/* RP_HW_LENGTH (I434f): optional, HW kind. Called by the engine after each successful RP_START with the catalogue
 * length (stickers `lengths_ms` of the song key, one entry per subsong, from the HVSC sync) in milliseconds, 0 when
 * the catalogue has none. The replayer answers SEL_TICK_ENDED from RP_HW_POLL once that much play time has passed. */
typedef void (*sel_rp_hw_length_fn)(void* state, uint32_t ms);
/* RP_VIZ_VOICES (I434g): optional, HW kind. The replayer's own scope feed, since a HW slot has no mixer to tap. The engine
 * calls it on the audio thread once per 20 ms visualisation block with `out`, room for `max_voices` rows of `stride`
 * int16 samples (the newest samples last, the rest zero). Returns the voices filled (0..max_voices), 0 when the replayer
 * has no wave to show (the scope then keeps its empty state). */
typedef uint32_t (*sel_rp_viz_voices_fn)(void* state, int16_t* out, uint32_t stride, uint32_t max_voices);
/* RP_VIZ_NOTES (8c4f): optional, RENDER kind. The engine calls it on the audio thread once per 20 ms visualisation block
 * while playing, with room for `max_voices` entries: pitch_q8 = Hz in 24.8 (0 = voice silent), note_on = 1 when a note
 * started since the last call. Returns the voices filled (0..max_voices); the note lanes draw that many. */
typedef uint32_t (*sel_rp_viz_notes_fn)(void* state, uint32_t* pitch_q8, uint8_t* note_on, uint32_t max_voices);
/* RP_VIZ_AHEAD (8c4f): optional, RENDER kind, next to RP_VIZ_NOTES. The upcoming pattern rows for the Voice Lanes lookahead:
 * fills `pitch_q8` (max_rows rows of max_voices entries, Hz 24.8, 0 = no new note) for the rows after the current one,
 * `row_q8` = one row in 1/256 visualisation blocks, `phase_q8` = time already spent in the current row. Returns the
 * rows filled, 0 = no lookahead. Called on the audio thread once per block while playing. */
typedef uint32_t (*sel_rp_viz_ahead_fn)(void* state, uint32_t* pitch_q8, uint32_t max_rows, uint32_t max_voices,
                                        uint32_t* row_q8, uint32_t* phase_q8);
/* RP_VIZ_SID (I434j): optional, HW kind (I1226: RENDER kind too, the libsidplayfp adapter answers it). SID register mirror for the register scope. The engine calls it on the audio
 * thread once per 20 ms visualisation block while playing, with room for `max_chips` rows of SEL_VIZ_SID_REGS bytes in
 * `regs` and 3 envelope levels per chip in `env`. Returns the chips filled (0..max_chips), 0 when there is no mirror. */
typedef uint32_t (*sel_rp_viz_sid_fn)(void* state, uint8_t* regs, uint8_t* env, uint32_t max_chips);
/* RP_SEEKABLE (I434e): optional. 1 = the song can be seeked (the default when the hook is absent), 0 = it cannot, so
 * RP_SEEK returns 0 for every target and the front ends grey the seek bar. Read on the pump thread. */
typedef int (*sel_rp_seekable_fn)(void* state);
/* RP_CFG_APPLIED (MPS-1): optional. Count of starts that applied the replayer's configuration; test sentinel. */
typedef uint32_t (*sel_rp_cfg_applied_fn)(void* state);

#define SEL_RP_COMPANION_NAME_MAX 64 /* bytes incl. NUL of one name a CONTENT_COMPANIONS hook returns */

/* RP_CONTENT_COMPANIONS (I1127b): optional. name: base name of the song (no directory), never NULL. data/size: the
 * first bytes of the song, read-only. data == NULL (size 0) is the claim probe: return 1 when `name` is a format this
 * replayer would read names from, else 0, without looking at any bytes. Otherwise write up to `max` NUL-terminated
 * base names into out[] and return how many. A short `size` (truncated head) means "no names", never a read past
 * data + size. data is borrowed for the call; the hook must be reentrant (job thread and engine thread), does no I/O,
 * writes no globals; `host` is for scratch memory only, freed before return. */
typedef unsigned (*sel_rp_content_companions_fn)(const char* name, const uint8_t* data, size_t size,
                                                 char out[][SEL_RP_COMPANION_NAME_MAX], unsigned max,
                                                 const sel_host* host);

/* RP_SYSFILE (I710ga): optional, one entry per file. A required system file is identified by its sha256, never by
 * its URL or name: any bytes whose sha256 is in SYSFILE_SHA256 are that file. The host stores the checked file as
 * <config dir>/<SYSFILE_NAME>, and before RP_OPEN of a song this replayer claimed it resolves every declared file;
 * when one is missing or fails the check it does not call RP_OPEN, reports the typed reason system_file_missing and
 * fetches the file in the background from SYSFILE_URLS (an I1076 player-pack manifest may add or replace URLs).
 * The replayer reads the stored path with host->config_get(host, "sysfile.<SYSFILE_NAME>", NULL): the full path of
 * the checked file, or NULL when the host has none (an older host, or a host without the contract: the replayer
 * then keeps its own lookup and its RP_OPEN still refuses without the file). The path is valid for the session.
 * NAME, SHA256 and LABEL are required; the registry ignores an entry missing one (or with a bad name or digest) and
 * logs a WARN naming the plugin. Unknown SYSFILE_* tags inside an entry are skipped, so fields can be appended. No
 * API version bump: an older host skips the unknown RP_SYSFILE tag and behaves as before. */

/* One sample of the open song (RP_SAMPLE_GET). `data` points at `length` frames
 * of `channels` interleaved signed PCM, 8-bit (`bits` 8) or 16-bit native
 * endian (`bits` 16), owned by the replayer and valid until the song closes.
 * loop_length 0 = no loop. `rate` is the base rate in Hz (8287 for MOD-family
 * samples, the PAL C-3 rate). `count` is the number of sample slots, numbered
 * 1..count. */
typedef struct sel_rp_sample {
    const void* data;
    uint32_t length, loop_start, loop_length, rate, bits, channels, count;
    const char* name; /* replayer-owned, valid while the song is open (events keep the pointer) */
} sel_rp_sample;

/* RP_SAMPLE_GET: optional. Fills `out` for sample slot `n` (1-based) and
 * returns 1, or returns 0 when the slot is empty or beyond `count`; `out->count`
 * is set on every call. Runs on the thread that owns the replayer instance, like
 * RP_TRACKER_CELLS. */
typedef int (*sel_rp_sample_get_fn)(void* state, uint32_t n, sel_rp_sample* out);

SEL_EXTERN_C_END

#endif /* SELECTA_REPLAYER_H */
