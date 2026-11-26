# I285g-5-mac: YouTube on Mac beach balls, shows cover instead of video

Design doc: thoughts/shared/designs/2026-11-23-i285g-youtube-video.md (video surfaces).

## Cause (measured)

`sample 28791 3` on Johan's running Selecta (build of e8309c9d), during a YouTube song change:

- About 574 of 1340 main-thread samples (about 43%) were in `-[AVPlayerItem currentTime]` -> `_pthread_mutex_firstfit_lock_wait`, called from `sel_video_frame`.
- Callers: `draw_nowplaying -> video_draw` (desktop_ui.c:14290 / 14580, the cover square), `draw_nowplaying -> viz_draw_area -> video_draw` (desktop_ui.c:8041) and `viz_tick -> viz_draw_area -> video_draw` (desktop_ui.c:14379, the Video visualizer).
- At the same time, the `com.apple.coremedia.player.async` queue was in `VMC2Invalidate` / `VMC2WaitUntilCompletelyStopped`.

Mechanism: the old plugins/ui/desktop/macos/video_av.m made its AVPlayerItemVideoOutput at the drawn rect size (`attach_output`). When two surfaces of different sizes drew video in the same frame (cover square plus visualizer or strip), each call saw a size mismatch. The call then removed and re-added the output. Every re-attach invalidated the video chain on the player queue, and the UI thread's `currentTime` waited on that lock. That wait is the beach ball. Audio keeps playing because the engine runs on its own thread.

Cover instead of video: the same size check dropped `last` and returned 0, so `video_draw` fell back to the cover. So "only cover" in the Video visualizer happens whenever a second surface draws video as well. It is not specific to the first song.

Long still image: drift seeks were issued every frame with no guard. Each new seek cancelled the previous one, so a remote item kept refetching. This is a likely cause from reading the code. It was not measured separately.

## Fix (plugins/ui/desktop/macos/video_av.m)

- One output at the video's own size (BGRA only, no size keys), added to the item before the AVPlayer is made. `vImageScale_ARGB8888` scales the native frame to each rect, so every surface gets frames from one output. `attach_output` and `out_w`/`out_h` are removed.
- The drift check reads `[output itemTimeForHostTime:CACurrentMediaTime()]` (the output timebase) instead of `-[AVPlayerItem currentTime]`, so it does not take the player-queue lock.
- One seek in flight at a time (`seeking` flag, cleared in the completion handler only if the player is still the same one). While playing, the seek target adds the time the previous seek took (`seek_lead_ms`, capped at 5 s), so the seek does not land behind the clock and trigger another seek.
- `dropLocked` runs `pause` plus `replaceCurrentItemWithPlayerItem:nil` on a utility queue, not on the UI thread and not under the lock.
- plugins/ui/desktop/CMakeLists.txt:236 links `-framework Accelerate`.

## Tests

- New: tests/video_av_test.c, ctest `video-av-sizes` (APPLE only, needs ffmpeg). It makes a 4 s H.264 clip, then feeds 192x108 and 64x36 surfaces in the same loop. Pass needs at least 10 frames for each size and no single call above 100 ms.
- Existing: ctest `youtube-video` (engine side, not changed).
- `xcrun clang -fsyntax-only` passes with no warnings on video_av.m (-fobjc-arc -Wall -Wextra) and on video_av_test.c. Nothing was built and no test was run (disk under 2 GB, builds gated by Johan).

## Unverified

- The build and both ctests (not run).
- The live Mac check: no beach ball on song change, and both the Video visualizer and the cover square show video.
- Which second surface draws video in Visual layout (Cmd-4) next to the visualizer: cover square or strip. Either one triggered the size mismatch.
- The seek-loop theory for the long still image (from reading the code, not sampled).
- Risk noted but not changed: the yt-dlp pipe in `yt_video_url` (plugins/sources/youtube/youtube.c:404) is not O_CLOEXEC, so another child could inherit it and hold EOF open. Not measured.
