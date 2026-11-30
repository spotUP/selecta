# PLPAGE-COLUMNS-ADD-8C4F: dui-playlist-page fails at step lib2

Agent a8182dda, 2026-11-30. Branch `fix/8c4f-plpage-columns-add`, test fix commit 20a751f73.

## Verdict

The test went stale. The app is correct.

## Root cause

Commit 1e9f01552 (I1540, "Make a single click select and a double click play on desktop lists") changed the Browse Folders row
click. Now a single click only sends VIEW_CURSOR. VIEW_ACTIVATE, which drills into a node, needs `clicks >= 2`. The code is in
plugins/ui/desktop/desktop_ui.c, lines 13243-13247, in the lib view row loop of the click handler.

tests/dui/playlist_page.cmake:237 still sent two single clicks (`click`) on row 0. The Columns (drilldown) view therefore stayed
on its top level, which has one node row. Song rows were never drawn, so add mode drew no Add controls and the dump showed adds=0.

## Answers to the brief's questions

- Does the Columns view list the fixture_library.sql songs? Yes. Two double clicks on row 0 open the top node and then its child.
  The view then shows view_rows=6, with cursor_key=fixture:1.
- Does add mode set sm_rows more.w on Columns song rows? Yes. The dump shows `libadd ... adds=6` and `libaddrow 0..5` with
  key=fixture:1..6. The rows are registered by lib_view_row_reg (desktop_ui.c:12286) and get their Add control through song_row_reg.

## Fix

tests/dui/playlist_page.cmake:237 now sends `dclick` instead of `click` for both row 0 clicks. The comment above it cites I1540.

## Proof

- Probe runs against main's warm build/sdl binary: one dclick gives view_rows=1 and adds=0, two dclicks give view_rows=6 and
  adds=6.
- The whole tests/dui/playlist_page.cmake ran with `cmake -P` against main's warm build/sdl binary (SONGS, GENMOD and SQLITE3 from
  that build) and returned rc=0.

## Unverified

- ctest in the worktree's own build/sdl did not run, because the cold build was still running in buildq. Ledger row
  PLPAGE-COLUMNS-ADD-8C4F-CTEST holds the resume step.
