# I1521a-DRILLCOL: drill song rows carry year and group

Date 2026-11-25. Branch worktree-agent-a46fe58d4a969bad8, fast-forwarded to main 3d1f249a first (the base was 782 commits behind).
Design: thoughts/shared/designs/2026-11-25-i1521-source-browse.md sections 3-5. Background: agent-reports/I1521a-ROWEXT.md.

## Where the change went, and why not into DRILL_SONG
Widening `DRILL_SONG` (src/library/db/items.c:436) would not reach any UI. The engine reader `coll_song_row` (src/engine/engine.c)
keeps only key and plays in the page rows, and puts title/artist/album/added/duration into a sort-only meta. That reader is
shared with the SEL_COLL_SONGS and DeepSID 8-field rows, so it cannot read an extra field. Every UI resolves display data for a
page song through the posted `song_briefs` read: desktop `pls_briefs_follow`, text and MUI through src/uimodel/briefs.c.

So the year and group are added to the one producer of song display data, the `song_briefs` answer. It now has 6 fields per song,
"title\0artist\0album\0album id\0year\0group\0". The year is "" when it is 0 or NULL, and the group is songs.publisher.
This reuses the year/publisher columns that sel_catalogue_song already fills. DRILL_SONG and the SEL_COLL_DRILL row contract do not change.

## Changed readers and producer
- Producer: src/library/db/folders.c `song_briefs` (SQL + 6 fields); comments in src/library/db/db.h, include/selecta/engine.h.
- Engine: no code change. sel_engine_song_briefs(_post/_take) pass the buffer through.
- Shared uimodel (text + MUI): include/selecta/uimodel/briefs.h adds the `SEL_UIM_BRIEF_*` field enum and `sel_uim_briefs_field()`.
  In src/uimodel/briefs.c the stride is now SEL_UIM_BRIEF_FIELDS, and `sel_uim_briefs_title` calls the field reader.
  text_ui.c and mui_ui.c need no edit. I1521c/d read the Year and Group columns with `sel_uim_briefs_field`.
- Desktop: plugins/ui/desktop/desktop_ui.c `pls_meta_row` gets `year` and `group`, and `pls_briefs_follow` parses both
  and advances past group.

## Tests
- tests/uimodel/briefs_test.c: 6-field answer; year/group/artist via sel_uim_briefs_field, empty field and bad field id give NULL.
- tests/engine/library_nowait_test.c: Alpha has year 1994 / publisher Razor and both are asserted. The unknown key is now 6 empty strings.
  Gamma's NULL year/publisher are empty.
- tests/library_source_drill_test.c: the first song key of the "year songs" (1990) and "group songs" (Group 5) drill levels is looked up
  with sel_library_song_briefs, and the test asserts year "1990" and group "Group 5".

## Syntax check
`cc -fsyntax-only` with the flags from build/host/compile_commands.json (include paths pointing at the worktree) on folders.c,
briefs.c, desktop_ui.c and the 3 tests: rc=0, no warnings. Not built, tests not run.

## Risks
- The briefs stride changed for every collection page (playlist, composer, search, drill), not only drill pages. All parsers
  in the tree were updated (grep of song_briefs / sel_uim_briefs over src, plugins, tests, apps). An out-of-tree parser would misread.
- The per-song buffer bound stays 448 bytes (desktop brf_cap, sel_uim_briefs_cap). Long title+artist+album+group can hit it sooner.
  song_briefs then stops the list, and the remaining rows fall back to file names (existing behaviour).
- Year and Group now work on every page that briefs its songs, not only drill pages (a side benefit for I1521c).
- Not built, not run, not seen live.
