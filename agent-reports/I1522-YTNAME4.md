# I1522-YTNAME4: queued songs and the current song still show a file name or youtube:<id>

Date 2026-11-25. Branch `worktree-agent-a41336276ed776016`, base main 0a4e09b1. Not built.

## Violated invariant

A song the catalogue has a title for is shown by that title everywhere it is named. Two places broke it. Both are
outside the path the three earlier fixes and their test covered (the Queue page / TV Up Next helper `queue_title_show`).

## Live trace (Mac, LOCAL, build/sdl Selecta.app, copy of the real library.db, volume 0)

- `184718.mp3` is not a saved YouTube file. In the db copy it is song row 661379, key
  `dlna:Alborosie/Rock The Dancehall/http://192.168.0.198:50002/m/NDLNA/184718.mp3`, name `Rock The Dancehall`,
  artist `Alborosie`, source `dlna`. The last part of that key after `/` is `184718.mp3`.
- Control socket: `VOLUME 0` ok, three `QUEUE_ADD "<key>"` ok, dump line `playctx ... queue=4`.
- NOT achieved live: reading the row text on the Now Playing page. `ui.input` door clicks returned `fed=1 pending=0`
  but the page stayed `home` (`clicks=0`), also with the app frontmost. The row text proof below is from the mem
  backend on the old host binary, not from the live window.
- Old host binary (main, before this fix), `--view nowplaying`, queue = `ambient.mod` (playing) + `youtube:aaaaaaaaaaa`
  with library title `Chip Dream`: dump has `playctx ... queue=2`, `np_page_text title=[Seleambient]`, and the centre
  list code path is `np_basename(path)`, which returns `youtube:aaaaaaaaaaa` whole (no `/` in the key).

## Root causes

1. Centre "Next in Queue" list of the Now Playing page: `draw_nowplaying` in `plugins/ui/desktop/desktop_ui.c` drew
   `np_basename(queue path)`, a private last-path-part helper. It never called the shared `queue_title_show` /
   `sel_engine_queue_name`. The right panel goes through `sel_uim_np_lines` and that shared helper, which is why the
   panel showed real titles next to wrong centre rows in Johan's shot. Level: UI glue using its own text source.
2. Current song title: `refresh_snapshot` in `src/engine/engine.c` builds `song.meta` only from decoder tags (plus ICY
   and extras). A DLNA or YouTube stream with no title tag leaves no title, and `sel_uim_update`
   (`src/uimodel/uimodel.c`) falls back to the last part of the key (`184718.mp3`). Composer and Release were filled
   because those come from other tag sources. Level: engine snapshot (single source of the song's meta); a fix in the
   uimodel or the UI would be a band-aid, and the uimodel has no engine handle.

## Fix

- `plugins/ui/desktop/desktop_ui.c`: the centre list calls `queue_title_show`; `np_basename` deleted (it had no
  other caller). New dump line `np_page_next [<first next row name>]` for the test.
- `src/engine/engine.c`: in `refresh_snapshot`, for a current song whose path is a catalogue key (does not start with
  `/`) and whose meta has no title, put the catalogue title (`sel_engine_song_text`, cached, never waits, RULES 1a) in
  front of the meta chain (`cat_tags`, `cat_title`). A decoder title still wins. Every UI (desktop bar, right panel,
  text, MUI) reads this snapshot, so none needed a change.
- `tests/dui/queue_ytname.cmake`: new run on `--view nowplaying` with a playing local song and the queued
  `youtube:aaaaaaaaaaa` row; asserts `np_page_next [Chip Dream]`.

## Checks

- `cc -fsyntax-only` with the flags from build/host and build/sdl compile_commands.json: rc=0 for engine.c and
  desktop_ui.c, all four.
- The extended test run against the old host binary (cmake -P, mem backend): rc=1, fails at the new assertion (the
  old binary has no `np_page_next` line and draws the path part). Not run against new code: no build allowed.
- No test for root cause 2: it needs a playable non-file key with no title tag; the fixtures have none.
- Open: the Queue page still draws the raw path as a muted second line (desktop_ui.c near line 5462); not examined.
- Local files under `/` are unchanged by the engine fix: a saved file with no title tag still shows its file name.

## Ledger line

[CODED 2026-11-25 branch worktree-agent-a41336276ed776016 9c57a998, report agent-reports/I1522-YTNAME4.md; syntax checks rc=0 (host + sdl flags), extended dui-queue-ytname fails on the old host binary at the new np_page_next assertion; not built, needs combined build + Johan Mac check]
