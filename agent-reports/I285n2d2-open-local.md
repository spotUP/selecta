# I285n2d2 open the saved file for a linked online key

Design: thoughts/shared/designs/2026-11-25-i285n2-merge-saved-row.md ("Merge, file wins"; section 11 row 4 follow-up). Base d1c76e7e, branch worktree-agent-a2755073cd271c3da, commit 1586eeed.

## What changed

- `src/library/db/duplicates.c`: new `op_best_origin()`; `op_best` (worker half of `SEL_BEST_SOURCE`) calls it when the md5 twin lookup finds nothing. Same query as `origin_owned()` in scan.c (`stickers_origin` index). Returns the saved file's key only when it is a `local:` key and the file opens (fopen, the pattern of cache.c/record_name.c).
- `src/library/db/db.h`: `sel_library_best_source` comment names the fallback.
- `tests/net/youtube_open_local.cmake` + `tests/CMakeLists.txt`: test `youtube-open-local` (registered next to `youtube-repin-local`, same labels/lock).

## Why there, not a lookup in cmd_OPEN

Searched: `origin_owned` (scan.c, static, writer side), `meta_origin` (user.c), `cmd_OPEN`/`search_pin`/`begin_song`/`play_meta_ready`/`play_meta_run`/`read_song` (engine.c), `sel_library_best_source` (duplicates.c). OPEN already asks the library for a redirect: `play_meta_run` (rd_play read thread, posted by `play_meta_ready` for every begin_song) calls `sel_library_best_source`, and `read_song` swaps the path to `pm->best` (the D-M3-14 twin redirect, counted by `dup_redirects`/`dup_played`). Extending that op gives "quick lookup on click" with no db call on the pump (RULES 1a; the I285n2d report notes the engine thread does not query the db). The online key has no md5, so the twin query misses and the origin fallback answers.

## Checks run

- `cc -fsyntax-only` of duplicates.c with the flags from build/host/compile_commands.json (worktree paths): rc=0.
- Test script parse-run with dummy CLI/SQLITE3 reached the first sqlite3 call as expected (file setup works).
- Not built, test not run (combined build pending).

## Known limits

- `search_pin` in cmd_OPEN still calls `stream_prewarm` on the online key when it is a search hit (a wasted yt-dlp prewarm, no playback effect).
- The slot's key stays the online key, like any twin redirect: history/now-playing metadata that read the slot key see the online key (existing D-M3-14 behaviour; meta route I285n2e maps file->origin, not origin->file).
- File missing: falls back to streaming the online key (matches D4a; re-key on rescan is I285n2j).

## Ledger line

[CODED 2026-11-25 branch worktree-agent-a2755073cd271c3da 1586eeed, report agent-reports/I285n2d2-open-local.md; SEL_BEST_SOURCE falls back to the origin sticker (duplicates.c op_best_origin), so OPEN of a linked online key reads the saved file via the existing read_song twin redirect on the rd_play thread; cc -fsyntax-only duplicates.c rc=0; not built, needs combined build ctest youtube-open-local youtube-repin-local similar-duplicates]
