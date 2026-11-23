# I1223f compile (part 3)
- selecta target built in build/sdl via buildq: exit 0, no errors; engine.c / desktop_ui.c needed no fixes.
- ctest -R "dui-settings|uim-support": 2/2 pass; table=15 unchanged.
- tests/dui/settings.cmake: asserts `support btn ... sends=0` on the opened Settings page (consent off).
- Unverified: real download (mirror endpoint missing), visual check of the button.
- build/sdl left in place.
