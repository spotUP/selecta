/* URL and pipe song sources for OPEN (I195, T94). An http(s) URL is downloaded through the one HTTP client
 * (net/http.c, honouring SELECTA_NET_ALLOW/MAP and the thread's sel_net_set_cancel flag); `pipe:<command>` runs the
 * command on the desktop and reads its standard output. On the Amiga `PIPE:` is an AmigaDOS device, so it is NOT a
 * stream path here: it goes through the ordinary file path (fopen). */
#ifndef SELECTA_LIBRARY_STREAM_OPEN_H
#define SELECTA_LIBRARY_STREAM_OPEN_H

#include <selecta/host.h>

#include <stddef.h>
#include <stdint.h>

int sel_stream_is_url(const char* path);
int sel_stream_is_pipe(const char* path); /* desktop `pipe:<cmd>` only; always 0 on the Amiga */

/* The whole stream in host memory (mem_free to release), size in *size; NULL on failure or a non-2xx status.
 * Counters below move on each call (the test reads them). */
uint8_t* sel_stream_read(const sel_host* host, const char* path, size_t* size);

int sel_stream_status(void); /* HTTP status of the last sel_stream_read, 0 when no response came (I195g) */
uint32_t sel_stream_bytes(void);  /* bytes delivered by the last successful read */
uint32_t sel_stream_reads(void);  /* successful reads */

/* Playlist URLs (I725a): an http(s) URL whose path ends in .pls or .m3u names a list of stream URLs, not audio. It is
 * fetched through the same client as every other URL, parsed by the playlist codecs (playlist/), and the first
 * http(s) entry becomes `out`. Returns 1 resolved, 0 when `url` is no playlist URL (out untouched), -1 when the
 * list could not be fetched or holds no http(s) entry. */
int sel_stream_resolve(const sel_host* host, const char* url, char* out, size_t cap);
uint32_t sel_stream_resolves(void); /* playlist URLs resolved (sentinel, I725a) */

/* Live streams (I195b): an http(s) URL played while it downloads. A download thread feeds a bounded byte ring
 * (SEL_STREAM_RING bytes, so an endless radio stream holds no more than that); the reader never blocks except in
 * the pump-side waits below. The thread honours sel_net_set_cancel through its own stop flag, so sel_live_close
 * ends the download within one poll slice. Desktop only: the Amiga build has no download thread until its sockets
 * come with I199, sel_live_open returns NULL there and OPEN reads the whole file as before. */
#include <selecta/replayer.h>

typedef struct sel_live sel_live;

#define SEL_STREAM_HEAD 16384u /* bytes handed to the format probe before the rest has arrived */

#define SEL_ID3_PROBE_ROOM 4096u /* frame bytes the MP3 probe needs behind an ID3v2 tag (minimp3 adapter rp_probe) */

/* Length of the ID3v2 tag at the start of h[0..n) (header, body and footer), 0 when there is none; the first 10 bytes
 * are enough. Shared by the file head sizing (sel_stream_head_want) and the live skip (sel_live_skip). */
size_t sel_id3v2_len(const uint8_t* h, size_t n);
/* Head size the file probe needs from bytes h[0..n): SEL_STREAM_HEAD, or the whole ID3v2 tag plus SEL_STREAM_HEAD,
 * capped at `cap` and at `size` (0 = unknown). */
size_t sel_stream_head_want(const uint8_t* h, size_t n, uint64_t size, size_t cap);

/* Starts the download. `gen`/`start` (the engine's cancel generation) end the head wait below when a newer
 * STOP or OPEN arrives. NULL when streaming is not available or the thread did not start. */
sel_live* sel_live_open(const sel_host* host, const char* url, const volatile unsigned* gen, unsigned start);
/* Seekable stream (I725f): like sel_live_open for a server that answers HTTP Range. A HEAD request gives the byte
 * length (the view's `total`); the view's `seek` cancels the running download and starts a new one with
 * `Range: bytes=<pos>-`, returning once the first window of the new response arrived. NULL when the server gives no
 * length or the thread did not start; the caller then falls back to sel_live_open. */
/* I285z2b: park one `pipe:` stream opened early (no cancel generation). sel_live_take_prewarm returns it, bound to `gen`/`start`, when `url`
 * is the parked one and its helper has not failed or aged out (150 s); NULL otherwise (the caller opens normally). Amiga: no-ops. */
void sel_live_prewarm(const sel_host* host, const char* url, unsigned now_ms);
sel_live* sel_live_take_prewarm(const char* url, const volatile unsigned* gen, unsigned start, unsigned now_ms);
void sel_live_prewarm_clear(void);
void sel_live_prewarm_cancel(const char* url); /* I285m: drops the parked stream only when it is `url` */
sel_live* sel_live_open_seekable(const sel_host* host, const char* url, const volatile unsigned* gen, unsigned start);
/* Waits until `want` bytes arrived or the stream ended, then copies up to `want` of the first bytes WITHOUT
 * consuming them (*n = how many). Returns 0 when the download failed before any byte or the wait was cancelled. */
int sel_live_head(sel_live* s, uint8_t* dst, size_t want, size_t* n);
/* I1080: consumes the first `n` bytes (an ID3v2 tag, which can be far longer than the ring) as they arrive, so the ring
 * never holds them; the view's `origin` grows by n and the next head starts behind them. Cancel-aware. Returns 0 when
 * the stream ended or was cancelled first. Call before any reader consumed a byte. */
int sel_live_skip(sel_live* s, size_t n);
/* The consumer view handed to a SEL_RP_STREAMING replayer; valid until sel_live_close. */
const sel_byte_stream* sel_live_source(sel_live* s);
/* Reads the rest of the stream into one host buffer (the replayer cannot stream): memory grows with the file,
 * capped like sel_stream_read. NULL on failure, and at once for a radio stream (sel_http_res.radio, I1029): its
 * body has no end, so only a streaming replayer can play it. Call after sel_live_head returned bytes. */
uint8_t* sel_live_drain(sel_live* s, size_t* size);
/* I1031: the URL is a station of a streams source (radio-browser). Such a response with no Content-Length and an audio
 * content type is endless even without ICY marks, so sel_live_drain fails at once. Files from other sources are never
 * marked, so a chunked module download still drains. Call before sel_live_drain. */
void sel_live_mark_station(sel_live* s);
/* Sentinel: records bytes received so far and whether the download had finished, at the first audio frame. */
void sel_live_note_audio(sel_live* s);
void sel_live_close(sel_live* s);

/* Stream-to-disk (F36, I196): sel_live_open plus a record sink tapping the download. Every byte the socket delivers
 * is appended to `path` (the raw stream, no re-encode) before it enters the ring, from the download thread, so
 * recording needs no second connection and does not depend on the reader keeping up. `limit` stops recording after
 * that many bytes (0 = until the stream ends). The file is closed by sel_live_close, which every cancel, STOP and
 * exit path reaches, so it is always a complete prefix of the stream. NULL when the file cannot be created. */
sel_live* sel_live_open_record(const sel_host* host, const char* url, const volatile unsigned* gen, unsigned start,
                               const char* path, unsigned long limit);
/* Directory mode (I196c): `dir` is created when missing; the first body byte opens "<dir>/<name>.<ext>" (name:
 * the URL's file name until the stream's first title arrives, then the title), and every later ICY title change
 * starts another file named by the title (sel_record_name, so an existing file is never overwritten). MP3 files
 * of an ICY stream begin with a SEL_RECORD_ID3_SIZE ID3v2 block holding the title. */
sel_live* sel_live_open_record_dir(const sel_host* host, const char* url, const volatile unsigned* gen, unsigned start,
                                   const char* dir);
/* ICY (I196a): the last StreamTitle the server sent, copied to dst; 0 when none yet. Metadata blocks are removed
 * from the audio the decoder and the record file see. */
int sel_live_title(const sel_live* s, char* dst, size_t cap);
unsigned long sel_live_recorded(const sel_live* s); /* bytes written to the record file so far */
int sel_live_finished(const sel_live* s);           /* download ended (all bytes in, or failed) */
int sel_live_status(const sel_live* s);             /* HTTP status once the download ended, else 0 (I195g); SEL_LIVE_PIPE_FAILED after a failed pipe */
#define SEL_LIVE_PIPE_FAILED (-2) /* I285h: a `pipe:` live source's helper exited with an error (or could not start) */
int sel_live_failed(const sel_live* s);             /* ended without a 2xx body */
/* Discards up to `max` buffered bytes (a recorder has no decoder reading the ring); returns how many. */
size_t sel_live_discard(sel_live* s, size_t max);

uint32_t sel_stream_prewarm_hits(void); /* plays that adopted a prewarmed stream (I285z2b) */
uint32_t sel_stream_live_opens(void);   /* streams started */
uint32_t sel_stream_audio_bytes(void);  /* bytes received when the first audio frame was rendered (last stream) */
uint32_t sel_stream_audio_done(void);   /* 1 when the download had already finished at that moment */
uint32_t sel_stream_received(void);
uint32_t sel_stream_recorded_total(void); /* bytes in the record file of the last closed stream */
uint32_t sel_stream_record_files(void); /* record files created (directory mode) */
uint32_t sel_stream_record_taps(void);  /* sink calls that wrote to a record file (sentinel, T94) */     /* bytes received by the last closed stream */

/* File-backed stream (I184d): a local song of a SEL_RP_STREAMING replayer is read from disk in pieces instead of
 * being loaded whole (MP3 and Ogg can be several MB; the 68k tier cannot hold them plus the decoder). Same
 * sel_byte_stream as a live download, plus the file length (view.total) and seek. *head receives (host memory, the caller
 * frees it) the first *headn bytes for the probe: SEL_STREAM_HEAD, or the whole ID3v2 tag plus that when the file starts
 * with one; the stream then starts again at byte 0. NULL when the file is unreadable or empty.
 * The counters are process wide sentinels: opens, and every byte read from such files (head reads included). */
typedef struct sel_file_stream sel_file_stream;
sel_file_stream* sel_file_stream_open(const sel_host* host, const char* path, uint8_t** head, size_t* headn);
const sel_byte_stream* sel_file_stream_source(sel_file_stream* s);
uint64_t sel_file_stream_size(const sel_file_stream* s);
/* Reads the whole file into one host buffer (the replayer cannot stream), NUL-terminated. NULL on failure. The
 * stream stays open; the caller still closes it. */
uint8_t* sel_file_stream_drain(sel_file_stream* s, size_t* size);
void sel_file_stream_close(sel_file_stream* s);
uint32_t sel_file_stream_opens(void);
uint32_t sel_file_stream_bytes_read(void);

#endif
