# I1488 cover overlay (Mac desktop, unbuilt, unseen)

Provenance finding: the artwork table (album_id, kind) had NO record of where a cover came from. A DeepSID composer photo (composer_art, I1440i) is
stored through still_add as plain 'cover', identical to a screenshot or album art. So a marker was needed.

Change (reuses the existing kinds mask path: art_kinds -> sel_ui_art.kinds -> desk_art entry kmask):
- art_scrape.c composer_art: when the photo becomes the cover (no 'cover' row yet) also writes a 'cover_photo' marker row.
- art.c art_kinds: reports it as SEL_ART_KIND_PHOTO (1<<9, ui.h). sel_uim_art_frames only counts bits 0..7, so the slide show is unaffected.
- desktop art.c/.h: art_is_photo(art, title).
- desktop_ui.c: cover_overlay_text (scrim over bottom third, artist small, title large, SCRIM/TEXT tokens, draw_text ellipsizes), called from the Now Playing
  panel (after the np_fade strips, only when a real cover drew) and the Now Playing page. Gate: photo marker AND ar.w >= 200 logical px.
  Not applied to 6492 (round composer avatar), grid, shelf, queue, bar, sidebar. Counter cover_overlay, dump line "cover_overlay n=".

Gaps:
- Covers scraped before this change have no marker: they get no overlay until their stills are re-fetched (dz_step skips songs that already have a cover).
- Only composer_art marks photos; other artist-photo sources (if any) are not marked.
- No host test added: needs a fixture db with a cover_photo row; the dump counter is in place for one.
- TEXT token over the dark scrim assumes a light-on-dark theme; check a light theme.
- Page cover (ar.w large) also gets it; Johan said "album/page cover" so this is intended.
