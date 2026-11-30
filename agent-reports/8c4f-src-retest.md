# RETEST8-SRC-8C4F: source counts, Jamendo hint, playlists in Sources

Branch fix/8c4f-src-retest, commit 23c9e1f19 (on main b57cb48b9). Design doc:
thoughts/shared/design/2026-10-29-desktop-library-architecture.md, row I678b (sidebar chips, Sources chip).

## Root causes and fixes

1. Playlists in the Sources chip (regression). src/library/db/items.c PART_SOURCE lists registry
   sources plus every id with rows in source_songs. Since I678m (f6aee2ed9) synced HippoPlayer .prg
   playlists store songs under source 'hippo', the SEL_SOURCE_PLAYLISTS_ONLY group, so the union put
   "HippoPlayer" back into Sources. Fix: the reg CTE carries a po flag and the union skips po=1 ids.
2. "18 songs" / "997 songs" on Mixcloud and YouTube. src/engine/engine.c SOURCES reply set the
   "Search only" sub only when songs==0; played search results gave a count. Fix: a search-only source
   (search, no sync) always gets SEL_UIM_SUB_SEARCH_ONLY. Single source of the sidebar sub.
3. Source page header count. plugins/ui/desktop/desktop_ui.c drew "<n> songs" for any source; it now
   draws "Search only" when col_search_only(d).
4. Jamendo page empty with no hint. Chosen: minimal hint line (reuse of draw_empty_state), not a browse
   view: "No songs synced yet. Sync this source, or search it from the top bar." Drawn for an empty,
   ready, synced-kind source page. A Jamendo browse view needs a client id and new API paging; left as
   a follow-up if Johan wants it.

## Tests

New ctest dui-source-counts-8c4f (tests/dui/source_counts_8c4f.cmake): seeds hippo and mixcloud rows
in source_songs, clicks the Sources chip and the Mixcloud and Jamendo rows. Asserts no kind=7
HippoPlayer row, Mixcloud sub [Search only], header count [Search only], Jamendo empty hint. New dump
line collection_head count=[..] empty=[..]. Proven failing on the old main binary at the HippoPlayer row.

Post-fix ctest run NOT yet done: the build waits in buildq (3rd in line). Resume when
scratchpad/src-retest.rc exists, then from build/sdl:
nice -n 19 ctest -j2 --output-on-failure -R '^(dui-source-counts-8c4f|dui-source-page-search-only|dui-sidebar-counts|library-items|engine-library-items|dui-collection-open-touch)$'

## Text UI and MUI

No twin edit. Both read the engine SOURCES sub (src/uimodel/browse.c), so fix 2 reaches them; grep of
plugins/ui/text and plugins/ui/mui found no own song-count or search-only code. Fix 1 is in the shared
library query. Not run on text UI or the Amiga rig (unverified there).
