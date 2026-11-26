# I285o4b YouTube cover aspect (centre crop)

- Branch: worktree-agent-aafc70f0134e4ee2e (fast-forwarded to main c54fd22e first; it was behind I285o4)
- Code commit: 47915160
- State: coded, not built. Host test compiled and run standalone (cc + gui_image.c + gui_draw.c): OK image_square_crop.

## Root cause
- src/gui/image/gui_image.c:181 `sel_gui_image_fit_square` letterboxes every cover (I1384c: whole picture, black bars).
  Called from plugins/ui/desktop/art.c load_album (tile, thumbf144) and big_worker (big cover), plugins/ui/mui/map/mui_grid_art.c load_thumb.
- src/library/db/art_scrape.c:580 `yt_thumb` stores the raw ytimg JPEG (maxresdefault 16:9, or hqdefault 4:3 with baked black bars).
- So a YouTube cover showed as a small barred strip in the square (hqdefault: double bars). I found no path that stretches
  non-uniformly (square tile into square rect). Unverified whether some view draws into a non-square rect.
- MUI plugins/ui/mui/mui_cover_image.c cropped all covers (`mui_image_square`): mismatch with the Mac fit for Demozoo stills.

## Fix
- New shared `sel_gui_image_square_crop` / `sel_gui_image_fill_square` (gui_image.c/.h): centred square; `video=1` also limits
  the side to w*9/16 so the hqdefault bars are cut.
- New `sel_uim_art_video_cover(art, album)` (src/uimodel/features.c): negative dz id whose `dz_key` row starts `youtube:`.
- Mac art.c (tile + big) and MUI grid tiles + MUI cover image: video -> fill, else fit. Video tiles cached under `thumbv144`
  so already-written fitted thumbf144 rows are not reused.
- `mui_image_square` delegates to `sel_gui_image_fill_square(..., 0)` (same behaviour).
- MUI cover image, non-video covers: crop -> fit (letterbox), matching Mac and Johan's I1384c choice.
- Text UI: exempt (RULES item 9, no covers).

## Test
- tests/dui/image_square_crop_unit.c, ctest `dui-image-square-crop`: crop rects for maxres, hqdefault, wide, tall, square;
  fill of an hqdefault-shaped frame keeps no bar pixel.

## Unverified
- Full build, ctest in the build tree, Mac live look, MUI rig look.
- MUI Demozoo covers now letterbox instead of crop: visible change on Amiga, needs a rig check.
- A saved YouTube song whose real album row (positive id) holds the cover is not detected as video; only dz-id covers are.
- Report could not be written to the main checkout (worktree isolation); it is committed on the branch. Ledger row not edited (same reason).
