# I1488d: cover overlay only on the portrait still

## Measured (read-only backup of ~/.config/selecta/library.db, deleted after)
- meta cover_photo_backfill = 1; artwork rows with kind 'cover_photo': 2 (37 dz_key albums, 6 ds_composer rows).
- Both marked albums (Huelsbeck Great_Giana_Sisters, Turner Uridium):
  - cover: JPEG 320x320 and 318x318 (square, the hippoplayer.se ?w=320 composer photo) -> real portraits.
  - dz1: JPEG 320x200 (C64 screenshot aspect) -> screenshot, second still of the slide show.
- So 2/2 markers are correct. The backfill suspicion (marks screenshot covers) does not hold for this DB.

## Root cause
The overlay gate was per album, not per shown still: art_is_photo() tested only the SEL_ART_KIND_PHOTO bit of the
album's kinds mask, while cover_draw() cycles the playing song's stills (cover, dz1..dz7). When the slide show moved
to dz1 (the CSDb screenshot) the artist/title scrim stayed on. UI layer (desktop plugin), not the library.

## Fix
- uimodel: sel_uim_art_photo_shown(kinds, n): photo bit set, cover present, and the n-th still is the cover (bit 0).
  Shared so MUI can use the same rule when it gets the overlay.
- desktop art.c: art_is_photo(a, title, frame) uses it.
- desktop_ui.c cover_overlay_text: computes the shown still with the same rule as cover_draw (only the playing song
  cycles; slide.idx when slide.key matches and the album has >1 still), passes it.
- tests/uimodel/search_group_test.c: photo cover at still 0 -> overlay; dz1 screenshot (still 1) -> none; no photo
  bit / no cover -> none.

## Not changed
- sel_art_photo_backfill and its shortcut: no wrong marker exists in the real DB, so no v2 migration and no
  screenshot case in cover_photo_backfill_test (it would test behaviour that is not there). If a wrong marker shows
  up later, the cheap offline discriminator is cover aspect (portraits square from ?w=320; C64 shots 320x200).

## Verified / not
- Verified: measurements above; uim_search_group_test, cover_photo_backfill_test and sel_plugin_desktop_ui build clean; ctest uim-search-group + library-cover-photo-backfill pass.
- Not verified: live Mac look (needs a slide-show switch to dz1 while playing Great Giana Sisters).
