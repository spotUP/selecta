# d4f7 Cover Flow keys + squash (part 3)

Design section: collection page view chooser / Cover Flow keys (I1550, I1388L-VIEW).
Commit fe81a2d9a on branch worktree-agent-ab970af176005a369. NOT built (needs Johan's go). Syntax check clean (cc -fsyntax-only -Wall -Wextra) on desktop_ui.c and backend_sdl.c.

## Keys (I1550-KEYS)
- Cause: in desk_key the tile branch ran after desk_focus_route, and after the find-field branch. With sidebar focus, desk_focus_route sends arrows to side_cur_key, which ignores Left/Right. An empty find field used Left/Right to move its caret. The chooser, flow nav arrow and flow cover click branches returned before col_search was cleared.
- Fix: new col_tile_key. Left/Right step the tiles first when no caret has text to move: empty find field, empty search field, sidebar focus, and no pl_edit. The three click branches clear col_search and pl_edit.
- Test: the I1550-KEYS cases in tests/dui/collection_page.cmake (plain, find-empty, find-then-chooser, sidebar-focus via Tab). Each case needs `flow draws N centre 1` after Right. The exact Tab, Down, Enter keyboard open is not scripted, because the sidebar row index is hard to compute. Sidebar focus after a mouse open goes through the same route.
- Fixed a pre-existing CMake parse error in expect_apart. The test could never run before.
- The existing Selecta.app is older than the source: its dump has no find or collection_views lines. The test stays unproven until a build.

## Squash (COVER-SQUISH-D4F7)
- Cause (from code, not reproduced): TV mode switches macOS full screen on and off. On exit, the window can settle at a pixel size that no resize event reports. desk_sdl_resize can also push the window back to a stale event size. Either way the texture no longer matches the window, and SDL_LOGICAL_PRESENTATION_STRETCH squashes the whole frame.
- Fix, in three parts:
  - desk_sdl_poll re-reads the live pixel size on every live poll (this check was web only before).
  - The presentation is now LETTERBOX, so a lagging frame keeps its aspect.
  - desk_resize accepts up to 8192 px (was 4096), so a 5K/6K full screen is no longer rejected.
- No dui test: the dummy driver has no macOS full screen. Mac check after build: turn TV mode on, then off; the cover stays square.
- Cover draw paths: cover_draw blits square tiles into its rect. Not checked that every caller passes a square rect (unverified).

## Ledger rows (write blocked by worktree guard; append in main checkout thoughts/spot/todos.md)
- I1550-KEYS: ` | 2026-11-27 d4f7 keys3: cause sidebar focus route + empty find-field caret ate Left/Right, click branches kept find focus; fix col_tile_key first, commit fe81a2d9a (NOT built); test collection_page.cmake I1550-KEYS cases (unproven until build); report agent-reports/d4f7-coverflow-keys3.md`
- COVER-SQUISH-D4F7: ` | 2026-11-27 d4f7 keys3: cause texture != window pixels after full screen exit + STRETCH; fix live poll resync + LETTERBOX + cap 8192, commit fe81a2d9a (NOT built); no dui test; Mac check TV on/off after build; report agent-reports/d4f7-coverflow-keys3.md`
