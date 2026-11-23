# I1490b S-b verify (commit 1931a04b)

Host (Ninja Release, target selecta + mui_aa_test + selecta-test.mod, ctest --parallel 1): mui-open-nomui PASS, mui-song-arg PASS, mui-exec-queue PASS, mui-text-source PASS, mcc-autodoc PASS.
Note: first run had mui-song-arg FAIL and mui-text-source Not Run only because tests/songs/selecta-test.mod and mui_aa_test were not built by target selecta alone; both pass once built.
m68k (amiga-gcc, cmake/amiga-68020.cmake, objects via buildq): mui_ui.c PASS, mui_listview_class.c PASS, mui_scrollgroup_class.c PASS, plugins/shared/mcc/src/class/mui_aabtn_class.c (sel_mcc_static) PASS. Zero error lines in log.
No source fix needed. Not run: rig, link of the full m68k plugin.
