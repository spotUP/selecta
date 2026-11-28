# I1560 Albums chip says "Nothing here yet." (agent a1448e68)

Cause (a code defect, confirmed by reading the code): plugins/ui/desktop/desktop_ui.c:13355 drew
"Nothing here yet." for chips 2+ (Albums, Artists, Composers, Sources, Local) whenever side_n == 0.
It did not check side_loaded or side_inflight. The chip's list read runs async in the library worker
(side_lib_reload, about line 12921) and takes seconds on a big library. So the text showed before
the rows came back.

Fix: commit fccb4f39e on branch worktree-agent-a1448e683a0b2a904 gates the text on
side_loaded && !side_inflight. Syntax-only check is clean (build/sdl compile_commands, worktree includes).

Unverified: Johan's data. His library.db was not read. If Albums stays empty after the read
finishes, the albums table itself is empty for his songs. Suspects:
- Songs that exist only in the attached read-only index db (idx.songs) never feed the albums table.
  The triggers are on main.songs (src/library/db/schema.c:200-226), and PART_ALBUM in
  src/library/db/items.c reads only main albums.
- His songs carry no album tag.
- side_lib_apply filters the 64-row list by the library filter text, so a typed filter can empty the chip.

Not done: no host test was added (over budget). Still needed: a Mac build, then the dui sidebar
tests (dui-collection-page, dui-sidebar-*), then a Mac live check with a big library.
