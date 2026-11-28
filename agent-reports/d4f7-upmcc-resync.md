# UPMCC-RESYNC (d4f7 agent ae7afd91, 2026-11-28)

Branch worktree-agent-ae7afd91f9f0a51fd, commit 03f738199. Plan thoughts/spot/plans/upmcc-resync.md.

## What changed
- Submodule third_party/up-mcc (https://github.com/spotUP/up-mcc) pinned at a4ec955, the same tree as makerelease amiga/vendor/up-mcc.
- plugins/shared/mcc: the 70 fork files are deleted. CMakeLists.txt now builds only sel_mcc_static from the submodule sources. Selecta include/ comes first. The target links selecta_uimodel/selecta_gui and sets PUBLIC UP_MCC_STATIC_CTORS. The icon bake and mcc-include-check stay.
- cmake/selecta_submodules.cmake: SELECTA_UPMCC_DIR uses the same worktree fallback as nuade/libopenmpt.
- Metrics API renamed to the up_metrics.h names (mui_aa_metrics and friends become up_*). up_panel_gap takes the spacing token and a page flag. Call sites: mui_ui.c, map/mui_layout.c, map/mui_list.c, map/mui_map.h, map/mui_screen.c, map/mui_viz.c, plus the tests.
- Deleted: the package targets (UP-*.mcc, prefs, demo, up_mcc_dist), cmake/mcc_check_{classlibs,demo,demo_symbols,romtag,dist}.cmake, tools/mcc_autodoc.py, tests/ui/mcc_*_test.c (8 files), and the CI UP-MCC package step.

## Kept Selecta-specific classes or patches
None. Every fork change is already in up-mcc at a4ec955.

## Cycle reopen fix
Included (up-mcc fedcd4f/1a415ab, src/class/mui_aacycle_class.c).

## Deviation from plan section 4.1
The plan expected an upstream consumer-mode PR (UP_MCC_CONSUMER, UP_MCC_VENDOR_TARGET) plus add_subdirectory. That PR was not made, because the brief said never to edit other repos. Selecta uses glue CMake instead. up_mcc_dist and the CI package step are dropped, and the package is built and released by up-mcc. Follow-up: the upstream consumer-mode PR would restore up_mcc_dist here.

## Unverified
- Amiga build: queued through buildq, rc file /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/upmcc-amiga.rc (log next to it). It was configured with -DSELECTA_UPMCC_DIR pointing at the makerelease vendor copy. It was at step 53 of 1379 when this report was written.
- Host build and host tests were not run (only one build was approved).
- Rig check not done.

## After merge
Run "git submodule update --init third_party/up-mcc" in the main checkout. Remove this worktree only after the rc file exists, because the worktree holds the build/amiga tree.
