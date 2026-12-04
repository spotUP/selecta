# MODLAND-JUMP-8C4F: Modland list jumps to the top while scrolling (Mac)

Johan, Mac build 11 (aff3db7fa): "it shows but it jumps back to the top randomly when i scroll down".

## Cause
plugins/ui/desktop/desktop_ui.c pls_reload_run (was line 6485 on da39d9a8b):

    if (d->pls_scroll >= d->pls_vn) d->pls_scroll = 0u;

pls_scroll is a row SLOT over col_rows() (drill rows + songs + shelves; bound col_scroll_max), but it was bounded by pls_vn, the
visible SONG count. A drill level (Modland groups, Formats) holds no songs: pls_vn == 0, so every re-read of the page reset the scroll
to 0. Re-reads fire whenever the engine republishes the open collection page: lib_models_follow -> coll_post on every library_changes
move (cover lookups writing meta keys, fixed separately in da39d9a8b; syncs, pins, plays, any write). "Random" = whenever a write lands.

Engine side note (not changed): coll_same_as_published (src/engine/engine.c ~9854) returns 0 for drill group pages because drill_build
fills no meta block, so a drill page is republished on every library write even with identical rows. That is cost, not the jump; a
possible follow-up.

## Fix
Bound the scroll by col_scroll_max(d, panel_rect(d, "main")) (the same bound the wheel and scrollbar use) and clamp instead of reset;
skip the clamp while the read is still pending (pls_stale: engine has not built the page, no rows held), so the place survives to the
read that does land. A re-read with the same rows keeps scroll; a shorter list clamps to its last view.

## Test
tests/dui/live_refresh_source.cmake (dui-live-refresh-source), new case: 120 seeded formats on Test Source, open Formats level,
wheel 6 notches, `exec LIBRARY_SYNC testsrc` (a library write that republishes the page), plsbar scroll must equal the control's.
RED on the main build/sdl binary (da39d9a8b era): "scroll 6 -> 0". GREEN not yet run: needs the main-thread build.
