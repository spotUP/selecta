# VIEWSW-D4F7: view chooser on every song list

Commit 88aae0520 (branch worktree-agent-af57e24663d5eec44, fast-forwarded to main 9822094b5 first; the worktree was 1237 commits behind).

## Lists with the List / Grid / Cover Flow chooser (Mac)
- New: Queue page. Chooser right of the filter field; Grid / Cover Flow draw the queue songs (dividers and filtered-out entries skipped) through the collection tile renderers. Keys, wheel and Cover Flow arrows step the tiles. While tiles show, row drag and row buttons are off.
- Already had it before this row (checked in code: they are collection pages, col_view_shown only excludes source pages and drill levels): Liked Songs, Recently Played (History), Local Files, playlists, albums, artists, composers, formats. Search already has it (library scope, Library view style).
- Still without: source drill levels that list songs (col_view_shown requires drl_n == 0). Not done in this row.

## One implementation
Shared helpers in plugins/ui/desktop/desktop_ui.c: draw_song_tiles (from draw_col_tiles), view_style_click (from the collection chooser click), song_tile_n. Same saved style ui.collection_view and the same d->col_view / d->col_cur.

## Twins
- Text UI: has no collection view chooser, so no twin.
- MUI: has the collection chooser (mui_col_view_shown); the Queue twin is NOT done (needs the canvas grid on the MUI queue page, Amiga-only verification). Open.

## Test
ctest dui-queue (tests/dui/queue.cmake): Queue shows `qviews view=0`, Grid click gives `view=1 tiles=4` with the queue hash unchanged, Cover Flow then List gives `view=0 tiles=0`. Not run (no build). The queue golden (tests/golden/desktop/queue-rgba32-1280x800@1.hash) will change because the frame now has the chooser: refresh with SELECTA_GOLDEN_UPDATE=1 after checking the frame.

## Verification
clang -fsyntax-only clean on desktop_ui.c with its build/sdl/compile_commands.json flags. Not built, not run, no live check. Tile art key for Queue tiles is the entry path (unverified that the art lookup finds covers by path).
