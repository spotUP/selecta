# d4f7 dui-sidebar-radio

Result: no fixture change made. The triage cause is wrong; this is a product-side finding, handed back.

- The test already seeds its own Radios list (tests/dui/sidebar_radio.cmake lines 22-31, sqlite3 into lib.db after the init run, same pattern as the fixture_library.sql load). Scripted runs skip main.c's seed, so the test never relied on it. After my run the lib.db holds playlist 1 "Radios" with 2 entries (radio.modules.pl and example.invalid), as intended.
- Reproduced with the existing build/sdl binary (00:44 on 28 Nov, newer than c03d7e4e9 which titles stream rows): ctest dui-sidebar-radio still fails at line 97, shown=0 for q=[module], want 1 (the chip, open and filter-field checks before it pass).
- Likely cause (unverified): the Radios page filter runs in the engine (COLLECTION_VIEW, order built by coll_order_make from the sort fields in e->rdc_titles / coll_titles, src/engine/engine.c ~9659-9960). Stream URL keys have no songs row; the display title comes from song_briefs via sel_radio_stream_title (src/library/db/folders.c:367, c03d7e4e9), but the engine's sort/filter fields for a playlist page probably come from the songs table only, so "Modules.pl Radio" is never matched. Fix belongs in the engine playlist page's title source (use sel_radio_stream_title when the songs row title is empty), not in the test.
- Commit: none. Branch worktree-agent-a020ca88ae30cce63 holds only this report and the ledger line.
- Unverified: the engine title-source claim (read only ~25 calls, no debugger, no build).
