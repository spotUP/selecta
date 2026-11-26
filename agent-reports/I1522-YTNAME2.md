# I1522-YTNAME2: one shared queue name helper (youtube:<id> rows show the library title)

Branch: worktree-agent-a8d4ede8cf5f38ec6 (based on main 45fe031a, not merged)
Commit: see `git log main..worktree-agent-a8d4ede8cf5f38ec6` (single commit, message ends "(I1522-YTNAME2)")

## What changed

- New `sel_engine_queue_name(e, path, out, cap)` (include/selecta/engine.h, src/engine/engine.c): the cached
  library title (`sel_engine_song_text` SEL_SONG_TEXT_TITLE) for a non-file path, else the name after the last
  '/' or ':'. Returns 1 title, 0 file name, -1 file name while the title read is pending. No tidying and no
  extension stripping: each UI keeps its own display convention.
- Callers:
  - desktop `queue_title_show` (plugins/ui/desktop/desktop_ui.c), keeps its qt_pending / generation repaint
  - text UI Now Playing "Next in Queue" (plugins/ui/text/text_ui.c)
  - MUI Now Playing up-next list (plugins/ui/mui/mui_ui.c)
  - `sel_uim_np_lines` (src/uimodel/nppanel.c) now takes `sel_engine* e` (NULL: file names only); its private
    basename_of is gone. Callers in desktop, text UI and the two tests updated.
  - view.c `queue_row_text` through a new `sel_view_src.name` callback (view.h), set in engine.c view_src;
    `name_generation` (the engine text generation) joins `sel_view_sig` so rows republish when a title lands.
- cmake/amiga_seg_imports.txt: `sel_engine_queue_name` appended (LoadSeg modules reach the engine through the
  import table; append-only list).

## Tests

- uim-nppanel (tests/uimodel/nppanel_test.c): new block checks the helper's file name fallback with no engine
  (`/a/one.sid`, `youtube:<id>`, `DH0:Mods/x.mod`, truncation).
- dui-queue-ytname (tests/dui/queue_ytname.cmake): unchanged assertion `qname 0 Chip Dream`, now through the
  shared helper (title path against a real library); comment updated.

## Unverified

- No build and no test run (brief: syntax checks only). Host -fsyntax-only -Wall -Wextra -Werror passed for engine.c, view.c, nppanel.c, text_ui.c, desktop_ui.c, nppanel_test.c, mui_contract_test.c.
- mui_ui.c not compiled (Amiga headers; host has no MUI toolchain). Amiga LoadSeg import slot not exercised.
- Text UI and MUI repaint when a pending title lands: they show the file name until their next redraw (they do
  not watch the text generation for this list).
- Desktop Now Playing panel "Next in Queue" (via sel_uim_np_lines) does not set qt_pending, same caveat.
- No live check on Mac, text UI or Amiga.
