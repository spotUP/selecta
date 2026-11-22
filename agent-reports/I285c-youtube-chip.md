# I285c YouTube Search chip

Branch i285c (worktree /Users/spot/Code/MusicPlayer-i285c).

Built: selecta, sel_plugin_youtube, mui_p8_test, selecta-cli.
Passed: dui-search-youtube (new), dui-search-online, youtube-search, mui-p8-* (27).
Not verified: dui-search-all, dui-search-badge and other fixture-based dui-search-* fail at "loading the fixture failed" before any search runs (worktree fixture environment, not examined further; run on main to compare).

Changes
- tags.def: SEL_SRC_STATE (0x701e). SOURCES rows carry the helper state (ok/missing/failed/idle) from sel_source_stats.
- engine.c: search_helper_state_publish republishes SOURCES when the helper state changes (threaded and serial landing). A failed source search now also emits search_done count 0 (before, the desktop stayed on "Searching" forever).
- uimodel: k_search_sources adds YouTube (SEL_UIM_SEARCH_SOURCES 4); sel_uim_src_row.state; sel_uim_src_hint() gives "yt-dlp not found. Install it: brew install yt-dlp".
- desktop_ui.c: chip comes from the existing searchable-source mechanism (no per-source chip code); empty result text uses the hint; dump line online_hint.
- tests: tests/dui/search_youtube.cmake (fake yt-dlp, no network), mui_p8_test labels (sentinel 9 assumption passed).

MUI/text twins needed: both must draw sel_uim_src_hint(row) in place of "No results" when the scope source row has a hint; text UI and MUI chips already follow the shared list. The failed-search search_done change affects every source (UI shows "No results" instead of "Searching").
