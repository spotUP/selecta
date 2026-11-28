# VIEWSW-D4F7: view chooser on source drill song levels (Mac)

Commit 61641157b (branch worktree-agent-a53cdf7c57b26b90a, fast-forwarded to main 6bf6d4161 first; the worktree base predated 88aae0520).

## Change
- plugins/ui/desktop/desktop_ui.c col_view_shown: a source page shows the List / Grid / Cover Flow chooser only when drl_page == SEL_DRILL_PAGE_SONGS (HVSC / Modland / AMP drilled to a song list). Root and group levels (formats, artists, platforms, days) keep the plain list.
- No new renderer: col_tiles_on -> draw_col_tiles -> draw_song_tiles, view_style_click, song_tile_n, the saved ui.collection_view style. Keys and wheel already gate on pls_id != 0 && col_tiles_on, which a source page meets.

## Test
ctest dui-source-drill (tests/dui/source_drill.cmake, step 4b): no `collection_views chooser=` line on the root, formats, artists and no-artist group dumps; drilling Chrome -> Unknown artist -> songs gives `drill page=3` and a chooser line with a non-empty rectangle. Not run.

## Goldens
None expected to change: no golden frame shows a source song drill level (golden users grid_coverflow / list_keys / queue are Library and Queue frames). Unverified until the build runs.

## Verification
clang -fsyntax-only clean on desktop_ui.c with build/sdl/compile_commands.json flags. Not built, not run, no live check. Twins: MUI drill levels not touched (separate agent a103f387 owns the MUI Queue twin); text UI has no collection chooser.
