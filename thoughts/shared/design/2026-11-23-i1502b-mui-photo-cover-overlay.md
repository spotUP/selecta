---
date: 2026-11-23
row: I1502b
track: Amiga (MUI 3.8)
twin of: I1488, I1488d, I1488f (Mac desktop)
status: design, not built, nothing seen on a rig
---

# I1502b: MUI twin of the artist-photo cover overlay

## Hard truth first

- The Mac gate "cover at least 200 logical px wide" cannot be copied as a number: the MUI cover canvas has a minimum of 8 px and
  takes what its art frame gets (canvas_askminmax, mui_canvas_class.c:550). The MUI gate is "the bottom third holds two text
  lines" (section 3). Default chosen here, Johan may veto.
- MUI has one font per window, so the Mac 24 px semibold title / 14 px artist becomes window font bold / window font plain, cut
  with TextFit. The Mac shrink-before-ellipsis (overlay_fit_px) has no twin. Named difference, not a defect to chase.
- MUI hard-cuts between stills (mui_cover_tick comment, mui_ui.c:3645), so the overlay switches with the still. That equals the
  Mac end state of cover_overlay_weight (t >= 65536: weight is 0 or 65536). No fade is designed here.

## 1. What the Mac does (source of truth)

- Rule: `sel_uim_art_photo_shown(kinds, n)` (src/uimodel/features.c:151): photo marker bit set, cover present, and the n-th still
  is the cover. Tested in tests/uimodel/search_group_test.c:80.
- `art_is_photo` (plugins/ui/desktop/art.c:494) feeds it the album kinds mask and the shown still.
- `cover_overlay_text` (desktop_ui.c:2220): shown still = slide.idx only when the song is the playing one, has more than one
  still and slide.key matches, else 0. Scrim = SCRIM token over the bottom third, strips of 2 px, alpha 0 at the top of the
  third rising to 217 (85 percent) at the bottom. Title (TEXT token, semibold) on the bottom line, artist (TEXT_MUTED) above it,
  12 px pad. Only on the Now Playing panel and page cover; never on bar, grid, shelf, queue, sidebar.
- Counter `cover_overlay`, dump line `cover_overlay n=`.

## 2. Owner on the MUI side

The class **Selecta_Canvas in single mode** (`mui_canvas_cover_new`, mui_canvas_class.c) owns scrim and text, in its `MUIM_Draw`
(`canvas_draw`, line 482). Reason: it is the only place that knows the drawn size (the gate), it already draws the cover on both
screen kinds, the spinner over it and Text() lines over it (`canvas_label`). No new class, no new object, no MUI 4 feature.

Only `s->np_cover` gets it. `s->bar_cover` and `s->col_photo` never do (same as Mac: panel/page cover only). MUI has no separate
Now Playing page cover, so one object is the whole surface.

The image words stay untouched (bar_cover shares them), the scrim is drawn at draw time:

### RTG (Picasso96, `d->rtg`)

After `mui_canvas_draw_art` and the spinner, before `mui_canvas_push`: the same strip ramp the Mac draws, into `d->mc->c` with
`sel_gui_scrim`. True alpha, pixel rule identical to the Mac. To keep one source, the Mac loop moves to
`sel_gui_scrim_ramp(c, r, rgb, peak_alpha, strip_px, weight_q16)` in src/gui/draw/gui_draw.c and `cover_overlay_text` calls it
(alpha per strip stays `(peak * (i + 1) / n) * weight >> 16`, so Mac pixels do not move). Cost: one third of the cover blended
per redraw, and the single canvas redraws only on a change (set_cover/set_image/set_spin dedupe).

### Palette screens (AGA/ECS, no alpha)

Ordered-dither stipple of one pen, applied to the cached pen image `d->chunky` in `canvas_aga_image` right after the pen map
(the loop at line 258), so it runs once per size, never per draw:

    row r of the bottom third (0 = top), third = side / 3
    alpha = 217 * (r + 1) / third
    pixel (x, y) becomes the scrim pen when  bayer4[y & 3][x & 3] * 16 + 8 < alpha

- Same Bayer matrix the cover remap uses (`g_bayer4`, map/mui_canvas.c), so the stipple lines up with the cover dither.
- Scrim pen = the already held cube pen nearest the SCRIM token: index `r * 9 + g * 3 + b` with level `(channel * 2 + 128) / 255`
  (black for the stock theme, cube index 0). No new pen is obtained, nothing to release.
- At the text lines about 13 of 16 pixels are the scrim pen: the text reads on near-solid dark, the photo still shows through
  as on the Mac. Cost on 68020: one compare per pixel in a third of the cover (128 px cover: about 5500 compares), once.
- Overlay on/off frees `d->chunky` (not `d->idx`): the cheap nearest scale reruns, the dither remap does not.
- OS 3.0 or no memory: `canvas_aga_image` returns 0, the tint cover draws, no overlay (there is no photo on screen).

### Text (both screen kinds)

graphics.library `Text()` in the window font after the image is on screen, the `canvas_label` / `canvas_text` pattern (TextFit
cut, left pad 4, bottom pad 4): title in FSF_BOLD (SetSoftStyle) on the bottom line, artist plain on the line above. Pens:
`canvas_pen` (ObtainBestPenA, released after the draw as the spinner does) for the TEXT token (title) and TEXT_MUTED (artist).
Artist line skipped when empty. When the overlay draws, `canvas_label` is not drawn (RTG draws it over real covers today: the
title would show twice).

## 3. Gate (when the canvas draws it)

All of: overlay strings set by the UI (section 4), a real image drew (`d->img != NULL`, and on AGA `canvas_aga_image` returned 1),
and `side / 3 >= 2 * TxHeight + 8` with `side = min(width, height)`. Pure function in the map so the host tests it:

    int mui_photo_overlay_fit(int32_t side, int32_t txh, int32_t* title_base_off, int32_t* artist_base_off);

Topaz 8: covers from 72 px. Below the gate nothing is drawn (no scrim without text).

## 4. Wiring in mui_ui.c (the sel_uim_ hook)

New canvas call (mui_canvas_class.h), deduped like `mui_canvas_set_spin`:

    /* I1502b: artist and title over a photo cover; title NULL takes it away. Colours 0x00RRGGBB. */
    void mui_canvas_set_overlay(Object* obj, const char* artist, const char* title, uint32_t scrim, uint32_t ink, uint32_t muted);
    int  mui_canvas_overlay_shown(Object* obj); /* 1 = the last draw drew it (rig stat) */

In `mui_cover_tick` (mui_ui.c:3649):

- keep the kinds: new field `uint32_t slide_kinds` set next to `s->slide_frames = sel_uim_art_frames(kinds)` (line 3669).
- after the slide step, every tick:

      shown = s->slide_frames > 1u && strcmp(s->slide.key, so->path) == 0 ? s->slide.idx : 0u;   /* the Mac rule */
      on = sel_uim_art_photo_shown(s->slide_kinds, shown);
      mui_canvas_set_overlay(s->np_cover, on ? s->np_buf[1] : NULL, on ? s->np_buf[0] : NULL, SCRIM, TEXT, TEXT_MUTED tokens);

  This call must also be reached when `slide_frames <= 1` (a photo cover with no screenshots) and it covers a marker that
  arrives later (the kinds cache refreshes on `library_serial`). np_buf[0] / np_buf[1] are the tidied Title / Author lines the
  panel already shows (line 2950); a blank placeholder (" ") counts as empty.
- early returns above it (no path, no art) call `mui_canvas_set_overlay(s->np_cover, NULL, NULL, ...)` so a stopped player
  shows none.
- stat: `slide_stat` gets ` overlay=%u` from `mui_canvas_overlay_shown` (twin of the Mac `cover_overlay n=` dump line).

Builder checks the call order once: the song-change image set (line 2971) and `mui_cover_tick` run in the same refresh; if not,
the old song's text can sit on the new cover for one refresh and the sync is also called at line 2976.

## 5. Parity test

`sel_uim_art_photo_shown (` then appears in plugins/ui/mui/mui_ui.c, which tests/ui/mui_mac_hook_parity.cmake scans. Remove
this line (tests/ui/mui_mac_hook_parity.exempt:88), the test fails on a stale line:

    sel_uim_art_photo_shown gap I1502b: photo cover overlay only while the portrait still shows (I1488d) has no MUI twin

## 6. Build rows (sonnet, one row at a time, each with its test)

Every build goes through the queue, after Johan's go:
`~/.claude/bin/buildq --purpose "<session>: I1502b <row>" -- nice -n 19 cmake --build <dir> -- -j3`. No rig, no audio until R5.
Never touch ~/Code/UP-Term beyond rig.py / ami.py. Delete scratch over 10 MB before reporting.

- **R1 shared ramp.** `sel_gui_scrim_ramp` in src/gui/draw/gui_draw.c + gui_draw.h; desktop `cover_overlay_text` calls it.
  Test: new case in the gui draw host test (alpha of first / last strip, weight 0 draws nothing, weight 32768 halves) and
  `ctest -R dui-cover-slideshow` unchanged (Mac pixels must not move; goldens only at push, memory ratchet-only-before-push).
- **R2 map functions.** In plugins/ui/mui/map/mui_canvas.c/.h: `mui_photo_overlay_fit` (section 3) and
  `void mui_cover_stipple(uint8_t* chunky, int32_t side, uint8_t pen)` (section 2 formula) and the nearest-cube-index helper.
  Test: new `mui_canvas_test photo-overlay` + `add_test(NAME mui-photo-overlay ...)` in tests/CMakeLists.txt:747 block: fit
  false at side 71 / true at 72 for txh 8, baselines inside the third; stipple leaves the top two thirds untouched, bottom row
  has 13 of every 16 pixels = pen, density never falls from one row to the next; NULL / side < 3 is a no-op.
- **R3 canvas class.** `mui_canvas_set_overlay`, `mui_canvas_overlay_shown`, the draw in both branches of `canvas_draw`, the
  chunky invalidation, `canvas_label` suppressed while it draws, strings freed in `canvas_dispose`.
  Test: Amiga 68020 cross build of sel_plugin_mui_ui clean (-Werror -Wshadow); `ctest -R "mui-canvas|mui-grid|mui-flow"`
  unchanged (grid and flow paths must not move).
- **R4 wiring.** Section 4 in mui_ui.c, exempt line removed (section 5), ledger row ticked with the commit.
  Test: `ctest -R "mui-mac-hook-parity|uim-search-group"` green; put the exempt line back once by hand to see the parity
  test go red on the stale line, then remove it again.
- **R5 rig check, once, at the end of the batch (rig 2, `--ram 256`, silent, purpose text "<session>: I1502b photo overlay").**
  Song: Huelsbeck "The Great Giana Sisters" SID (has the cover_photo marker and a dz1 screenshot, agent-reports/I1488d).
  PASS: stat `overlay=1` at `frame=0`, `overlay=0` at `frame=1`, back to 1 when the slide show returns to the portrait; a song
  with a plain cover shows `overlay=0`. Then one shot each on an AGA screen and an RTG screen, judged by a sonnet image agent
  with a crop of the bottom third (title bold bottom line, artist above, readable, no second title from canvas_label, bar
  cover without overlay). Shots deleted after the verdict; rig stopped and its build dir deleted.

## 7. Not designed (skipped on purpose)

- Crossfade of the overlay (needs the MUI still crossfade first; the ramp already takes a weight).
- A larger overlay font or shrink-to-fit (one window font in MUI).
- Light theme ink: TEXT token over a dark scrim is dark-on-dark on a light theme. Same open gap as the Mac
  (agent-reports/I1488-cover-overlay.md), fix belongs in the shared theme, not here.

## 8. Unverified

- Real size of the np_cover art frame on a 640x256 screen (decides how often the gate passes); not measured, no rig used.
- Stipple readability on a 16-colour or smaller screen where ObtainBestPen returns poor matches. If R5 shows unreadable text
  on AGA, raise the peak alpha for palette screens only (one constant in `mui_cover_stipple`).
- Call order of the song-change image set and `mui_cover_tick` (section 4, last paragraph).
- Value of the SCRIM token in the MUI themes (assumed near black).
