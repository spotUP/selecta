# CTFIX-D4F7: three failing ctests on main c233199a7 (Mac build)

Code-only fix. No build and no ctest were run (Johan approves every build). desktop_ui.c and main.c pass
`clang -fsyntax-only` with the flags from build/sdl/compile_commands.json (rc=0, 0 errors).

## 1. dui-collection-page (collection_page.cmake:112, "custom order: got 'Intro'")
- Cause: apps/selecta/main.c:938. Commit 200eb9af5 seeds a Radios playlist on every start that scripted_run() does not
  count as scripted. An `--exec` run is not counted, so Radios took playlist id 1 and the test's `PLAYLIST_ADD_SONG 1` filled Radios.
- Verdict: code regression.
- Fix: a64287de1. The seed is skipped when `--exec` is given. scripted_run() is unchanged because it also gates the control socket and the keystore.

## 2. dui-topbar-search-from-source (topbar_search_from_source.cmake:78, collection_tools shown=1 field=1)
- Cause: the Sources chip lists 28 rows since the 2026-11-24 sources (556799152, 0e0c4722f, 94b3d1b7e, 5b2807097), and only 19 fit.
  The Modules.pl click landed below the sidebar (dump: `nav page=nowplaying`, `sidelib rows=19 items=28`).
- Verdict: test outdated by intended change.
- Fix: c0f86dcfd. The test wheels the sidebar down before the click and fails early if the row centre is outside the sidebar.
- Unverified: the wheel step size and that the wheel at (110,700) scrolls the sidebar list.

## 3. youtube-video (youtube_video.cmake:22, "I285g-2 slow -g ran: no match for '-g'")
- Cause: case 6 sent STOP 1.5 s after start. On a loaded machine the video lookup thread (src/engine/engine.c video_start/video_job)
  had not forked yet, and STOP's cancel makes a lookup that has not started give up, by design. The argv log had no -g run.
- Verdict: test (load flake).
- Fix: d44ee89ed, `@sleep 1500` changed to `@sleep 5000`. The 30 s bound stays meaningful.

## Extra: desktop_ui.c compile error
- plugins/ui/desktop/desktop_ui.c:5654 `queue_title_show(st, ...)` lacked the `d` argument (from 5f12cbeab, Queue filter).
  The errors reported earlier near 6279/13780 are gone at 333225245. Only this one remained.
- Fix: 48451074a.

## Verify (after Johan's go)
    ~/.claude/bin/buildq --purpose "d4f7 ctfix: verify" --result <scratchpad>/ctfix.rc -- nice -n 19 cmake --build build/sdl -- -j3
    cd build/sdl && nice -n 19 ctest -R 'youtube-video|dui-collection-page|dui-topbar-search-from-source' --output-on-failure

## Ledger proof line
CTFIX-D4F7 code-only: Radios seed skipped on --exec a64287de1 (code), sidebar scroll in topbar search test c0f86dcfd (test, new sources),
slow -g STOP delay 5 s d44ee89ed (test, load), queue_title_show arg 48451074a (compile). Syntax-check rc=0; ctest not run, needs build go.
Report agent-reports/d4f7-ctfix.md
