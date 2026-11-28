# LIST-FILTERS-D4F7e: Filter this list for Playlists list and Queue (MUI 3.8 + text UI)

Status: code written, host syntax-checked only (clang -fsyntax-only, 0 errors). NOT built, NO ctest run (Johan approves every build).

## MUI (plugins/ui/mui/mui_ui.c)
- mui_state fields lf_row, lf_find, lf_show, lf_text, lf_src: lines 408-412.
- Helpers mui_lf_on / mui_lf_sync / mui_lf_apply: lines 1841-1890. Uses sel_uim_lfilter_match.
- Field "Filter this list" built after the addfolder row (CTL_COL_FIND notify, 250 ms debounce via drl_find_due).
- Refresh path calls mui_lf_sync then mui_lf_apply (not for packed styles).
- mui_control_fire maps a clicked/played cell through entries[v].index - window_start.
- Sources: SEL_VIEW_FOLDERS (Playlists) and SEL_VIEW_QUEUE.

## Text UI (plugins/ui/text/text_ui.c)
- tui fields lf_text, lf_src: lines 148-149. Helpers tui_lf_view/hidden/set/step: lines 922-970.
- "/" opens cmd_mode 6 (filter prompt) on those lists (line 1759); submit at 1895; Up/Down skip hidden rows (2110); title "[Filter: x]" (2479); draw skips hidden rows (2506).

## Tests
- tests/m3/text_pages_f.keys (new), tests/m3/text_pages.cmake case f, tests/CMakeLists.txt KEYS_F. Run: ctest -R text-ui-pages (unverified: FOLDER_ADD syntax and that "f" lists folders).
- tests/ui/mui_mac_hook_parity.cmake: needs no entry (globs MUI sources; only hook used is sel_uim_lfilter_match, already counted). Run ctest -R mui-mac-hook-parity.
- No Queue test in the text suite.

## MUI rig check items (Amiga, not done)
1. Playlists list: field "Filter this list" visible; type text, list narrows after ~250 ms.
2. Click/play a filtered row: opens/plays that row, not the unfiltered position.
3. Switch to another source: filter clears and field hides.
4. Queue: same; Up/Down/Remove buttons use adjacent window row (may hit hidden row).

## Limits / veto-able
- "/" on text Playlists and Queue now filters instead of global Search (decision for Johan).
- Window rows only; Grid, Cover Flow, Compact (packed) not filtered in either UI.
- Text page-up/down not filter-aware. MUI pending-click resolve uses window positions.

Ledger proof line: LIST-FILTERS-D4F7e code done, syntax-clean, unbuilt/untested; report agent-reports/d4f7-filters-e.md
