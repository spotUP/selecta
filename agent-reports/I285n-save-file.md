# I285n save YouTube song to library as file

Status: code only, NOT compiled, NOT run (no build go for this row).
Build: `~/.claude/bin/buildq --purpose "musicplayer-4e: I285n save as file" -- nice -n 19 cmake --build build/host -- -j3`
Test: `ctest --test-dir build/host -R youtube-save`

## Files changed
- `include/selecta/commands.def`: `SEL_CMD(SOURCE_SAVE, "ss?", "playlists", "key [dir]", "Save to Library as File")`.
- `src/engine/engine.c`:
  - X-list entry `X(SOURCE_SAVE)`.
  - Counter `source_saves` (engine struct only, not yet in public stats).
  - `scan_request()` extracted from `cmd_LIBRARY_SCAN` (scan now or queue in scan_next), shared by both.
  - `cmd_SOURCE_SAVE`, `wq_save_run`, `wq_save_done`, `save_ext`.
- `src/uimodel/actions.c`: `{"SOURCE_SAVE", CTX}`.
- `plugins/ui/desktop/desktop_ui.c`: the existing song-menu "Save to Library" item sends SOURCE_SAVE for `youtube:` keys, SOURCE_PIN for other online hits.
- `tests/net/youtube_save.cmake` plus registration `youtube-save` in `tests/CMakeLists.txt`.

## Wiring (reuse)
1. `net_station(e, key)` resolves `youtube:<id>` to the same `pipe:` yt-dlp command playback uses (I285h).
2. A write-queue op (`wq_new`) runs on the writer thread: `sel_live_open_record(..., "<dir>/<id>.part", 0)` plus the drain loop of `apps/selecta-cli/record.c`.
3. The file is renamed by magic: flac (ffmpeg present), m4a, mp3, mod (test fixture), else webm.
4. On the pump, `wq_save_done` calls `scan_request(dir)`, so the file becomes a normal local library row.
5. Errors: `not_a_stream` (non-YouTube key or no resolve), `save_failed` (helper failed or 0 bytes), `library_busy`.
6. Default dir `$HOME/Music/Selecta`; optional second arg overrides.

## Text UI
text_ui.c has no Save to Library / SOURCE_PIN action today (grep: none). SOURCE_SAVE reaches the text UI only through the command table (commands.def label); a song-menu twin was not added. Unverified that the text UI lists CTX commands from commands.def.

## Amiga
Exempt for now: the command answers `save_failed` on Amiga. Amiga plays YouTube through the host relay (I285i); there is no pipe/fork live source there. Upgrade path: the relay host runs SOURCE_SAVE and serves the file.

## Known limits (shortcut comments in code)
- Without ffmpeg the raw yt-dlp output is webm/opus; Selecta has no Opus decoder, so that row will not play.
- The download runs as one long writer-queue op and holds other library writes back for its duration.
- `mkdir` is one level; `$HOME/Music` must exist.

## Open questions
- Default folder: pref (e.g. `sources.youtube_save_dir`) or keep `$HOME/Music/Selecta`?
- Should the online pinned row be replaced/linked to the saved file row (now two rows may exist if both were saved)?
- Desktop toast still reads "Saved to Library" although the save finishes later; a completion event was not added.
- Test assumptions unverified: `@sleep 3000` lets the writer op finish before the script exits; the script prints reported errors to its output.
