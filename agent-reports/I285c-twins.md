# I285c twins (MUI + text UI install hint)

Searched: desktop_ui.c scope_empty_text (line 10437): looks up the row of the source in scope, sel_uim_src_hint(row), else plain text. Drawn at 10650 and 11241 in place of "No results".
MUI and text UI have no per-source scope (SOURCE_SEARCH * fans out to all), so the twin uses the first row with a hint: new sel_uim_src_hint_any (src/uimodel/sources.c).
- MUI: mui_ui.c empty-state line (state_txt) of the Search view uses s->srcs rows (already filled by SOURCES at open).
- Text: tui_search_submit also sends SOURCES; tui_on_event keeps the hint of each row (cleared when youtube is not missing); tui_search_draw prints it under the chips when the search has no rows.
Verified: syntax-only host compile (-Werror) of sources.c, text_ui.c, mui_ui.c OK.
Unverified: Amiga MUI visuals (rig check needed); text UI not run live; no unit test added.
dui-search-all / dui-search-badge: ran on main tree build/host (existing binaries, not rebuilt): both PASS. Not reproduced; failure 'loading the fixture failed' likely env (net-fixture not running / port busy) in the earlier run.
