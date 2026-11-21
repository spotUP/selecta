# I1386m MUI Cover Art visualizer

Commit 16001a92 on worktree-agent-a974d369548bd15b3 (not merged).

## Change
- mui_viz.c/.h: viz set gains a host-drawn "Cover Art" entry (id viz_cover, fn NULL); MUI_VIZ_PLUGINS 5. mui_vizset_step returns 0 for it.
- mui_vizarea_class.c/.h: cover callback (mui_vizarea_set_cover / mui_vizarea_cover_changed); draws the cover as the largest centred square, nearest-neighbour, decode edge capped at 256 (shortcut for 68k).
- mui_ui.c: callback uses the existing mui_cover_image (512 KB blob cap), wired on both viz areas, refreshed on song change.
- tests/ui/mui_viz_test.c: counts 3 -> 4, name and select checks for Cover Art.
- Menu entry already generated from the shared action table (viz_cover). No parity exemption existed.

## Verification: NOT RUN
- Host build and tests (mui-viz-surface, mui-budget, mui-copper-tint, mui-mac-hook-parity, mui-ctl-ranges, mui-wait-contract) sat in buildq behind other agents; the queued job was cancelled to stay in budget.
- Amiga cross build and rig check not done. Nothing has been compiled yet.

## Gaps
- No generated-art fallback when a song has no cover (the Mac has one); MUI shows only the background.
- build/host (37 MB) and build/amiga (35 MB) deleted. No rig started.
