# d4f7 dui-sidebar-radio filter fix (NIGHT-D4F7-RADIO)

Root cause: the playlist page rows come from the SEL_COLL_SONGS playlist query in src/library/db/items.c (build_sql, the
SEL_LIB_ITEM_PLAYLIST branch: `LEFT JOIN songs s ... IFNULL(s.name,'')`). A stream URL entry has no songs row, so its name field is
"". The engine's coll_song_row (src/engine/engine.c ~9066) copies that field into the page sort/filter fields (coll_titles), so
coll_order_make filtered "module" against "". The visible title came from a different path: song_briefs
(src/library/db/folders.c:367) falls back to sel_radio_stream_title. Two title sources for one row.

Fix: src/library/db/items.c, new collection_song_row wraps collection_row for SEL_COLL_SONGS reads in sel_library_collection:
when the name field is empty and sel_radio_stream_title(key) answers, the row is delivered with that title. Same function, same
rule as song_briefs, so sort, filter and the shown title agree on every UI that reads the playlist page (desktop, text, MUI).
Drill reads (sel_library_source_drill, other row shape) are untouched.

Test: tests/library/radios_seed_test.c checks the Radios page's first row (sel_library_collection, SEL_COLL_SONGS) is titled
"Modules.pl Radio". No test expectations changed.

Verified: cc -fsyntax-only -Wall -Wextra clean for items.c and radios_seed_test.c (compile_commands.json flags).
Unverified: library-radios-seed and dui-sidebar-radio not run. A hand link against build/sdl failed because the main Mac build
(buildq, main 442a8c90d) was rewriting the archives at the time. Both need one run after the next build from main that includes
this commit: ctest -R 'library-radios-seed|dui-sidebar-radio'.
