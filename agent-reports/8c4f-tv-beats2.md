# 8c4f TV beats 2: Voice Lanes blocks are thin lines on both sides

Johan (Mac build 12d, TV mode, after ad623e2d4): "check screenshot the beat markers are just thin lines now".

## Measured (his screenshot, pixel scan)
- Now line x 153..154 -> strip 616 px wide (small form, 25 percent), 156 high, 4 lanes of 39.
- Every block, past and future, 3 px wide and 17 high. Rows 5.33 px apart, beats every 4 rows (21.3 px).
- Lookahead is not empty: future blocks run to x 495 = now + 64 rows x 5.33 px (SEL_VIZ_AHEAD_ROWS). Nothing is
  clamped (the clamp is 2 px); 3 px is the computed width.
- 616 px strip: 2.77 px a block, so a row is 1.92 blocks (38 ms: speed 2 near 130 BPM). Gap 2 px. 5 - 2 = 3 px.

## Cause
plugins/viz/lanes/lanes.c:81 (main): `rowpx = ahead_row_q8 * ppb >> 16`, and every block is `rowpx - gap`
(future, old line 176; past, old line 151 since ad623e2d4). The block width follows the song's row length.
The mockup (tools/tv-mockup/index.html:607 drawLanes) has a fixed fake song of 8 rows a second, so its row
(ppr 30 of 1064) is a constant; a real song with short rows gets slivers. Build 11 looked right on the future
side only because that song had long rows; ad623e2d4 made the past match the same song-row width, so on a
fast-row song both sides are thin. The lookahead data, the openmpt RP_VIZ_AHEAD hook (adapter.c:195) and the
TV call site (desktop_ui.c:10107) are correct.

## Fix (branch fix/8c4f-tv-beats2, 53808abeb)
- Block width `blk` = the mockup's row, `ppb * 50 / 8 / 256` (30 of 1064 small, 56 of 1920 full), independent
  of the song's row (lanes.c:84).
- Past and future note starts of a lane are collected into one list; each block is `blk - gap` wide, cut short
  only when the lane's next note starts sooner (lanes.c:170), so blocks never overlap. Past dim, sounding lit.
- Notes on consecutive 5 px rows still get 3 px each: there is no more room at this scroll speed.

## Proof
tests/viz/lanes_test.c (ctest viz-lanes), new case at his strip 616 x 156 with 1.92 block rows:
- new code: past beat blocks 15 px, future 15 px; dense lane keeps separate blocks; all older cases pass.
- old code (main's lanes.c, same test): past 3 px, future 3 px, 2 failures: the screenshot reproduced.
Compiled the single test file with cc (no app build); -fsyntax-only -Wall -Wextra clean on lanes.c.

## Unverified
- Not built into the app, not seen in TV mode; Johan's eye check on the next build decides.
- Dense runs (a note on every short row) remain thin by geometry; widening them needs a slower/faster scroll
  or merging, a design decision.
- viz-lanes-render (engine feed, needs cmake build) not run; it does not check widths.
