# I1522 T20c/d: Escape in TV mode quit the app; Command-0 did nothing

Design: thoughts/shared/designs/2026-11-25-i1522-tv-ui.md, T20, sections 8.1 and 9 ("keys 1-6 pick scenes, Esc exits").
Base: main 1b20a93b. Code and tests only; nothing was built or run (disk under 2 GB, builds gated by Johan).

## T20d: Command-0 did nothing (cause confirmed by reading)

- `src/uimodel/actions.c:72-73` binds action `tv_mode` to `C-0` (`PREF_SET tv.mode on`). `txt_key_parse` (src/uimodel/keybind.c) parses `C-0` correctly. The SDL backend maps Command to `TXT_MOD_CTRL` (`txt_mods_of`).
- `desk_key` (plugins/ui/desktop/desktop_ui.c, about line 16205) calls `desk_zoom_key` before the dialog, TV mode and action dispatch. `desk_zoom_key` (about line 15868) took every Ctrl/Command + `'0'` as "reset zoom to default" and returned 1. The keymap never saw C-0.
- Fix: Ctrl/Command+0 is no longer a zoom key. Zoom keeps Ctrl+Plus and Ctrl+Minus. TV Mode owns C-0, as the action table says.
- Side effect: zoom has no reset-to-default key now. thoughts/shared/plans/2026-10-24-desktop-ui.md:728 still describes Ctrl+0 as a zoom key. If a reset is wanted, it needs another key (Johan's call).

## T20c: Escape in TV mode quit the app (cause partly unverified)

What the code does:
- The TV branch of `desk_key` (about line 16211) ate Escape and only sent `PREF_SET tv.mode off`. `d->tv_mode` and the full-screen window stayed on until the `PREFS_CHANGED` echo arrived on a later turn.
- Once TV mode was off, the next Escape at the root opens the quit question (`dlg_open_quit`, about line 16281). A quit through the keyboard path needs Enter or the Quit button (`dlg_close` at line 3955 sets `quit_req` only on confirm of `DLG_QUIT`).
- The main window's `queue_key` (plugins/ui/desktop/backend_sdl.c:692) did not filter SDL key repeat. The TV window path (backend_sdl.c:735) does filter it. One held Escape could leave TV mode and then reach the quit question.
- Any `SDL_EVENT_QUIT` or `SDL_EVENT_WINDOW_CLOSE_REQUESTED` from a window other than the TV window returns `DESK_SDL_QUIT` (backend_sdl.c, `desk_sdl_poll`). That is a clean exit with no crash report, which matches what Johan saw.

Fixes:
1. Escape in TV mode now calls `tv_mode_set(d, "off")` at once: the layout and full screen return before the next key. The pref write stays, so TV mode is also off after a restart. The echo calls `tv_mode_set` again, which does nothing new.
2. `queue_key` drops repeated Escape key-downs. One held Escape is one step back.
3. A new dump line `tv mode=%d scene=%d visual=%d` (desktop_ui.c, after the dialog line) lets tests see the TV state.

UNVERIFIED: the exact source of Johan's clean exit. The keyboard path in the code cannot quit without Enter. The likely source is an SDL quit event on macOS while the window leaves native full screen (a CLOSE_REQUESTED or SDL_EVENT_QUIT, for example through SDL's quit-on-last-window-close). I could not prove this: there is no SDL source on disk and no build or run was allowed. If the Mac test still quits, the next step is to log the SDL event type that makes `desk_sdl_poll` return `DESK_SDL_QUIT` while TV mode is on.

## Tests

- New `dui-tv-keys` (tests/dui/tv_keys.cmake, registered in tests/dui/CMakeLists.txt). Mem backend:
  1. `key ctrl+0` turns TV mode on (`tv mode=1`, visual layout), with the zoom still at 100.
  2. `exec PREF_SET tv.mode on`, then Escape: `tv mode=0`, not visual, `dialog quits=0 open=0 opens=0`.
  3. Ctrl+0, then Escape twice with no wait: the first Escape leaves TV mode; the second only opens the quit question (`open=4 opens=1 quits=0`).
- `dui-zoom` (tests/dui/zoom.cmake): the keyed sequence no longer uses Ctrl+0. Plus, plus, minus, minus, plus still ends at 125.
- The key-repeat filter has no automated test: the mem backend has no repeat, and the SDL test hooks do not inject repeat events.

Run (build/sdl): `ctest -R '^(dui-tv-keys|dui-zoom|dui-quit-dialog|keys-live)$'`. None of these were run.
