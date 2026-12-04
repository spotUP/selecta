# MODLAND-WHEEL-8C4F: Modland list scrolls too slowly with the wheel

Branch fix/8c4f-modland-wheel, commit 3473785da. Not built (main builds once).

## Cause
- plugins/ui/desktop/desktop_ui.c desk_gesture, collection page branch (was ~line 20048, "I633: the playlist's songs scroll a row a notch"):
  `if (ev->dy < 0 ...) d->pls_scroll++; else ... d->pls_scroll--;` -- one row slot per wheel event, the delta ignored.
  macOS sends one event per notch with an accelerated delta (SDL ceils it to a whole number), so a fast spin of
  5-10 notches' worth still moved 1 row on Modland/playlists, while other lists moved 16 px * delta.
- Every other list used `dy * SCROLL_NOTCH` (16 px a notch, half a 32 px row): slow at Spotify standard too.

## Fix
- New `wheel_px_q16(dy)` (next to home_scroll_y): whole-number delta (mouse notch) = 3 * SONG_ROW_H = 96 px a notch;
  fractional delta (trackpad) = SCROLL_NOTCH (16) px a unit, unchanged. Used by every wheel path (Home, sidebar,
  Now Playing pairs, Song Information, Settings, Search, Browse, Queue, Songs, Library, collection page).
- Collection page: `pls_wheel_q16` accumulator gathers the pixels into whole 32 px slots, remainder kept; ends in
  pls_scroll_set (clamped). MODLAND-JUMP fix (pls_reload_run keep) untouched.
- shortcut: a trackpad delta that lands exactly on a whole number scrolls as a notch (SDL has no precise flag).

## Proof
- -fsyntax-only clean with build/sdl and build/amiga-aga flags.
- Tests: dui-live-refresh-source adds wheel 1 notch -> slot 3, 4 notches -> 12, 1.5+0.5 units -> 1 on the 120-row
  Formats drill; dui-gestures adds 1 notch = 96 px on Songs, wheel_up now 192. Adjusted: dui-kind-pages (I1421 7 slots
  = 2 notches + 1.5 + 0.5), dui-row-text-widths (one 96 px notch instead of six 16 px), dui-search comment.
- Run after main's build: `ctest -R "dui-(live-refresh-source|gestures|kind-pages|row-text-widths|search|home|sidebar-library|browse-tiles|coverflow-input)$"`

## Unverified
- Not built or run. Real Mac feel (3 rows a notch, trackpad speed) needs Johan on the Mac build.
- Amiga desktop build shares the code: a wheel notch there is also 96 px now.
