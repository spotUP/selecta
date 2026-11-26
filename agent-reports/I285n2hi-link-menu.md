# I285n2h / I285n2i: Online Link panel row and link menu items

Branch `worktree-agent-aa3d08fd67a551073`, code commit `652b6318`. Not merged. Design: thoughts/shared/designs/2026-11-25-i285n2-merge-saved-row.md sections 1, 8, 11 rows 8-9, D2.

## What changed
- I285n2h panel row: `SEL_USER_PANEL` (src/library/db/user.c) selects the `origin` sticker and adds an "Online Link" row with the URL. `sel_song_url_of_key` (src/library/source.c, declared in src/library/song_key.h) builds that URL from the stored online key through the source's `url()`. All three UIs get the row from the panel list, so they share one label. MUI and the text UI already open https values. On Mac, desktop_ui.c records an `si_link` rect in si_draw_row, and a click calls desk_open_url.
- Shared model (src/uimodel/viewcmds.c, include/selecta/uimodel/viewcmds.h): `sel_uim_key_saveable` holds the site list. engine.c origin_site_key now uses it, so the list exists in one place. Also added: `sel_uim_key_local`, `sel_uim_link_label` and `sel_uim_link_line` (builds the SOURCE_LINK / SOURCE_UNLINK line and refuses quotes and non-http URLs).
- I285n2i text UI (plugins/ui/text/text_ui.c):
  - New items MN_LINK, MN_UNLINK and MN_SAVE. Local rows get Add/Remove Online Link. Online rows get Save to Library, which sends SOURCE_SAVE.
  - Add Online Link reuses the name prompt, labelled "Online Link URL: ".
- I285n2i Mac (plugins/ui/desktop/desktop_ui.c):
  - Local rows get two more song menu items.
  - Add Online Link arms `link_key` and focuses the search field. Return sends SOURCE_LINK and Escape cancels. There is no new dialog; the search field does the input.
  - Remove Online Link sends SOURCE_UNLINK.
  - Toasts: "Online Link added", "Online Link removed", "Not an online link".
- I285n2i MUI (plugins/ui/mui/mui_ui.c):
  - Three items appended to the context strip, CTL_SM_BASE + 5..7, and the dispatch range widened by 3.
  - Add Online Link opens the name prompt with `MUI_NAME_LINK`. CTL_NAME_STR then sends the link line.
  - Remove Online Link sends the unlink line.
  - Save to Library toasts "Saving needs the Mac or Pi".
  - Link items on non-local rows toast "Online Links are for local songs".

## Checks
- Syntax: `clang -fsyntax-only` with flags from build/host/compile_commands.json, run through the light buildq lane, rc=0 with no warnings. Files checked: engine.c, user.c, source.c, viewcmds.c, text_ui.c (2 entries), desktop_ui.c (2 entries) and mui_ui.c (4 host entries). Log: /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad/syn285.log.
- Tests: none added, none run. Suggested follow-up: a uimodel unit test for `sel_uim_link_line`, `sel_uim_key_local` and `sel_uim_key_saveable`, plus a library test that the panel shows "Online Link" after SOURCE_LINK.

## Unverified / known limits
- Nothing has been built or run, on Mac or Amiga.
- shortcut: "Remove Online Link" shows on every local row, even with no link set (unlink is then a no-op). Hide it with a has-origin probe if Johan wants that.
- In MUI the menu items are always shown, and non-local rows get a toast. mui_ctx_sync does not enable or disable them per row.
- The MUI prompt window keeps its "Name" label for the URL.
- The Mac search-field flow for Add Online Link has had no live check.
