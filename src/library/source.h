/* Sources (design doc 9.1; plan 2026-10-25-m3-library.md Phase 4, I157). Every place music comes from
 * is a sel_source: one C file per source under src/library/sources/. The registry maps a source id to
 * its descriptor; the song key `<source id>:<path>` is the identity of a song across the library. */
#ifndef SELECTA_LIBRARY_SOURCE_H
#define SELECTA_LIBRARY_SOURCE_H

#include "song_key.h"
#include <selecta/host.h>
#include <selecta/source.h>
#include <selecta/tags.h>
#include <stddef.h>
#include <stdint.h>

/* Registry. Registration is by static descriptor; ids are unique. Returns 0 on a duplicate id, a
 * full registry or an id longer than SEL_SOURCE_ID_MAX - 1. */
int sel_source_register(const sel_source* src);
const sel_source* sel_source_find(const char* id);
uint32_t sel_source_count(void);
const sel_source* sel_source_get(uint32_t index);
/* Registers the sources this build ships (local, modland, hippo) and the source plugins. Idempotent. */
void sel_source_register_builtin(void);
/* Hands in the plugin enumeration (sel_registry_count / sel_registry_get) and the host for log lines; the
 * registry walk in sel_source_register_builtin adds every kind 7 plugin. NULL: no plugin sources. */
void sel_source_set_plugins(uint32_t (*count)(void), const sel_tag* (*get)(uint32_t), const sel_host* host);

/* The `local` and `modland` descriptors (sources/local.c, sources/modland.c). */
const sel_source* sel_source_local(void);
const sel_source* sel_source_modland(void);
const sel_source* sel_source_hippo(void);   /* sources/hippo.c, hippoplayer.se playlists */

/* Song key <source id>:<path>. 0 when it does not fit. */
int sel_song_key(const char* source, const char* path, char* out, size_t n);
/* Splits a key at the first ':' into id and path. 0 for a malformed key (no ':', empty id, id too
 * long, buffer too small). Paths may contain ':' (AmigaDOS "Work:Music"). */
/* 1 when `id` is a registered source whose songs live off the machine (every source but "local" and "radio").
 * The one place cache.c and devilbox.c ask, so a new source needs no string literal elsewhere (I211b). */
int sel_source_is_remote(const char* id);
/* I725c: 1 when the source's songs are live streams (SEL_SOURCE_STREAMS), played from its play_url, never cached. */
int sel_source_is_stream(const char* id);
/* I725c: the stream URL of a song key `<id>:<path>` of a streams source, written to out. 1 resolved, 0 the key is
 * not a song of a streams source (out untouched), -1 the source could not resolve it. Counts calls in
 * sel_source_stream_resolves() (sentinel). */
int sel_source_stream_url(const sel_host* host, const char* key, char* out, size_t n);
/* I285g-2: the video URL of a stream-source song ("<source>:<path>") through the source's video_url hook; 1 resolved, 0 none. */
int sel_source_video_url(const sel_host* host, const char* key, uint32_t quality, char* out, size_t n);
/* I285g-5: cancels the video_url lookup of that key's source (kills its helper); safe from any thread. */
void sel_source_video_cancel(const sel_host* host, const char* key);
uint32_t sel_source_stream_resolves(void);
/* I285l: 1 when the song key belongs to a streams source whose play_url starts at "<path>@<seconds>" (SEL_SOURCE_PIPE_SEEK). */
int sel_source_key_pipe_seek(const char* key);
/* I285o3: the extras (chapters) of song key `<id>:<path>` through its source's extras hook. 1 filled, 0 not there yet or
 * the source has no hook. */
int sel_source_extras(const sel_host* host, const char* key, sel_song_extras* out);
/* I1072c: the display name of the streams source a song key `<id>:<path>` belongs to, NULL when it is not one. */
const char* sel_source_stream_name(const char* key);
/* I406 (D-OS-3): runs source `id`'s search (query to sink). Returns the hits delivered, -1 when the source is unknown,
 * has no search or the service cannot be reached. Counts calls in sel_source_search_runs() (sentinel). */
int sel_source_search(const sel_host* host, const char* id, const char* query, sel_search_sink* out);
uint32_t sel_source_search_runs(void);
/* I285k step 2: runs source `id`'s expand hook (the rows of a playlist hit) into `out`. -1 when the source is unknown or has none. */
int sel_source_expand(const sel_host* host, const char* id, const char* path, sel_search_sink* out);
/* I285b: source `id`'s helper counters (the plugin hook SEL_SRC_STATS). 0 when the source is unknown or has none. */
int sel_source_stats(const char* id, uint32_t* runs, const char** state);
/* I406: a song file of a SEL_SOURCE_ZIPPED source (song key `<id>:<path>`) that still is a one-member zip is replaced
 * in place by that member. 1 unpacked, 0 nothing to do (other source, not a zip, several members; the file is
 * untouched, so a second call after a cache hit is harmless), -1 the file could not be rewritten. */
int sel_source_unzip(const sel_host* host, const char* key, const char* file);
/* I725f: 1 when `key` is a song of a streams source flagged SEL_SOURCE_SEEKABLE (its URL answers Range requests). */
int sel_source_key_seekable(const char* key);
int sel_song_key_split(const char* key, char* source, size_t source_n, char* path, size_t path_n);

/* Modland format table (design doc 9.1: one table maps a format name to a replayer across sources). */
typedef struct sel_format_entry {
    const char* name; /* Modland directory name: "Protracker", "Fasttracker 2", ... */
    const char* ext;  /* usual file extension without dot, lower case; "" when none */
} sel_format_entry;
uint32_t sel_format_count(void);
const sel_format_entry* sel_format_get(uint32_t index);
/* Case-insensitive lookups; NULL when unknown. */
const sel_format_entry* sel_format_by_name(const char* name);
const sel_format_entry* sel_format_by_ext(const char* ext);

#endif /* SELECTA_LIBRARY_SOURCE_H */
