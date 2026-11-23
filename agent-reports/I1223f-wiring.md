# I1223f wiring (part 2)

Done: merged bf2afafd; SUPPORT_GET command (commands.def, actions.c row), engine handler + worker thread + pump take (engine.c), sel_state fields support_have/total/result/serial (engine.h), desktop Settings support row + button + dump line `support btn ...` (desktop_ui.c).
Verified: ctest uim-support passes on build/sdl (test needed a mkdtemp prototype under -std=c99).
Unverified: engine.c and desktop_ui.c edits NOT compiled (selecta target build still running large objects when the tool budget ended); dui-settings not run (expect table=15 unchanged); no real download (mirror endpoint does not exist yet).
Step 3: tests/dui/settings.cmake exists; not extended. Suggested: assert `support btn` present and `sends=0` with consent off.
build/sdl left in place (next agent needs it).
