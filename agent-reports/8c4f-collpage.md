# COLLPAGE-8C4F: dui-collection-page failed at collection_page.cmake:116

Design: thoughts/shared/design/2026-10-29-desktop-library-architecture.md section 7 (the collection page) and section 4 (chips filter the sidebar).

Cause (measured on main build/sdl binary): since the Genres chip (I1392h, 1c79de3af) the nine kind chips wrap to five lines in the
220 px sidebar (y 304..488), so the library list starts at y 532. At 1280x800 the sidebar ends at y 728 (hover_regions sidebar) and
shows four rows (sidelib draws=4). beta (y 724..772) and gamma lay under the player bar; the click on beta hit the bar's Now Playing
art (bar_np clicks=1, nav page=nowplaying), so no collection line came back. The product is right (wrap is the desktop design;
single-row chip mode is the bitmap tier only, I669; the list scrolls). The test was outdated: it assumed every playlist row is visible.

Fix: 90bdc8bea (tests/dui/collection_page.cmake only): sections 1-4 run at 1280x1000 (as dui-sidebar-genres at 1280x1400); side_row
fails early when a row centre is below the sidebar bottom (precedent c0f86dcfd). Merged to main (fast-forward).

Note: worktree agent-af1c8eaa was 183 commits behind main (base 2d7d000ae, before the Genres chip), so the test passed there 5/5;
the failure reproduced only against main's build/sdl binary (build 7, 14:59).

Tests: dui-collection-page FAIL before (line 54 col_field, beta click -> nowplaying), PASS after (script run against main build/sdl
binary, log scratchpad 8c4f7aaa/cp5.log). No product code changed, so no build; dui-kind-pages, dui-playlist-page and
dui-sidebar-keeps-rows were not run (the change cannot reach them).
Not done: ctest through the harness on the next main build (expect PASS). Worktree agent-af1c8eaa (339 MB, clean, merged) is locked by the live session (pid 94674); not force-removed, worktree_reaper or the main thread removes it and branch fix/8c4f-collpage.
