# I1521a-ROWEXT: listing sink row_ext (album, year, group) -- not coded, premise wrong

Date 2026-11-25. Branch worktree-agent-a0cd03c43aa299292 (fast-forwarded to main e4b7bd53 first; the worktree base 6bf6d416
predated the search sink row_ext).

## Finding
`sel_listing_sink` (include/selecta/source.h:17-20) is dead. Adding `row_ext` to it reaches no song row.
- Proof 1 (callers): `grep -rnE "(->|\.)listing\b" src plugins apps tests` finds nothing. No host code calls `sel_source.listing`.
- Proof 2 (structure): every `static const sel_source` initializer (3 in src/library/sources, 22 in plugins/sources,
  plugins/sources/ytdlp_site/ytdlp_site.inc) puts NULL in the `listing` slot (right after `tags`).

Catalogue rows actually reach the library through `sel_catalogue_song` (include/selecta/catalogue.h), which already
has `album`, `year`, `group` (stored in `songs.publisher`, src/library/sources/sync_services.c:214) and `chip`, added by I1521a.
Sources already filling it: keygenmusic `group` (keygenmusic_sync.c:191), zxart `year` (zxart_sync.c:538), hvsc
`sid_author`/`sid_released` split by the host into artist/group/year (hvsc_sync.c:129-130), catrave album/year, dlna/archiveorg album.

## What is really still open (the gaps behind the old report's "song rows still emit key, name, artist, album")
1. Output side: drill song rows (`DRILL_SONG`, src/library/db/items.c:436) select key, name, artist, album, 0. No year or
   group column, so I1521c columns cannot show them. Changing it alters the 5-column SEL_COLL_DRILL row contract
   (include/selecta/library_item.h:31) that the engine and UIs read.
2. Input side: modland (core sync in src/library, not the catalogue service) sets no album from the path. The design's
   "modland album from path" is undone.
3. Design doc section 5 item 1 should say `sel_catalogue_song` instead of `sel_listing_sink.row_ext`; the sink could be deleted.

## Files touched
This report only. No code, no build, no syntax check (nothing to check). No test.
