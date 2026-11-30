# RETEST8-YT-8C4F: YouTube toast flicker (retest) and TV mode YouTube video

Branch fix/8c4f-yt-retest, commit b13fcd03c (handed back, not merged).

## 1. Toast still flickers on main build 8

Cause: the earlier fix dcd012ab9 (D4F7) held only the overlay toast key in `tv_overlay`. The LOOK8 song-change
key in `draw_tvscene` (added in ae5144bf7, one day before) still hashed the empty path that a YouTube pipe reopen
leaves for a frame. Each reopen therefore changed `tv_song_key` twice (path to empty, empty to path) and restarted
the Now Playing enter animation (cover fade-in, text rise) on the default TV scene. That is the flicker.
The D4F7 report already flagged this as unverified ("what makes song.path empty").

Fix: one pure helper `sel_tv_song_key(prev, path)` in plugins/ui/desktop/tv_layout.h:163. It returns the previous
key for a NULL or empty path. Both keys use it: desktop_ui.c:10420 (overlay toast) and desktop_ui.c:10464
(scene song key).

Test: dui-tv-layout (tests/dui/tv_layout_unit.c) checks hold on NULL/empty, same path same key, new path new key.
Before the fix it does not compile (no helper); after the fix it passes.

## 2. TV mode shows only the thumbnail for YouTube songs

Never wired. No TV scene called `video_draw`; the TV design itself marks the Now Playing video picture as a
placeholder (T9). Fix (bounded): `draw_tvpage` sets `video_on` and tries `video_draw` in the cover area before
`cover_draw`, same pattern as the windowed Now Playing (desktop_ui.c:9816). video_draw fits a 16:9 frame inside the
600 x 600 cover box.

Not done (design 5.1/5.2): cover area grown to 1024 x 576 with the text column narrowed to 656 px and 4 facts,
and the Video visualizer selected by default with frames blitted at TV size in `tv_visualizer`.

## Design sections

- thoughts/shared/designs/2026-11-25-i1522-tv-ui.md section 5.1 (Now Playing, video songs line 102),
  section 5.2 (Visualizer, Video default line 117), section 8 line 278, finish-line row T9.
- YouTube video design (I285g) cited by agent-reports/d4f7-yt-video.md as
  thoughts/shared/designs/2026-11-23-i285g-youtube-video.md: that file does not exist in this tree.
  I285p is thoughts/shared/designs/2026-11-24-i285p-ytdlp-sites.md.

## Twins

Text UI and MUI have no TV mode and no song-change enter animation keyed on the path; nothing to fix there.

## Verification and unverified

- dui-tv-layout run as a direct compile of tests/dui/tv_layout_unit.c with -Wall -Wextra -Werror: OK.
- desktop_ui.c syntax-checked with the main build/app compile flags: clean.
- No buildq build ran: the worktree had no build tree and a cold app build is heavy. Main's next combined build
  must include this branch; run ctest -R '^dui-tv-layout$' there.
- Unverified: the engine-level reason song.path goes NULL during a pipe reopen (slot goes NONE; engine.c
  around line 2057); a path that alternates between two non-empty values would still re-key. Mac live check of
  both fixes (TV mode, YouTube song) not done.
