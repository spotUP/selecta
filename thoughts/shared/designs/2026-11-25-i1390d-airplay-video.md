---
date: 2026-11-25
topic: Selecta TV screen as AirPlay video to the Apple TV, no Extended display, screensaver off (I1390d)
tags: [airplay, apple-tv, tv-screen, hls, avfoundation, mac, I1390d, I1390b]
status: final
row: I1390d
extends: thoughts/shared/designs/2026-11-25-i1390b-tv-screen.md (section 2 option B, section 3 sync)
---

# Selecta TV screen as AirPlay video (I1390d)

Johan 2026-11-25: "surely there must be a way to disable the screensaver on the apple tv when we play on it? extended display
should not be needed", and chose "Build AirPlay video". Goal: the TV page (I1390b1: big cover / Demozoo shot, title, artist,
progress, scope band, pattern band) plays on the Apple TV as AirPlay video, started from Selecta, with no "Use As Separate
Display" and with the Apple TV screensaver kept off for as long as Selecta plays.

Why video fixes the screensaver: tvOS keeps the screen awake while a video plays; AirPlay audio sessions (today's route,
I1390a) do not count as video, so the screensaver starts. UNVERIFIED on Johan's tvOS version; row d1 proves it first.

## 1. Which public macOS API sends app-made video to an AirPlay receiver

Evidence: macOS SDK headers (`xcrun --show-sdk-path` = Xcode MacOSX.sdk), read 2026-11-25.

| Candidate | macOS evidence | Verdict |
|---|---|---|
| **AVPlayer + `allowsExternalPlayback` + AVRoutePickerView with `player` set, playing a live HLS stream Selecta writes and serves on the LAN** | `AVPlayer.h:564` `allowsExternalPlayback` `API_AVAILABLE(macos(10.11))`; `:567` `externalPlaybackActive` `macos(10.11)`. `AVRoutePickerView.h:96` `@property player` `API_AVAILABLE(macos(10.15)) API_UNAVAILABLE(ios, tvos...)`: a macOS-only hook that routes that player's playback. This is the path QuickTime Player and Safari use for "AirPlay video" on the Mac (the TV plays the stream itself, the Mac display is not mirrored). | **Chosen.** Only public macOS path. |
| AVSampleBufferDisplayLayer / AVSampleBufferVideoRenderer on the existing synchronizer | No external-playback or AirPlay property in `AVSampleBufferDisplayLayer.h` or `AVSampleBufferVideoRenderer.h` (only "outputObscuredDueToInsufficientExternalProtection", an HDCP flag). grep `externalPlayback` over AVFoundation + AVKit headers hits `AVPlayer.h` only. | Reject: renders locally only. |
| AVPlayer + AVComposition / custom `AVVideoCompositing` | A composition needs a source asset and composites on the sender; with external playback the receiver fetches and decodes the item URL itself, so a sender-side compositor has nothing to run on (UNVERIFIED; no header states it either way). Live, open-ended app frames do not fit an asset model. | Reject. |
| AVPlayer fed by `AVAssetResourceLoader` (custom URL scheme, no server) | `AVAssetResourceLoader.h:49`: the delegate is for FairPlay keys, generated master playlists and auth, "but not to load media data for playback". The Apple TV cannot fetch a custom scheme. | Reject for media; a real HTTP URL is required. |
| HLS served on `localhost` / `127.0.0.1` | The receiver fetches the URL; on the Apple TV, localhost is the Apple TV. | Reject: serve on the LAN address (same as Chromecast, `plugins/shared/cast/cast_http.h`). |
| ScreenCaptureKit / mirroring | Mirrors a whole display; that is the Extended/Mirror display mode Johan wants to avoid. | Reject. |
| Own AirPlay video protocol | Needs HAP pairing + FairPlay (design I1390b section 2, option E). | Reject on Mac. |

Encoder and segmenter: **AVAssetWriter in HLS segment mode** (`AVAssetWriter.h:635` `preferredOutputSegmentInterval`,
`:647` `initialSegmentStartTime`, `:664` `outputFileTypeProfile = AVFileTypeProfileMPEG4AppleHLS`, all `macos(11.0)`; the
delegate `assetWriter:didOutputSegmentData:segmentType:segmentReport:` hands each fMP4 init and media segment to Selecta in
memory). It runs VideoToolbox H.264 and the AAC encoder inside one public call, so Selecta writes no VTCompressionSession
code, no AudioConverter code and no muxer; only the m3u8 text (a few lines) and the HTTP serving are Selecta's.
With `preferredOutputSegmentInterval = kCMTimeIndefinite` Selecta calls `flushSegment` itself, so segment length is ours
(1 s target).

Audio must travel inside the same stream: the AVPlayer item is what plays on the Apple TV, and the receiver keeps its own
audio and video in sync. A second AirPlay session (today's app-route audio renderer, `coreaudio_av.m`) to the same Apple TV
at the same time is expected to conflict or drift (UNVERIFIED, d1 measures it once). So in stream mode the audio renderer is
off and the PCM goes into the stream.

Latency: plain live HLS clients start at least 3 target durations behind the live edge (HLS spec HOLD-BACK). With 1 s
segments: about 3-4 s from Selecta's mix to the TV speakers (UNVERIFIED; d1 measures). Low-Latency HLS (partial segments,
blocking playlist reload, tvOS 14+) could bring it near 1 s; it is a later row only if 3-4 s hurts (decision 3).

## 2. Audio

| | In-stream audio (chosen) | System AirPlay audio + video-only stream |
|---|---|---|
| Sync picture vs sound | the receiver syncs them; Selecta stamps both with one clock | two AirPlay sessions with unknown buffers; needs a measured offset that drifts |
| Feasible at all | yes, one AVPlayer item | likely not: both sessions target one receiver (UNVERIFIED) |
| Quality | AAC 256 kbit/s by default; ALAC in fMP4 HLS is listed in Apple's HLS authoring spec, whether AVAssetWriter writes it in HLS segment mode is UNVERIFIED (d1 tries it) | today's lossless PCM route |
| Pause / seek / next on the TV | heard after the stream latency L (3-4 s) | about the route buffer (2 s, CA_AV_AHEAD_MS) |

Latency budget (Mac to TV speakers): engine queue-ahead q (200 ms, the AV pump's own pacing) + segment fill (up to 1 s) +
client hold-back (3 s) + Wi-Fi/receiver buffer (UNVERIFIED). Target: L <= 4 s, measured in d1, reported by the output.

How the scopes stay in sync:
- On the TV: each video frame is drawn from the engine state of the audio the output has just pulled (TV tap delay = q only,
  not the full L), and stamped with that audio's PTS. Both go into the same segment; the receiver plays them together. The
  sync is structural, no calibration.
- On the Mac window: the output reports L as its latency (OUT_LATENCY_QUERY); the existing I1042 viz delay (`engine.c:13000`,
  max 5 s, `viz.h:76`) holds the Mac scopes and pattern rows back by L so they follow the sound the room hears. L above 5 s
  clips (risk 4).
- Pause: the stream keeps running (silence + the paused TV page), so the Apple TV never stalls, never shows a spinner and the
  screensaver stays off.

## 3. Architecture in this codebase

```
 UI thread (desktop_ui.c tv_tick, existing)            output pump thread (coreaudio.c, existing AV pump pacing)
   draw_tvpage -> TV canvas (tv.resolution, tv.fps)       sel_pcm_pull -> PCM, PTS = frames pulled / rate
   sel_engine_tv_frame(engine, canvas) --- engine ---->   OUT_VIDEO_FRAME hook (copy into CVPixelBuffer, stamp
                                                           with newest audio PTS)
                                                         tv_stream.m: AVAssetWriter (H.264 + AAC, fMP4 HLS)
                                                           delegate -> segments -> hls_live ring (last 6)
                                                         cast_http (extended): GET /<token>/live.m3u8, init.mp4, sN.m4s
 UI: route_picker.m second AVRoutePickerView,  <-------  OUT_STREAM_URL hook: http://<LAN ip>:<port>/<token>/live.m3u8
     AVPlayer(url).allowsExternalPlayback, picker.player = it; Apple TV fetches the URL over the LAN
```

Where things live and why:
- Frames: the TV page already draws offscreen into its own canvas in `tv_tick` (`desktop_ui.c:8399-8458`, I1390b3). Stream
  mode reuses it unchanged; only the destination changes (window, stream, or both). No new renderer.
- Audio + encoder + segments: in the CoreAudio output plugin, because it owns the PCM and the pacing. New output device uid
  `selecta:airplay-video` next to `SEL_OUT_DEVICE_AIRPLAY_ROUTE` (`include/selecta/output.h:39`); in that mode the pump paces on
  the host clock (no local renderer) and feeds `tv_stream.m` instead of `coreaudio_av.m`.
- Frames cross from the UI plugin to the output plugin through the engine (RULES 1 and 3: plugins only see `include/selecta`):
  a new output hook `OUT_VIDEO_FRAME` and a new engine call `sel_engine_tv_frame`; the engine forwards when the open output has
  the hook, else does nothing. A second hook `OUT_STREAM_URL` gives the UI the URL. Tag-list hooks, so older outputs skip them.
- Engine TV tap (I1390b2): when the output has `OUT_VIDEO_FRAME`, the TV delay is the pull queue q, not out_latency minus
  `tv.video_latency_ms` (one line in the engine's delay set, `engine.c:13000` area).
- HTTP: extend `plugins/shared/cast/cast_http.c` (one token, LAN bind, GET/HEAD, ranges, already used by Chromecast) to serve a
  small set of named in-memory entries under `/<token>/` instead of one file; nothing maps to the filesystem. Polled on the
  stream's own thread, never the screen thread (RULES 1a).
- HLS playlist: pure C `plugins/shared/hls/hls_live.c` (EXT-X-VERSION 7, TARGETDURATION 1, EXT-X-MAP init, MEDIA-SEQUENCE,
  rolling window of 6 segments, no ENDLIST). Shared and portable on purpose: the Amiga measure M-B (I1390b design 2.2) needs the
  same live HLS from a LAN server.
- Route picker: `plugins/ui/desktop/macos/route_picker.m` gains a second picker instance bound to an AVPlayer
  (`sel_route_picker_new_video(url)` creates the AVPlayer with `allowsExternalPlayback = YES` and sets `view.player`); shown over a
  new Settings row "TV Screen: AirPlay" and in the output device menu as "Apple TV (TV Screen)". `externalPlaybackActive` (KVO)
  tells the UI the route is live; if it drops, the UI shows it and the output falls back (below).
- Info.plist (`apps/selecta/Info.plist.in`): `NSAppTransportSecurity / NSAllowsLocalNetworking` so AVPlayer loads plain http
  from the LAN address (UNVERIFIED whether needed for IP literals; cheap either way).
- Fallback: the existing TV window (I1390b3) stays. `tv.screen` becomes `off | display | airplay` (today `on|off`; `on` reads
  as `display`). If the AirPlay video route fails to start or drops, Selecta returns to `selecta:airplay-route` audio and, if an
  AirPlay display exists, the TV window; the Settings row says why.

Files to add: `plugins/outputs/coreaudio/macos/tv_stream.m`, `tv_stream.h`; `plugins/shared/hls/hls_live.c`, `hls_live.h`;
tests `tests/hls_live_test.c`, `tests/cast_http_multi_test.c`, `tests/coreaudio_airplay_video_test.c`; probe
`tools/airplay-video-probe/probe.m` (d1, not linked into the app).
Files to change: `include/selecta/output.h` (OUT_VIDEO_FRAME, OUT_STREAM_URL, device uid), the OUT_* tag list header,
`src/engine/engine.c` (+ `include/selecta/engine.h`: `sel_engine_tv_frame`, TV delay rule), `plugins/outputs/coreaudio/
macos/coreaudio.c` (device entry, host-clock pacing, feed tv_stream), `plugins/outputs/coreaudio/CMakeLists.txt` (AVFoundation,
CoreMedia, CoreVideo), `plugins/shared/cast/cast_http.c/.h`, `plugins/ui/desktop/macos/route_picker.m/.h`,
`plugins/ui/desktop/desktop_ui.c` (tv_tick destination, Settings row), `include/selecta/prefs.def` (`tv.screen` values),
`src/uimodel/features.c` + `tests/uimodel/pref_rows_test.c` (row values), `apps/selecta/Info.plist.in`.

## 4. Rows (one agent each)

| Row | Model | Work | Tests |
|---|---|---|---|
| **I1390d1 probe (gate)** | opus | `tools/airplay-video-probe/probe.m`: a tiny AppKit app that writes a synthetic live HLS (moving bar + 1 s flash, 1 kHz click on the flash) with AVAssetWriter segment mode, serves it on the LAN, AVPlayer + AVRoutePickerView with `player`. Logs `externalPlaybackActive`, AVPlayer `currentTime` vs live edge. Tries AAC and ALAC. Also starts the app-route audio renderer at the same time once to see the conflict. Numbers to `thoughts/shared/research/2026-11-xx-i1390d-probe.md`. No app code. | Johan Mac check below (steps 1-6). Gate: if video does not play or the screensaver still starts, stop and return to Johan. |
| I1390d2 HLS playlist + multi-entry HTTP | sonnet | `plugins/shared/hls/hls_live.c` and the cast_http multi-entry change. Builds in `build/amiga` (shared, pure C). | host: playlist golden text, window rolls at 7th segment, MEDIA-SEQUENCE increments, unknown name 404, path traversal 404, HEAD and range on a segment; Chromecast `cast_http` tests still pass. |
| I1390d3 engine hooks | opus | `OUT_VIDEO_FRAME`, `OUT_STREAM_URL`, `sel_engine_tv_frame`, TV delay = q when the hook exists. | host: fake output with the hook receives frames with the expected PTS; without the hook nothing is called; TV delay blocks = q; revert proof. Builds in `build/amiga` (engine is shared; no-op there). |
| I1390d4 Mac stream writer | opus | `tv_stream.m` (AVAssetWriter fMP4 HLS, BGRA CVPixelBufferPool, flushSegment each 1 s, segments into hls_live), `selecta:airplay-video` device + host-clock pacing in `coreaudio.c`, pause = silence + still frames, latency report L. | host (macOS ctest): `coreaudio_airplay_video_test.c` writes 5 s of a test tone + frames, checks init + 5 media segments arrive, playlist parses, PTS of audio and video agree within one frame; latency query >= q. |
| I1390d5 UI: picker, Settings, fallback | sonnet | second picker with player in `route_picker.m`, Settings "TV Screen: Off / Display / AirPlay", device menu entry, tv_tick sends frames via `sel_engine_tv_frame`, fallback on route drop. | `uim-pref-rows` counts, mui_contract (row stays `SEL_UIM_MACH_HOST`), dui golden of the Settings row; text UI shows the row values (RULES 0b). |
| I1390d6 Johan Apple TV check + latency default | sonnet | run the full app check below; record L; set the Mac viz delay cap warning if L > 5 s. | Johan PASS. |

Order: d1 first and alone (it decides everything). Then d2 and d3 in parallel, d4 after d3, d5 after d4, d6 last. Every
build through buildq after Johan's go (`~/.claude/bin/buildq --purpose "<session>: <task>" -- nice -n 19 cmake --build <dir> -- -j3`).

Mac check steps for Johan (Mac, LIVE, Johan's Apple TV; no Control Center display):
- d1 probe: (1) Apple TV on, Screen Mirroring off; (2) the agent starts the probe app on the Mac; (3) click the AirPlay button
  in the probe window, pick the Apple TV; (4) watch the TV for 15 minutes without touching the remote. PASS = the moving bar and
  white flash show full screen on the TV, the click sounds with the flash, the screensaver never starts, the Mac display is not
  mirrored. FAIL = nothing on the TV, mirrored desktop, screensaver after the idle time, or click and flash apart. Johan also
  says roughly how many seconds the flash lags the Mac probe window.
- d6 app: (1) kill old Selectas, start the newest build; (2) play virgill-that_meme_again.mod; (3) Settings > TV Screen >
  AirPlay, pick the Apple TV in the AirPlay menu; (4) watch 15 minutes. PASS = TV page full screen (cover or Demozoo shot,
  title, artist, moving progress, scope and pattern rows in step with the sound from the TV), screensaver off, Mac window scopes
  in step with the TV sound; pause shows the paused page within about L seconds and the TV stays on the page. FAIL = black TV,
  spinner, screensaver, audio from the Mac speakers, or scopes off the beat.

Amiga (RULES 4a): the Mac stream path (d1, d4, d5's picker) has no Amiga path: AVFoundation, AVAssetWriter and Apple's
AirPlay pairing/FairPlay stack do not exist on AmigaOS. Exemption reason: no hardware/OS path for these files, written in
each row. Not an Amiga skip of the feature: d2 (HLS + HTTP) and d3 (engine hooks) build in `build/amiga`, and d2 is exactly
what the Amiga measure M-B needs; the Amiga TV picture stays tracked in I1390c / I1390bM (I1390b design 2.2).

## 5. Risks and open decisions for Johan

Risks:
1. tvOS refuses a live HLS stream from a LAN http server via AirPlay, or plays it but still runs the screensaver (d1 gate).
2. The 3-4 s delay: pause, seek and next are heard late on the TV (structural to HLS; LL-HLS is the fix if needed).
3. macOS firewall / Local Network prompt on the first stream (Chromecast already serves the same way, so likely granted).
4. The Mac window viz delay caps at 5 s (`viz.h:76`); if L > 5 s the Mac scopes lead the TV sound.
5. AAC is lossy; Johan already flagged bad AirPlay audio once (I1390a). ALAC in segment mode is unverified.

Decisions (recommended first):
1. **Audio while streaming.** (Recommended) In the stream: TV syncs sound and picture itself, Mac speakers silent.
   Alternative: keep the AirPlay audio route plus a video-only stream; likely conflicts, needs offset calibration.
2. **Audio codec.** (Recommended) ALAC if d1 shows AVAssetWriter writes it in HLS mode and the TV plays it, else AAC 256 kbit/s.
   Alternative: AAC always (smaller, known to work).
3. **Latency.** (Recommended) accept plain HLS (about 3-4 s) for v1, LL-HLS row only if it bothers Johan in d6.
   Alternative: build LL-HLS now (partial segments, blocking reload; more server code, tvOS 14+).
4. **Seek and next while streaming.** (Recommended) keep one continuous stream; the TV catches up after L, no gap.
   Alternative: restart the stream on seek; the TV shows the new position sooner but blanks 1-2 s each time.
5. **How it starts.** (Recommended) Settings > TV Screen > AirPlay plus the AirPlay menu pick, remembered for next start.
   Alternative: also auto-start when the picked AirPlay audio device is an Apple TV (needs route-type detection, UNVERIFIED).
6. **Extended-display TV window (I1390b3).** (Recommended) keep it as the "Display" choice and the fallback. Alternative:
   remove it once d6 passes (less code, no fallback).

## 6. Johan's decisions (2026-11-25)

1. Audio travels inside the stream; Mac speakers go silent while streaming.
2. Codec: ALAC if probe d1 shows tvOS plays it, else AAC 256 kbit/s (default, d1 decides).
3. Accept about 3-4 s delay for v1; Low-Latency HLS only if the delay bothers him later.
4. One continuous stream for the whole session; seek and next do not restart it.
5. Start from Settings > TV Screen > AirPlay plus the AirPlay menu pick (no auto-start).
6. Keep the Extended-display TV window as fallback.
