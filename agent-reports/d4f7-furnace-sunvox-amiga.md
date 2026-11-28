# d4f7: furnace getpwuid + sunvox2 Amiga link (agent a8ebc207)

Branch: worktree-agent-a8ebc207f23e72295 (fast-forwarded to main d3a6c7485 first; the branch base 6bf6d4161 had no sunvox2).

## sel_furnace
Cause: libnix has no getpwuid (configEngine.cpp:74, DivEngine::initConfDir) and m68k GCC 6 has no libatomic:
__atomic_fetch_add_2 (log.cpp writeLog), __atomic_fetch_add_4 / __atomic_fetch_sub_4 (workPool.cpp). Log amiga-night2.rc.log lines 682-690.
Fix e92eeab2f: plugins/replayers/furnace/amiga_stubs.c, added to the Amiga sel_add_plugin source list. getpwuid returns NULL
(engine falls back to "."), atomics are plain read-modify-write (engine is single threaded on Amiga via amiga_thread/),
defined through asm labels with __USER_LABEL_PREFIX__ because the __atomic_* names are GCC builtins. No third_party edit.

## sel_sunvox2
Cause: not a missing library. libsunvox2_engine.a is linked, but sunvox_lib.cpp defines SUNVOX_EXPORT as extern "C" only on
Windows/Apple/Linux/Emscripten, so on Amiga the API is C++-mangled (nm: __Z7sv_initPKciij, __Z12sv_open_sloti) and the C adapter cannot see it.
Fix e3b812235: set_source_files_properties on sunvox_lib.cpp with COMPILE_DEFINITIONS "SUNVOX_EXPORT=extern \"C\"".
A toy CMake/Ninja configure proved the escaping: DEFINES = -DSUNVOX_EXPORT="extern \"C\"". No exclusion needed.

## Unverified
- Neither segment relinked; main thread folds this into its single Amiga build ("Amiga build main 442a8c90d" was WAIT 3 at hand-back).
- amiga_stubs.c compile + nm check queued via buildq: resume when
  /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/fs.rc exists
  (0 = compiles under -Werror -pedantic; fs.rc.log should list T ___atomic_fetch_* and _getpwuid).
- More undefined symbols may surface in these two segments once these resolve.
