# NIGHT-D4F7-AMIGAFIX: Amiga build/amiga link and compile fixes

Design: RULES 4a (Amiga for every feature), I427e / I1503A on-demand LoadSeg plugins (import table I1378).
Branch: worktree-agent-ab7ff37b1eae7f379, commits 5813e7357 (fixes) and 3a4db26ab (psycle configure deps), based on main 95f0c0f3a.
Source log: scratchpad/amiga-night3.rc.log.

## Fixes

1. **Players/sel_desktop_ui**: undefined `sel_engine_tv_frame`, `sel_engine_library_items_post_match`, and also
   `sel_engine_tv_stream_url` (in the log, not in the brief). LoadSeg modules reach core symbols through
   `cmake/amiga_seg_imports.txt` (append-only slot list). The three are appended at the end; no existing slot moves.
2. **Players/sel_sunvox2**: new `plugins/replayers/sunvox2/amiga_stubs.cpp`, the furnace `amiga_stubs.c` pattern, for
   the 34 missing symbols: pthread_* and sem_* single-thread stand-ins, `__atomic_{fetch_add,fetch_sub,exchange,compare_exchange}_4`
   (asm labels, plain read-modify-write), `select`, and C++ `snet_global_init/deinit`, `svideo_global_init/deinit` no-ops.
   Tremor `info.c` alloca: `alloca=__builtin_alloca` compile definition for the engine's C sources (libnix has no alloca function).
   The toolchain ships a real libpthread.a, but it is not linked: it depends on startup code a -nostartfiles LoadSeg module does not run.
3. **bbmp_psycle amigasvx.cpp:107**: the Amiga sed in `third_party/bbmp_psycle/build.sh` (our prep layer, not upstream)
   wrote `changeValue(0L)`, which is ambiguous on this GCC 6 toolchain (int32_t is int, so long converts to both
   overloads). It now writes `changeValue(uint32_t(0))`, which works whatever int32_t is. Also: build.sh and the Amiga patch
   are now CMAKE_CONFIGURE_DEPENDS, so an existing build dir re-prepares its work tree instead of keeping the stale one.
   The `std::this_thread` error named in the brief does not appear in this log (grep: 0 hits); not touched.

## Behaviour limit (sunvox2)

`pthread_create` returns EAGAIN, so no thread runs. With PSYNTH_MULTITHREADED off and NOSOUND, the only runtime caller is
the SpectraVoice recalc thread: on Amiga a SpectraVoice controller change keeps the samples rendered at load. `select`
returns at once, so `stime_sleep` does not sleep.

## Proof (compile only)

- `amiga_stubs.cpp` compiled with m68k-amigaos-c++ -m68020 -O2 -std=gnu++17 -Wall -Wextra: no warnings; nm shows every
  missing symbol from the log defined.
- `info.c` compiled with the define: no alloca reference left.
- Prepared `amigasvx.cpp` with the new sed, compiled with its compile_commands.json command: object produced, no errors.

## Not done

- No link build. The worktree had no build dir, and `/` had 1.5 GB free (rule: under 2 GB, no build). Build queue held
  no Amiga build of this repo (the waiting "furnace sunvox amiga" job is a stub compile check only).
- Next: merge the branch, then one combined build from main:
  `~/.claude/bin/buildq --purpose "musicplayer-16 d4f7: amiga link fixes" --result <scratchpad>/af.rc -- nice -n 19 cmake --build build/amiga --target sel_seg_desktop_ui sel_seg_sunvox2 sel_seg_bbmp_psycle -- -j3`
  (real ninja targets in build/amiga; they produce Players/sel_desktop_ui, Players/sel_sunvox2, Players/sel_bbmp_psycle).
