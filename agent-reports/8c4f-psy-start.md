# 8c4f PSY-START-FAILED: why acidate.psy fails at start on Amiga (2026-11-29)

## Cause (confirmed on host, matches Amiga code path)
acidate.psy uses only native Psycle machines (plugins): generators blitz12 (Blitz x5) and gamefx13 (GameFX x4),
effects filter-2-poles, delay (x2), arguru-compressor. 864 notes, 0 on built-in machines.

The Amiga module has no native machines at all, by design so far:
- third_party/bbmp_psycle/bbmp/compat/compat.hpp:237-239: on SEL_AMIGA, LoadLibrary/GetProcAddress return nullptr
  ("native machines are not loadable yet (follow-up: per-plugin LoadSeg modules), so every one counts as missing").
- third_party/bbmp_psycle/bbmp/bbmp-psycle.cpp:149-151: plugin_dir() is "" on Amiga.
- plugins/replayers/bbmp_psycle/CMakeLists.txt:7-38: the Amiga target compiles the host engine only, none of the 64 plugins.

So census() marks every machine missing, run() returns fail("the song needs machines that are not there ...")
(bbmp-psycle.cpp:450-455), the header is `{"tracks":0,...}`, bbpsy_render returns 0 (bbmp-psycle.cpp:596),
run_helper returns 0 (plugins/replayers/bbmp_psycle/adapter.c:313-316), rp_start returns 0, engine reports
start_failed (src/engine/engine.c:3645). The error text is dropped: the plugin ABI has no error-detail channel.

Not the cause: endian reads (song loads, census runs), exceptions, threads/sched, heap (render never starts).

## Host proof
- `build/sdl/modules/bbmp_psycle/bin/bbmp-psycle acidate.psy 0 44100` -> `{"tracks":1,...,"duration_ms":53760}` + PCM. Plays.
- Same with `BBMP_PSYCLE_PLUGINS=/nonexistent` (the Amiga situation) ->
  `{"tracks":0,"error":"the song needs machines that are not there: gamefx, blitz (100% of its notes); and the effects filter_2_poles, delay, arguru compressor"}`.

## Fix status: NOT fixed; it is a missing port, not a bug
The fix is porting the native machines to Amiga. Two routes:
1. Link the machines into the psycle LoadSeg module with a static name->(GetInfo, CreateMachine, DeleteMachine) table
   behind LoadLibrary/GetProcAddress on SEL_AMIGA. Per plugin the exports and file-scope names collide (every plugin
   exports GetInfo/CreateMachine/DeleteMachine via PSYCLE__PLUGIN__INSTANTIATOR, plugin_interface.hpp:249-270, and most
   define a class `mi`), so each plugin must be isolated: `ld -r` per plugin then `m68k-amigaos-objcopy
   --keep-global-symbol` + `--redefine-sym` (toolchain has both; a.out support for this unverified), or per-plugin
   -D renames. Also the before-2010 variants (build_plugins.py). Module grows by all 64 machines.
2. Per-machine LoadSeg modules (what compat.hpp:237 names as the plan; fits "players loaded on demand"), needs a
   seg loader callable from the psycle module plus a shared C++ runtime story. Bigger.
Either is a multi-row job with its own Amiga builds; no build was started for this row (nothing to build).

Smaller related defect: the start_failed line hides the reason. A plugin->engine error-detail channel (or the
probe declining songs whose machines are all missing) would turn this into a clear "needs machines" error.
