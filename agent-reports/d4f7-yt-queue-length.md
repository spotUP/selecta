# YouTube queued hits keep their length (YT-SEEK-QUEUE-D4F7)

## Ledger proof text
- YT-SEEK-QUEUE-D4F7: fix 1a2f0f143 (src/engine/engine.c song_length_ms falls back to search_find for any queued hit), test tests/net/youtube_pipe.cmake queue case (300/240/180 s, STATUS duration_ms per hit); YTMusic path already carries durations (youtube.c row_ext, tested youtube_search.cmake SRC_DURATION=225). NOT built, NOT run; engine.c -fsyntax-only clean with project -Werror flags. Report agent-reports/d4f7-yt-queue-length.md. Branch worktree-agent-ae0ff64893893c5a7.

## Root cause
- src/engine/engine.c search_pin_keys (~line 4115) stores the length of only the first hit of each pin call in e->hit_len_key / hit_len_ms. song_length_ms (~line 2226) used that single slot as its last fallback.
- Later queued hits rely on the lengths_ms sticker that wq_pin_run writes on the writer thread (I285y). The song-start read (play_meta_run on rd_play, posted by play_meta_ready, including the next-song preload) can read the sticker before the pin op wrote it; catalogue_length_read then caches cat_ms=0 for the slot, so that song keeps no length and footer_bar_pointer ignores the seek bar. QUEUE_ADD of several hits also overwrites hit_len each time, so only the last added hit had the fallback.

## Fix
- src/engine/engine.c:2226-2232 song_length_ms: when every other source gives 0, look the slot path up in the live search table (search_find) and use hit->duration; hit_len stays as the fallback once the table has moved on. Forward declaration of search_find at engine.c:2215. Both callers (hw_length_apply, status fill) run on the engine thread, same as search_find's other callers.

## Test added
- tests/net/youtube_pipe.cmake: fake yt-dlp now returns three hits (300, 240, 180 s); new q.sel queues youtube:ddddddddd01..03, PLAY, STATUS, NEXT, STATUS, NEXT, STATUS and needs duration_ms=300000, 240000, 180000.

## YouTube Music path
- plugins/sources/youtube/youtube.c music_rows parses the m:ss run into secs and calls row_ext(…, album, secs) (line ~247). Covered by tests/net/youtube_search.cmake (SRC_DURATION=225, also after cache reload). No change needed.

## Unverified
- Not built, test not run (no build go). The new case may pass without the fix too in the CLI (the sticker usually lands first there), so it guards the behaviour, not the race itself.
- Assumes the streamed .mod pipe publishes no length of its own (the chapters case shows duration_ms coming from extras, which implies it does not). If it does, the asserts need a length-less fake stream.
- Residual gap: a new search replaces the table before the sticker landed and before the song starts; then only hit_len can help.
