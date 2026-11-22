# I1490a up-mcc standalone

Repo: github.com/spotUP/up-mcc, main pushed 0a6a7b8..54abbf9 (7 commits). Pins: Selecta 679ff5fc.

## Vendored (each file has the header line)
- include/selecta/uimodel/{theme,tokens,cols,style}.h, include/selecta/gui/{gui_icons,gui_draw}.h
- src/vendor/{theme,tokens,cols,style,gui_icon_pack}.c (library up_mcc_vendor)
- tools/gui_iconbake.c, tools/mcc_autodoc.py
- cmake/mcc_check_*.cmake, mcc_dist.cmake, amiga-68020.cmake; cmake/host_bake_tools.cmake rewritten (iconbake only)
- tests/ 10 C files + new tests/CMakeLists.txt
- third_party/lucide (40 svg + licence), third_party/fonts (Inter + OFL licence)
- README.md, .gitignore. Root CMakeLists: own project(), enable_testing(), no Selecta targets.

## Still depends on Selecta
- Not vendorable, stay in Selecta: mui_contract_test, mui_aa_test, mui_tagmap_test (read Selecta UI sources by path).
- Vendored copies will drift from Selecta until Selecta consumes this repo (design needed, ledger I1490 b).

## Results
- Host build: ok (44 steps, buildq). Host ctest: 22/22 pass after two fixes (missing enable_testing; ;-lists split in the classlibs test command).
- Amiga configure (SEL_AMIGA=ON, amiga-68020 toolchain): ok. No Amiga build, no rig.
- Not checked: fresh-clone build on a clean machine; Amiga compile of the vendored sources.
