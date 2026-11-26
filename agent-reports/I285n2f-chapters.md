# I285n2f chapters sticker (design 2026-11-25-i285n2-merge-saved-row section 5, section 11 row 6, D5 = sticker)

Branch i285n2f-chap. I285o3 (chapters engine) is merged in main (879f83ad), so the row was not blocked.

## What changed
- src/engine/engine.c
  - `song_extras_of(e, key, out)`: the sel_sync host binding + sel_source_extras call, moved out of chapters_poll so the save path reuses it.
  - `wq_save_done` (pump, host only): SOURCE_SAVE already runs the first-play yt-dlp pipe (`--write-info-json -o infojson:$H`), so the
    info JSON is in the spool when the save ends. The done step reads its chapters for the online key and submits
    `wq_sticker_set_run(file key, "chapters", "<start_ms>\t<title>\n"...)`. Tabs/newlines inside titles become spaces. No separate json in
    the library folder, so nothing to delete (the design's "write + delete" step collapses to reusing the spool file).
  - `chapters_sticker(e)`: reads sticker `chapters` of the playing song key (nowait + site tag, like catalogue_length_read) into chap_ex.
  - `chapters_poll`: when the extras hook gives nothing and the song is not a pipe source, falls back to the sticker; a busy library
    retries in 1 s.
  - Song-open trigger: non-pipe songs now poll once (until == next) instead of never; pipe songs keep the 30 s window. `| 1u` keeps a
    zero clock from meaning "off".
- tests/net/youtube_save_chapters.cmake + tests/CMakeLists.txt: ctest `youtube-save-chapters` (fake yt-dlp writes the 7-chapter fixture
  tests/fixtures/youtube/chapters-info.json; asserts 7 sticker lines starting `0\tParc Ranger`, then removes the spool, plays the file and
  expects `CHAPTERS ... chapter_count=7 chapter_index=0 title=Parc Ranger`). Design said 3 chapters; the existing 7-chapter fixture is reused.

## Not done / risks
- Not built, ctest not run (syntax check only, engine.c).
- Every non-pipe song now does one sync sticker read on the pump at song open (nowait, so it never blocks; a busy library retries).
- `yt_chapters` stat is also bumped for a sticker hit (it counts chapter lists taken); test accepts any value.
- A chapters list longer than ~4.9 KB is cut at the buffer (64 chapters x 76 bytes covers SEL_EXTRAS_CHAPTERS_MAX).
