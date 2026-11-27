# UPMCC-SYNC: port up-mcc fixes into plugins/shared/mcc (agent d4f7, 2026-11-28)

Source: github.com/spotUP/up-mcc main a4ec955 (cloned to session scratchpad, deleted after).
Target: Selecta plugins/shared/mcc at 6bf6d4161 (worktree) and main 2e06c3f72.

## Verdict: nothing ported, nothing applies as hunks

Selecta's in-tree copy is the original I685 fork (11 classes: balance, btn, cycle, field, list,
panel, scroller, slider, tabs, text, tip). up-mcc has grown ~40 classes and a shared popup layer
since the split (287 commits). Every target fix sits on code that does not exist in Selecta.
Absence checked twice: worktree file listing of src/ and src/class/, and `git ls-tree main` on the
same paths (0 hits for menustrip / popstring / clip); grep for `mui_aa_pop_` / `aa_pop_push_close`
over plugins/, src/, tests/ returns nothing.

| Commit | Fix | Status | Reason |
|---|---|---|---|
| 958843c | UP-Menustrip in screen title bar, Esc menu state | skipped | mui_aamenustrip_class.c, mui_aamenu_class.c absent in Selecta |
| 1663f2a | input handler pri 51 traps right button | skipped | same file absent (mui_aamenustrip_class.c) |
| a4ec955 | trace off | skipped | src/mui_aa_trace.h absent; trace commits 25968f2/bd6f8a0 never here |
| fedcd4f + 7adf131 | Cycle open/close pushed out of event dispatch | skipped | builds on upstream popup state machine (mui_aa_pop_opened/closed, aa_pop_push_close, d->pop, UPM_Cycle_Deactivated/Closed, c4ebd29) that Selecta's cycle never got |
| 2a8714b + 1a415ab | nested popup keeps Popimage open | skipped | needs src/mui_aa_clip.c (absent) plus Popstring/Numeric/Pendisplay classes (absent); Selecta has no nested popups |

## Side finding (unverified, source read only)

Selecta's UP-Cycle (plugins/shared/mcc/src/class/mui_aacycle_class.c) creates its popup once and
`aacycle_open_popup` returns early while `d->popup != NULL`; `aacycle_drop_popup` runs only from
MUIM_Cleanup. A close (pick, Esc, lost activation) sets MUIA_Window_Open FALSE but keeps the object,
so a second click on the same cycle should do nothing until the window is cleaned up. The close
also runs inside the list's / window's own notify, the pattern fedcd4f removes upstream.
Not rig-checked.

## Options for Johan

1. Replace plugins/shared/mcc with up-mcc wholesale (vendored copy or submodule), keeping
   Selecta-only bits (include/selecta, SEL_AMIGA paths, host log hook). Large, needs a full
   Amiga build + rig pass of every MUI window.
2. Port only the cycle reopen fix (small: reuse or drop the closed popup, push open/close out of
   event dispatch as fedcd4f does), rig-check the Selecta cycles.
3. Leave Selecta on its fork; up-mcc evolves separately.
