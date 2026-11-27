LEDGER PROOF: LIST-FILTERS-D4F7d, branch worktree-agent-a6e73e20d9714dd52, commits see `git log` (subject ends "(LIST-FILTERS-D4F7d)"), report agent-reports/d4f7-text-filter.md. Code only, not built, not tested.

# Text UI list filter (LIST-FILTERS-D4F7d)

Changes (plugins/ui/text/text_ui.c):
- tui_coll_line (song branch): shown position i maps through pg->order to the stored row; i >= pg->shown returns 0. QUEUE_ADD on Enter therefore queues the picked row of a filtered list.
- tui_page_count: song count is pg->shown when an order exists.
- new tui_view_find: sends `COLLECTION_VIEW "<text>" <sort> <descending>` (same verb as desktop col_changed, keeps the page sort), strips quotes/backslashes, resets the cursor, stores the text in pg_find so the existing header shows "[Filter: ...]".
- tui_page_key: "/" now opens the prompt on any collection page that is drill-filterable or has an order; cmd_mode 6 submit picks drill find (source levels) or tui_view_find. No new matcher: the engine filters via sel_uim_lfilter_match (collorder.c).

Test: tests/m3/text_pages_e.keys, case e in tests/m3/text_pages.cmake, KEYS_E in tests/CMakeLists.txt (text-ui-pages): artist page, "/Ambient", expects "Filter: Ambient" and no "Techno Pulse".

Unverified: nothing built or run. The absence check can pass vacuously if the artist page lists song rows only after briefs load; the key sequence mirrors case c. Shelf rows (albums) are not filtered, as on the desktop. Playlist pages (no collection page) have no filter here.
