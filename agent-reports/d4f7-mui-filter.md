LEDGER PROOF: LIST-FILTERS-D4F7c, code only, not built. Commits: see `git log` on branch worktree-agent-a3bf92516bf963994 ("Add the list filter field to MUI collection pages (LIST-FILTERS-D4F7c)"). Report: agent-reports/d4f7-mui-filter.md

# MUI list filter (LIST-FILTERS-D4F7c)

Twin of Mac "Filter this list" (62c338c12). All in plugins/ui/mui/mui_ui.c:
- state: new `col_find_key[128]` next to drl_find_due.
- placeholder of s->col_find is now "Filter this list" (mui_ui.c ~2067).
- new helper `mui_col_view_line(text, sort, desc, out, cap)` (before mui_col_row): builds `COLLECTION_VIEW "<text>" <sort> <desc>` (quotes dropped, like Mac field_edit). Sends desc too so a descending sort is kept (Mac sends only sort; the engine's third arg defaults to 0).
- mui_sync serial block: non-group pages hide the crumb buttons, clear the field and the pending debounce when pg->key differs from col_find_key; field shown when pg->songs > 0 || source page || pg->filter non-empty (stays visible when a filter yields 0 rows). The field lives in col_crumb_grp, so that group is now shown on non-group pages whenever the field is.
- tick: after the existing group-page filter, a new block applies the debounced text on non-group pages via mui_engine_line (same 250 ms drl_find_due debounce, CTL_COL_FIND notify reused).
- Reused: col_find, mui_find_live_notify, drl_find_due, mui_str_utf8, engine COLLECTION_VIEW (engine resets coll_filter on open, engine.c:8682). No new matcher.

Unverified (not compiled, no tests run): no host test covers this MUI area (mui_ui.c is Amiga-only; tests/ui/mui_*.cmake are text greps, not run). Check tests/ui/mui_mac_hook_parity.cmake still passes.

Rig check must look at:
1. Open an album/playlist page with rows: "Filter this list" field visible top right of the crumb row, no stray crumb buttons.
2. Type text: after ~250 ms the rows narrow, sort kept; clearing restores all rows.
3. Open another page: field is empty. Open a source page (HVSC, Modland): field visible, filters the loaded rows only.
4. Filter to zero rows: field stays. Drill group pages (DeepSID Charts, Modland Formats) behave as before, crumbs reappear.
5. Layout: crumb row on non-group pages shows only the field (spacer Rectangle pushes it right); check it is not cut off or leaving a blank band when hidden.
