# 8C4F: dui-collection-genre fails at collection_genre.cmake:92

Design doc: thoughts/shared/designs/2026-11-30-genres-page.md section 2.2.

## Symptom

`click 1: label Genre: All, shown 3 of 3; a genre must be in force and narrow the list`.
Clicking the Genre chip did nothing.

## Cause (measured)

At canvas 1280 the main region runs from x 220 to x 960, and its content edge is 936 (HOME_MARGIN 24).
The action row holds Play, More, Sort, Tag chip and Genre chip in a single line.
That places the Genre chip at x 884..1060, past the main region's edge.
Its click centre (x 972) falls inside the detail panel, which starts at x 960.
The click went to the detail panel and never reached pls_pointer. The chip also drew over the panel.
The Tag chip has the same overflow.

The layout is the layer at fault. The test is correct and is not changed.

## Fix (commit 91eec5d88, plugins/ui/desktop/desktop_ui.c)

- `col_chips_banded`: true when the Tag and Genre chips do not fit to the right of Sort inside the main content edge.
- `col_chip_first`: when banded, put the chips on their own band below the cover, under the composer "about" lines.
- `col_tag_rect`, `col_genre_rect` and `col_style_rect` use the band. `pls_row_rect` adds `col_chip_band_h`.
  This follows the precedent of the ABOUT_LINE_H band.
- Click, draw and dump all use the same rect functions, so they stay in step.

## Rejected options

- Back row: only 130 px free, and the chip needs 176 px.
- The row above the action row: the source page uses it for the status, sync and toggle row (y 204..244).
- Shrinking the chips: only 52 px free.

## Tests

- After the fix: dui-collection-genre, dui-sidebar-genres and uim-tag-chip PASS.
- Before the fix (reverted file, rebuilt): dui-collection-genre FAILS. The regression test catches the bug.
- dui-collection-page fails at collection_page.cmake:116 (col_field) both before and after the fix.
  The failure is pre-existing and unrelated: opening beta from the sidebar lands on nowplaying. It needs its own row.
