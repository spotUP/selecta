# I1491a2 build report (rows R1, R2, R3)

Branch i1491a2 in github.com/spotUP/up-mcc, pushed. Commits: dc93e21 (R1+R2 draw code behind up-mcc.library, shims, tests, AutoDoc), 13b4621 (R3 sibling/dispatcher cut, build wiring, gate 11468). The build files touched by both rows (CMakeLists.txt, slim ban list, tests/CMakeLists.txt, up.h) are all in the second commit, so dc93e21 alone does not configure.

Sizes (m68k text bytes, after): Button 9124, Text 4016, Panel 6444, Balance 2440, Tabs 3836, Slider 5944, Progress 5948, Cycle 6292, Field 6620, Scroller 3900, List 10956, Spike 1184. up-mcc.library 77964 (before 76152; data 292, bss 3084). Before values per class library were not re-measured; the previous worst was Cycle 25588 (gate 26624). New gate 11468 = List 10956 + 512; all pass the size and nm gates.

Host: ctest 32/32. Includes mcc-draw-entry, mcc-draw-ctx-size, mcc-draw-shims, mcc-slim-bans-draw, mcc-slim-bans-sibling, mcc-slim-own-dispatch-ok, mcc-autodoc.

Deviations: slim draw ban lists implementation-only symbols (_mui_aa_paint_round_fill _mui_fontprobe_open _aa_retheme_all _aa_plain_textfont _aa_pen _tip_run), because the shims themselves define _aa_setup and _aatip_fire. The draw/tooltip host tests are skipped under cross-compile (fake headers).

Unverified: no m68k static assert on sizeof(aa_ctx) (only the host size test and the runtime nsize check); no rig or on-screen pixel check. Pre-existing Amiga link failures in mcc_support_api_test, mcc_shared_store_test, mcc_lib_init_test (undefined sel_mui_GfxBase), identical on base d3bcc7a.

Deleted: b-amiga, b-host, b-base build dirs and the base worktree in the scratchpad. The clone w/up-mcc stays.
