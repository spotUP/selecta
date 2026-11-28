# d4f7 dclick: SDL double-click token + YouTube double-click stall ctest (I1540-HANG "Not done")

Agent a9aafd9e, 2026-11-28. Branch worktree-agent-a9aafd9efafe708ea, commit 5901825fe (on main 9d855813d, so 9e266e3d4 is under it). Not merged, not built, not run.

## Changed

- plugins/ui/desktop/backend_sdl.c push_timed_events: new tokens `D<btn>,x,y@ms` (button down) and `U<btn>,x,y@ms` (button up) with clicks=2; the C/G modifier prefix (`DC1,..`, `DG1,..`) works as for d/u. A double click is `d1,.. u1,.. D1,.. U1,..`. Same parser branch as d/u, no new mechanism. `cc -fsyntax-only` with the build/sdl compile_commands flags: rc 0.
- tests/dui/youtube_dclick_stall.cmake + tests/dui/CMakeLists.txt: ctest `dui-youtube-dclick-stall` (label search-online, SKIP without the SDL build). Fake yt-dlp first on PATH: `*ytsearch*` answers 2 entries at once, every other call sleeps 3 s and exits 1. Two mem runs find the YouTube chip rect and searchrow 0; a live SDL run (dummy driver, SELECTA_SDL_TEST_LIVE=1) clicks the chip, types `chip` Enter, double clicks row 0 at 4.0-4.14 s, quits at 9 s. Fails when `double_clicks` < 1 or `ui_gap_ms_max` > 200 (the existing dui-engine-thread-stall trace from apps/selecta/main.c).

## Run

After the combined Mac build: `cd build/sdl && nice -n 19 ctest -R dui-youtube-dclick-stall --output-on-failure`

## Unverified

- Never run: an Amiga build was running and the Mac build waiting in buildq, so no test run was started.
- ui_gap_ms_max covers the whole run, startup included; if the first live frames on an empty db already exceed 200 ms the test fails for a reason other than the double click. Check the gap value on the first run.
- The live layout is assumed to match the mem run at the same 2000x800 canvas (search_online_live.cmake relies on the same).
- No fake ffmpeg: if the play path checks for ffmpeg before it spawns yt-dlp, the 3 s yt-dlp is never reached on play and only the video `-g` resolve (if any) exercises the sleep.
