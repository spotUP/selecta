# NIGHT-D4F7: ctest src-plugin-reach failure (line 126)

## Verdict

The test is wrong, not the engine.

## Measured

Before the fix, the reach binary run directly (scratch build of main plus a DBG printf) printed
`DBG rows=2 count=3 due=1` and then `FAIL line 127: g_test_rows == 1 && g_count == 3`.
The count was right (3). Two things in the test were wrong.

1. **due=1 is correct engine behaviour.** The test sends `LIBRARY_SYNC testsrc x 1`. The third
   argument is the sync's `now`, and sync_collect stamps `sync.testsrc` with it, so the stamp is
   1970-01-01. sel_source_sync_due (include/selecta/source.h) then reports due. The check
   `g_due == 0 /* synced just now */`, added in d96ed0afb, could never pass with now=1.
2. **rows=2 comes from the intended follow republish.** sync_time_set is a queued worker write
   (wq). Its meta commit bumps write_gen after the pump in which the sync ended. When it lands
   during the SOURCES run, lib_gen_poll publishes, and lib_models_follow calls cmd_SOURCES again
   (sources_asked, I1077c). So testsrc arrives twice. The timing depends on the worker, so this
   was also a race under load.

## Fix (tests/engine/src_plugin_reach_test.c only)

- Both syncs pass `time(NULL)` as `now`, so the stamp is "just now" whichever sync's stamp the
  rows read.
- The final check accepts the follow republish: `g_test_rows >= 1 && g_count == 3`. Every row
  counts 3 and carries the fresh stamp.

## Verification

Unverified at report time. The rebuild plus 3 runs of the reach binary is queued in buildq,
behind the Amiga and Mac builds of main:
`scratchpad/spr/run.sh`, result `scratchpad/spr/spr.rc` (0 = pass), log `spr.rc.log`.
The full `ctest -R src-plugin-reach` also needs the selecta target (the dui half,
tests/dui/src_plugin_reach.cmake). Run it after mac-night3 in build/sdl.

## Not done

dui-live-refresh-source ("no drill row0") was not investigated; out of budget.
