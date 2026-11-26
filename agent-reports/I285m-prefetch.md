# I285m prefetch next track

- Branch: worktree-agent-a967d86bea7e5cc39 (branch kept), code commit 9c756341 (base main a0a1ce3b); this report and the ledger row are in the next commit.
- Design: thoughts/shared/designs/2026-11-24-i285m-youtube-prefetch.md (on the branch).
- Status: coded, NOT built, NOT tested (owner go needed for builds).

## Searched / reused
prefetch, preload, next_track, gapless, prewarm. Reused I285z2b `stream_prewarm` / `sel_live_prewarm` (one parked yt-dlp
stream, adopted by OPEN) and I168 `prefetch_sync`. No new mechanism; added gating, once-per-key and cancel.

## Files
- src/engine/engine.c: `pw_key` field, `pw_sync()` (PREWARM_LEAD_MS 90 s window, once per key, cancel on next-entry change),
  called from `prefetch_sync` in place of the per-tick `stream_prewarm`.
- src/library/stream_open.c/.h: `sel_live_prewarm_cancel(url)` + Amiga no-op stub.
- plugins/sources/youtube/youtube.c: spool cleanup keeps the 3 newest other files (prewarm deleted the current song's .part).
- tests/net/youtube_prefetch.cmake + tests/CMakeLists.txt: ctest `youtube-prefetch` (fake yt-dlp, no network).

## Commands
- Build: `~/.claude/bin/buildq --purpose "musicplayer-4e: I285m prefetch" -- nice -n 19 cmake --build build/host -- -j3`
- Tests: `nice -n 19 ctest --test-dir build/host -R 'youtube-(prefetch|pipe)' -j2`

## Unverified
- Compiles (not built).
- Test assumptions: `QUEUE_ADD <youtu.be url>` + `PLAY` starts queue play (q_playing set); entry ids 1 and 2 (`QUEUE_REMOVE 2`);
  `OPTION max_song_ms 20000` syntax; STATUS prints `prewarm_hits=1` after NEXT. Fix the script if any is wrong.
- Gapless `prepare_next` adopts the parked stream before pw_sync sees the new next entry (pump order prepare_next then
  prefetch_sync suggests yes).
- 90 s window on a long song not tested (fixture too short).
- Pause over 150 s: parked stream ages out, cold start (shortcut comment in code).
- Amiga: not applicable (relay http url, prewarm stubs).
