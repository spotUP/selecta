---
date: 2026-11-24
row: I285m prefetch next track
status: coded, not built
---

# I285m: prefetch the next YouTube track

## What already existed (searched: prefetch, preload, next_track, gapless, prewarm)

- I168 `prefetch_sync` (src/engine/engine.c): runs every pump tick; downloads the next remote queue file into the cache.
- I285z2b `stream_prewarm` + `sel_live_prewarm` / `sel_live_take_prewarm` (src/library/stream_open.c): parks one pre-opened
  `pipe:` stream (yt-dlp) keyed by url, ages out after 150 s; OPEN (`net_station`) adopts it.
- `prepare_next` (gapless): opens the next slot about 2 s plus crossfade before the end, only when the end is known.

So the mechanism was reused, not rebuilt. Gaps found in I285z2b:

1. `stream_prewarm` ran every pump tick: `net_station` and `yt_play_url` (bumps `g_runs`) per tick, also for non-stream entries.
2. It prewarmed at song start, so on a song longer than 150 s the parked stream aged out and yt-dlp ran again.
3. When the next entry changed to a non-stream entry or vanished, the parked helper kept running until it aged out.
4. The next song's pipe command deleted every other spool file, including the current song's `.part`, so the current song
   was never spooled and a seek restarted yt-dlp.

## Hook

`pw_sync(e, next)` in engine.c, called from `prefetch_sync` where `stream_prewarm` was called. Engine field `pw_key` holds
the queue key already prewarmed.

- Only while PLAYING with a current slot. Paused, stopped or opening: nothing changes (an OPEN may be about to adopt the
  parked stream).
- Window: end = min(duration_ms, max_song_ms when set). Prewarm when end is unknown, or when end - position <= 90 s
  (`PREWARM_LEAD_MS`, below the 150 s park limit minus a resolve of up to ~20 s).
- Prewarm once per key: `pw_key` records it, also for non-stream keys.

## Cancel rules

- Skip / queue edit / repeat change: the next key differs from `pw_key`; the url of `pw_key` is recomputed and
  `sel_live_prewarm_cancel(url)` drops the parked stream only if it is that url (a search-pin prewarm survives).
- Adopted by the switch: the cancel finds nothing parked, no-op.
- Quit: `sel_engine_destroy` already calls `sel_live_prewarm_clear`.
- STOP: the parked stream has no cancel generation on purpose (I285z2b); it ages out at 150 s.
- Known limit: a pause longer than 150 s lets the parked stream age out and it is not reopened (cold start at the switch).

## Memory and temp files

- At most one parked helper (unchanged): one yt-dlp (+ ffmpeg) process and one stream ring (SEL_STREAM_RING).
- Spool: the pipe command now keeps its own file plus the 3 newest other files (`ls -t | tail -n +4`), not zero, so the
  current song keeps spooling while the next is prewarmed. Worst case about 4 FLAC files (about 30 MB each for 4 min at
  compression level 0) in `$TMPDIR/selecta-yt-spool-<uid>`, still emptied at exit.

## Amiga

Not applicable. Amiga plays YouTube through the I285i relay (http url, not `pipe:`) and the prewarm functions are no-op
stubs there (`sel_live_prewarm_cancel` stub added). A follow-up could ask the relay to resolve the next id server-side.

## Test

tests/net/youtube_prefetch.cmake (ctest `youtube-prefetch`), fake yt-dlp on PATH, no network:
1. queue a, b, max_song_ms 20000: b's helper runs exactly once, NEXT gives `prewarm_hits=1`;
2. silent b helper; `QUEUE_REMOVE 2` kills its child.
Not covered: the 90 s window delay on a long song (needs a fixture longer than 90 s).
