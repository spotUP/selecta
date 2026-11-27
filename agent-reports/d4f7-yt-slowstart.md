# d4f7 YOUTUBE SLOW START: persistent resolver re-port (agent a2723ee3, 2026-11-27)

Ledger row: thoughts/spot/todos.md "YOUTUBE SLOW START" (line 14). Design: 2026-11-23-i285g-youtube-video.md section 11.

## Finding

The re-port of ff7b0054 onto the shared yt-dlp layer is already on main: commit 4926d3fa6
"Port the persistent yt-dlp resolver onto the shared yt-dlp layer". No new code needed.

- plugins/shared/source/ytdlp_resolver.py: ff7b0054's script plus "arg" (id or https URL for every yt-dlp site) and the
  "info" spool name for --write-info-json.
- plugins/shared/source/ytdlp.c: ytr_start (lines ~222-300) and the play pipe ask through `nc -U` with one-shot fallback
  (lines ~673-700). Embedded via plugins/shared/CMakeLists.txt (ytdlp_resolver_py.h).
- Crash restart: ytr_start pings on every search (ytdlp_warm_once) and every play; a dead resolver is started again.
- Shutdown: owner-pid poll, 20 min idle, SIGTERM (script); plus CTFIX-D4F7 starter as own process-group child, killed by
  sel_net_kill_children at engine destroy.
- Test: tests/net/youtube_pipe.cmake case 4 (resolver play argv, resolver must not outlive the app).

## Measurement (CLI, video jNQXAC9IVRw, yt-dlp | ffmpeg -c:a flac, no playback)

Script: scratchpad yt/ttfb.py (runs the resolver from the main-branch script, same argv as ytdlp.c).

| run | first FLAC byte | total |
|-----|-----------------|-------|
| one-shot 1 (cold) | 71.36 s | 71.65 s |
| one-shot 2 | 31.96 s | 32.24 s |
| resolver start to socket | 21.60 s | - |
| warm 1 | 9.58 s | 9.72 s |
| warm 2 | 10.32 s | 10.46 s |
| warm 3 | 14.84 s | 15.24 s |

Resolver SIGTERM: rc 0, socket removed. All runs gave the same 1655298 FLAC bytes.

Warm saves ~20 s per play over one-shot today. Absolute times are 2-4x slower than the 2026-11-24 numbers
(one-shot 25 s, warm 3.8-6.3 s), so machine load or network was worse; the 10-15 s warm remainder is network,
extraction and JS challenge, not Python import. The 19 s test video arrives whole before the first byte, so this run says
nothing about streaming (step 1 was closed earlier by agent a09e1e31).

## Not done

- Position counter not running before first audio: not touched (Buffering phase already flows through open_progress, c53b06cb;
  counter change is in the engine, not this pipe path).
- No build (main owns it). Remaining: Mac check of a YouTube play after the combined build.
