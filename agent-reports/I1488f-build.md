# I1488f-build
- Build (build/sdl, selecta target, buildq, -j3): OK, no errors, no desktop_ui.c warnings. Commit 72664c09 compiled unchanged.
- ctest dui-cover-slideshow: Passed (3.0 s) after building helpers sel_sqlite3_shell, gen_testmod, dui_draw_unit.
- No fixes needed, no new commit. Branch i1488f-overlay still at 72664c09, not merged.
- Binary: ~/Code/MusicPlayer-i1488f/build/sdl/apps/selecta/Selecta.app (Contents/MacOS/Selecta).
- Unverified: on-screen behaviour (sync, crossfade, title fit); needs Johan Mac retest, portrait cover with slide show, "The Great Giana Sisters".
- Note: the earlier build/ dir was never configured; build/sdl is the working tree (was a stalled partial configure; reconfigured).
