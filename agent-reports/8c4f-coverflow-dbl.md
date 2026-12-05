# 8c4f-coverflow-dbl: dui-tile-dblclick Cover Flow step fails (I1541b)

Branch fix/8c4f-coverflow-dbl, commit 9ab022601 (on main 173d06610). Not compiled, not run.

## Cause
Not the double click path. The failing log ends on `nav page=home ... hist=2 pos=0 arrow_clicks=1`, `flow draws 0`,
`flow cover 0 0 0 0`, `clicks=1 double_clicks=0`: the `click ${vflow}` (Queue chooser segment 1, Cover Flow) landed on the
history Back arrow, the shell walked back to Home, the flow never drew, so the test's front cover centre was 0,0 and the
dclick hit nothing.

- plugins/ui/desktop/desktop_ui.c:5855 queue_style_rect: on a narrow pane (queue_tools_up) the chooser sits on the title row
  (I1557, 6c6d8672a, older than 5d79e9305) right-aligned to mn.x+mn.w-HOME_MARGIN, the same right edge and row as the
  history arrows (nav_arrow_rect ~14993). Segments lay right to left (List, Cover Flow, Grid), so Grid stayed left of the arrows
  (Grid step passes) and Cover Flow lay under Back.
- desktop_ui.c ~19786: the history arrow check runs before the page pointer (queue_pointer), so Back took the click.
- No later commit broke it: since 5d79e9305 only ea2b2366d (forward declaration) touched desktop_ui.c; the test never ran green.

## Fix
queue_style_rect ends left of the arrows on the title row when nav_arrows_shown (right = nav_arrow_rect(d, mn, 0).x - 8),
the same rule col_find_rect uses for collections (I554). queue_find_rect follows (it ends left of segment 0). Grid tile
behaviour unchanged; button-row placement unchanged.
Test: tests/dui/tile_dblclick.cmake now asserts `qviews view=2 tiles=4` and a non-zero front cover size after the Cover Flow
click, so this failure reports the real cause next time.

## Unverified
Build, ctest dui-tile-dblclick, and the other Queue dui tests (golden dui-queue may move if its 1280x800 Queue uses the title
row layout: the chooser and filter field shift left by the arrow width). Mac eye check of the Queue title row.
