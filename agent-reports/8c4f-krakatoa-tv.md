# 8c4f Krakatoa in TV mode (KRAKATOA-TV-8C4F)

Report: Johan (Mac) "there is no krakatoa visualizer in tv mode".

Cause: TV mode owns the keyboard (1-6 scenes, Tab, G, Escape; the desktop_ui.c key handler returns 1 for every key
while tv_mode). The Visualizer scene (tv_visualizer) draws d->viz_sel through viz_draw_area_bg, so it only ever showed
the effect picked before TV mode was entered; the Ctrl+N visualizer keys never reached the keymap and TV mode had no
way to pick Krakatoa (Smoke). The render path itself was fine.

Fix (commit 091857e2b, branch fix/8c4f-krakatoa-tv, not merged): V in TV mode (sel_tv_key -> SEL_TV_KEY_VIZ) steps to
the next plugin effect (skipping host-drawn Cover Art and Video) through PREF_SET ui.desktop.viz, the menu's path
(viz_select, kept in prefs), and switches to the Visualizer scene. No new renderer; design 2026-11-25-i1522-tv-ui.md
5.2, 8, row T8.

Tests: dui-tv-layout (tests/dui/tv_layout_unit.c: V and v map to SEL_TV_KEY_VIZ); new viz-krakatoa-tv
(tests/dui/tv_krakatoa.cmake: start on viz_sidregs, Cmd-0, V; wants tv mode=1 scene=1, plugin viz_krakatoa,
viz_stats steps > 0, gpu 1).

Unverified: syntax compile only (desktop_ui.c and tv_layout_unit.c, flags from main build/sdl compile_commands). Not
built, ctests not run: the worktree had no build tree and the heavy buildq lane had 3 builds waiting. Run in the next
combined Mac build: ctest -R "dui-tv-layout|viz-krakatoa-tv". Johan check on Mac: TV mode (Cmd-0), press V until
Smoke shows.

Twins: text and MUI exempt, Krakatoa is Mac only per design T8 (table line 277).
