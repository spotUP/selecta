# VIEWSW-D4F7 MUI Queue view chooser

Commit 4a67b021f (branch worktree-agent-a103f3873ec30c79c), file plugins/ui/mui/mui_ui.c. Unbuilt, rig check open.

## What
- Queue page (queue view on the list pane, mui_queue_page) shows the existing mode row style buttons (Grid / Cover Flow / List, same table as the Library chooser, filtered by mui_view_style_mask like the Library page).
- The buttons on the Queue set col_view and save ui.collection_view (the same key and handler as the collection chooser, same as the Mac Queue).
- col_view != 0 on the Queue turns grid_on; mui_grid_refresh draws the queue window rows as tiles (flow when col_view == 2). Canvas input is the Library path (VIEW_CURSOR / VIEW_ACTIVATE), so the list's row drag is off while tiles show (list hidden), as on the Mac.
- Config read extracted to mui_col_view_load (collection page + Queue).

## Pre-existing break fixed
main did not compile for m68k: local static mui_col_view_line (LIST-FILTERS-D4F7c, 5 args) clashed with map/mui_route.h mui_col_view_line (4 args). Renamed the local one mui_col_filter_line. Note: the Sort button (CTL_COL_SORT) still sends the map's 4-arg line without the descending flag; unverified whether that drops a desc sort.

## Check
m68k-amigaos-gcc -fsyntax-only with build/amiga/compile_commands.json flags, light lane, rc 0, no warnings.

## Open
Amiga build + rig check: Queue page, click Grid (tiles of the queue songs), Cover Flow (strip), List (rows back); double click a tile plays that entry. Unverified: VIEW_WINDOW resize on the queue view keeps the queue scroll correct.
