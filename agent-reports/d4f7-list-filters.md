# LIST-FILTERS-D4F7: a search filter for every list (I851)

Johan 2026-11-27: "a search filter for every list". The change reuses the collection field (col_field_shown, col_key,
col_changed, COLLECTION_VIEW "<q>" <sort>). The Radio Browser filter uses the same field (c47e74175, 5865ef26d).

## Mac list pages (static inventory; no binary built, dumps not inspected live)

| Page | Filter |
|---|---|
| Sidebar Your Library, every chip (Artists, Playlists, Albums, Sources...) | yes, lf field "Search in Your Library" |
| Library page | yes, tl_draw field (I611 note: its rows may not be filtered) |
| Collection pages: playlist, album, artist, composer, format, radio, non-searchable source, drill lists (I1235) | yes, col field |
| Searchable source pages (HVSC, Modland, Modules.pl, archive.org, Jamendo, ccMixter...) | was missing (I1229a hid it); now yes, "Filter this list" (62c338c12) |
| Playlists list page (draw_playlists, pls_id==0) | missing; ledger row below |
| Queue page | missing; ledger row below |
| Browse / Shelf | tile grids, out of scope |
| Search page | is a search |
| Settings | not a list |

The brief's "Artists page" covers two places: the sidebar Artists chip and the artist collection page. Both already filter.

## Change (62c338c12)

- plugins/ui/desktop/desktop_ui.c: col_field_shown() = col_tools_shown() || drl_filterable(). On a searchable source page the
  placeholder reads "Filter this list". The field filters the loaded rows. The top bar still searches the catalogue (I1224).
- src/uimodel/browse.c, include/selecta/uimodel/browse.h: sel_uim_radio_source removed (no caller left).
- tests/dui/source_page_search.cmake, tests/dui/topbar_search_from_source.cmake: the field=0 assertions are now field=1.

## Risk

This reverses I1229a. Johan once read the local field as a catalogue search ("hvsc returns no hits for jammer"). The only
mitigation is the placeholder text. Johan should confirm on Mac.

## Unproven

- No build (Johan's go pending). Only cc -fsyntax-only -Wall -Wextra ran, on desktop_ui.c and browse.c: clean.
- The two edited dui tests were not run. There is no new dui test that types into the source page filter.
- The text UI and MUI twins are not done (rows below).

## Ledger rows

- [ ] LIST-FILTERS-D4F7 Mac: list filter on searchable source pages done 62c338c12 (syntax-check only; needs build + dui-source-page-search + dui-topbar-search-from-source + Johan Mac look at the HVSC page "Filter this list"); remaining Mac pages in rows a/b
- [ ] LIST-FILTERS-D4F7a Mac Playlists list page filter: field right of the Name field (pl_q/pl_qlen/pl_find_edit), skip rows by sel_uim_lfilter_match in draw_playlists + pl_row_at, key route like col_key, dump line, dui test next to sidebar_radio
- [ ] LIST-FILTERS-D4F7b Mac Queue page filter (same pattern as a)
- [ ] LIST-FILTERS-D4F7c MUI 3.8 twin: show s->col_find on every collection page with rows and on source pages, not only drill levels (mui_ui.c ~3673); non-group pages send mui_col_view_line(text, pg->sort) from the drl_find_due tick (gate ~3711); clear the field when pg->key changes (new col_find_key[128]), not on serial change; rig check
- [ ] LIST-FILTERS-D4F7d Text UI twin: "/" on every collection page sends COLLECTION_VIEW; tui_coll_line and the play positions must map through pg->order (today rows are read directly)
- [ ] LIST-FILTERS-D4F7e Playlists list page + Queue twins in MUI and text UI (after a/b)
