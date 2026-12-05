/* Shared yt-dlp runner of the yt-dlp source plugins (I285p-P1, design 2026-11-24-i285p-ytdlp-sites section 2.2): helper spawn
 * under a wall-clock alarm, login flag, flat JSON entry reader, playlist import and the play pipe (yt-dlp -> ffmpeg FLAC with a
 * spool). Extracted from plugins/sources/youtube/youtube.c without behaviour change. Runs only on the desktop (popen, a POSIX shell); on the Amiga popen fails at once (I285i relay).
 * Static library: each plugin module carries its own copy, so the run counter and state are per source. */
#ifndef SELECTA_SHARED_YTDLP_H
#define SELECTA_SHARED_YTDLP_H

#include <selecta/host.h>
#include <selecta/source.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* A GUI started from Finder or a launcher has PATH=/usr/bin:/bin, without the Homebrew dirs where yt-dlp lives (I285c): append them,
 * after PATH so a system yt-dlp still wins; SELECTA_YTDLP_DIRS replaces the list (tests). Exit 127 when yt-dlp is absent. */
#define YTDLP_PATH_SETUP \
    "PATH=\"$PATH:${SELECTA_YTDLP_DIRS-/opt/homebrew/bin:/usr/local/bin}\"; export PATH; command -v yt-dlp >/dev/null 2>&1 || exit 127; "

/* One yt-dlp site (a row of the site table, design section 2.3). */
typedef struct ytdlp_site {
    const char* id;     /* source id: prefix of the stderr line and of the spool file name */
    const char* format; /* format label of a song row ("YouTube") */
    /* the trust boundary: 1 only for a path whose every byte may sit inside single quotes in a shell string */
    int (*path_ok)(const char* path);
    /* yt-dlp's argument for a valid path (YouTube: the bare id; other sites: the page URL); 0 when it does not fit */
    int (*play_arg)(const char* path, char* out, size_t n);
    void (*tidy)(char* title, char* artist); /* row title cleanup, or NULL */
    /* I285p-P2, other sites: NULL (YouTube: the row path is the entry's id) or the row path taken from the entry's webpage_url / url
     * (soundcloud.com/<user>/<track>); 0 skips the entry. Also the inverse of the site's url(), so a pasted link and a hit agree. */
    int (*entry_path)(const char* url, char* path, size_t n);
    /* 1: rows go out through row_ext with album and duration, the title prefers `track`, the artist prefers `artist` (design section 4) */
    int ext;
    /* optional (I285p-P3): sites whose flat entry id is not the song path derive the path from the entry's "url" instead;
     * 0 = skip the entry. NULL for YouTube and the sites whose id is the path. */
    int (*from_url)(const char* url, char* path, size_t n);
} ytdlp_site;

/* Appends `s` single-quoted to cmd (a quote inside becomes '\''). 0 when it does not fit. */
int ytdlp_quote(char* cmd, size_t n, const char* s);
/* Control characters to spaces, in place. */
void ytdlp_clean(char* s);
/* `--cookies-from-browser <b> ` for pref sources.youtube_login = safari|chrome|firefox, else "" (I285q). */
const char* ytdlp_login_flag(const sel_host* host);
/* The shell command ytdlp_open runs (`yt-dlp <flags> <arg>` under a 60 s alarm, stderr dropped) into cmd; 0 when it does not fit.
 * Counts a run. For a caller that spawns the helper itself to kill it (I285g-5). */
int ytdlp_command(const sel_host* host, const char* flags, const char* arg, char* cmd, size_t n);
/* A helper's wait status (pclose / waitpid) plus state: 1 on success, else 0 and the ytdlp_close stderr line. */
int ytdlp_status(int st, const char* what, const char* tag);
/* Runs `yt-dlp <flags> <arg>` under a 60 s alarm and returns its stdout (close with ytdlp_close). Counts a run. */
FILE* ytdlp_open(const sel_host* host, const char* flags, const char* arg);
/* I285p-P6: `--dump-single-json --flat-playlist <arg>` (a page URL or the site's search term) through the warm resolver's "json" op,
 * else the one-shot ytdlp_open runs. Close with ytdlp_close. */
FILE* ytdlp_open_json(const sel_host* host, const ytdlp_site* site, const char* arg);
#ifdef __amigaos__
#define ytdlp_popen(cmd) ((void)(cmd), (FILE*)NULL) /* no helper children on the Amiga (I285i) */
#define ytdlp_pclose(f) ((void)(f), -1)
#else
/* popen(cmd, "r") whose child leads its own process group, so engine destroy can kill it and its grandchildren (CTFIX-D4F7).
 * Close with ytdlp_pclose (returns the wait status). */
FILE* ytdlp_popen(const char* cmd);
int ytdlp_pclose(FILE* f);
#endif
/* pclose plus state: 1 on success; on failure 0 and one stderr line "<tag>: yt-dlp <what> failed (...)". */
int ytdlp_close(FILE* f, const char* what, const char* tag);
/* One background `--simulate` per process to warm yt-dlp's caches (I285z2b); skipped under SELECTA_YTDLP_DIRS. */
void ytdlp_warm_once(void);
/* The stats hook pair: helper runs and the last outcome (idle, ok, missing, failed). */
void ytdlp_stats(uint32_t* runs, const char** state);
/* Reads {"entries":[..]} and sends the entries whose id passes site->path_ok as rows; returns the row count. */
int ytdlp_read_entries(FILE* f, sel_search_sink* sink, const ytdlp_site* site);
/* The `pipe:` command that plays path ("<path>" or "<path>@<seconds>", a seek); 0 when the path is refused or out is short. */
int ytdlp_play_url(const sel_host* host, const ytdlp_site* site, const char* path, char* out, size_t n);
/* I285o3: the chapters of the info JSON the play pipe wrote for `path`; 1 read, 0 not there yet. */
int ytdlp_extras(const ytdlp_site* site, const char* path, sel_song_extras* out);
/* Playlist import: `yt-dlp --flat-playlist --dump-single-json <url>`; the row count, -1 when the helper fails. */
int ytdlp_expand(const sel_host* host, const ytdlp_site* site, const char* url, sel_search_sink* sink);

/* I285p-P8, host relay client (design 2026-11-24-i285p-ytdlp-sites sections 6, 7). The relay answers
 * "<relay>/s/<source>/<percent-encoded path>.mp3?key=<k>[&start=N]" and "<relay>/s/<source>/search?key=<k>&q=<query>". */
/* "http://<host>:<port>" of the relay: pref sources.ytdlp_relay, else the old sources.youtube_relay; NULL when unset. */
const char* ytdlp_relay_url(const sel_host* host);
/* The relay play URL of `path` ("<path>" or "<path>@<seconds>") of `source`; 0 when it does not fit. */
int ytdlp_relay_play_url(const sel_host* host, const char* relay, const char* source, const char* path, char* out, size_t n);
/* Search through the relay (one TSV line per hit); the row count, -1 on failure. */
int ytdlp_relay_search(const sel_host* host, const char* source, const char* query, sel_search_sink* out);

#endif
