# I1542 twins (text + MUI) - agent a6820c07, 2026-11-28

## Text UI twin: CODED, unbuilt, untested (commit c2226bced)
- plugins/ui/text/text_ui.c:2444 `tui_row_acts`: right-aligned strip on the focused song row,
  "[Enter] Play  [L] Rate 5 stars  [a] Add to Queue  [P] Add to Playlist  [w] More Options",
  key-only form "[Enter] [L] [a] [P] [w]" when short, nothing under 24 free columns.
  Drawn at text_ui.c:2616 only for song rows (not node/dir/folder/playlist/heading/home).
- text_ui.c:1886 `@like` sends `RATE 5 "<key>"`; `@add_playlist` opens the playlist picker
  (tui_menu_playlists). Non-song row: status "No song under the cursor". Existing engine commands only.
- src/uimodel/keybind.c:171 defaults L = @like, P = @add_playlist (actions added to k_actions).
- src/uimodel/features.c:281 + include/selecta/uimodel.h:173 `sel_uim_row_act_label` (shared labels, SEL_UIM_ROW_ACTS 5).
- Test: tests/m3/text_menu.cmake case d (keys tests/m3/text_menu_d.keys, registered in tests/CMakeLists.txt
  text-ui-menu): expects "[L]" on screen and `RATE 5 "` in the send log.
- Proof so far: -fsyntax-only -Wall -Wextra clean on the three .c files. Needs build + ctest -R text-ui-menu.
- Risk: L and P may clash with keymaps that already bind them (defaults only; run the keybind tests).

## MUI twin: OPEN (tool budget spent, nothing coded)
Design for the next agent (plugins/ui/mui, MUI 3.8):
- Per-row hover icons are not stock MUI; the list is an AAList inside Selecta_Listview (mui_ui.c:2702-2724).
- Option A (smallest): add "Rate 5 stars" (CTL_RATE_BASE+5 via mui_rate_key_line) to mui_song_context_menu
  (mui_ui.c 525-660) so the right-click menu holds all five actions with sel_uim_row_act_label labels;
  add an RAmiga key for Like in mui_listview_class.c beside RAmiga+1..5.
- Option B (1:1 with Mac): teach the AAList class to draw an action icon strip on the active/hover row
  (Lucide icons via mui_aa) and hit-test clicks to CTL_SM_BASE ids (0 Play, 2 Queue, 3 Playlist), RATE 5 and the context menu.
  Rule "MUI matches rich UI" points to B.
- Test: extend tests/ui/mui_contract_test.c.
