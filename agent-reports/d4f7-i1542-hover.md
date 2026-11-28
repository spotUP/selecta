# I1542 Mac hover row action icons (agent a9784b5a, 2026-11-27)

Commit 07c142970. Code only, NOT built, NOT run. Syntax check of desktop_ui.c passes (clang -fsyntax-only with the main
checkout's compile command, no warnings).

## What changed (plugins/ui/desktop/desktop_ui.c)
- song_row gains `act[ROW_ACTS]` (play, like, add to queue, add to playlist), laid out left of `more` in song_row_add;
  zero on tiles (home or taller than 64 px), np_title_reg and the open song header (Song Information page).
  song_row_reg_shift moves them with the Search source badge shift.
- row_act_at (~3792): hit test, only the hovered row, never in add_mode; returns ROW_ACTS for "...".
- row_acts_draw (~3825): post-pass in draw_home after draw_home_content (rows register before their text draws),
  backed by d->row_hover_fill, icons PLAY / HEART / LIST / PLUS, ink TEXT_MUTED via row_ink, clipped to main.
- Click (~4728, song_menu_pointer, before the "..." loop): Play = desk_play_ref; Like = `RATE 5 <path>` (the menu's
  Rate step; LIKE == RATE 5 per I1432) and the row stars update at once; Queue = `QUEUE_ADD <path>`; Playlist =
  song_menu_open at the icon, step 1 (sm_lib_want). No new engine commands.
- song_row_dblclick ignores double clicks on an icon. Single click on the row still only selects.
- Tooltips: TIP_ROW_BASE range; "Play", "Rate 5 stars", "Add to Queue", "Add to Playlist", "More Options"; box above icon.
- song_toast helper shared by the song menu and the icons.
- Dump (Search page): `rowacts drawn=N clicks=N`, `rowact k x y w h`.

## Test
tests/dui/search_dblclick.cmake:60: hover the banana.mod Search row, click rowact 2, expect rowacts clicks=1,
playlist_entries +1, nothing plays. Not run (no build).

## Goldens likely to change (not refreshed)
Any golden whose script leaves the pointer on a song list row (that row now shows 4 extra icons). Static goldens with
the pointer off rows should not change. Unverified: run the dui goldens after the main build.

## Mac live check (after build)
Mac: open Search, Queue, a playlist page and the Songs table; hover a row: 4 icons left of "...". Click add to queue:
toast "Added to queue: <title>", Queue grows. Heart: row stars go to 5. Plus: playlist picker opens under the icon.
Single click elsewhere on the row selects only; double click plays.

## Open
- Build + dui-search-dblclick run + golden check (main session build).
- Text UI twin (focused row actions) and MUI twin: not started.
- Unverified: Songs table and library view rows go through draw_home (assumed: desk_tip_set redraws via draw_home
  for d->songs).
