# I285x cached search load fast

## Baseline (main-tree selecta-cli, db copy, pty, startup ~0.5 s included)
- Single source youtube "daft punk": cached rows (20) at ~0.55 s. Network answer at ~1.2 s. Cache path is fast.
- `*` fan-out: youtube section arrived as one event at ~1.23 s. No early cached landing for youtube or other cached live sources.

## Suspected root cause (from code, NOT confirmed by an after-measurement)
In the threaded engine each source search runs in its own pthread (search_job_main) and reads its cache through
sel_library_request in g_nowait mode (trylock on lib->call_lock). In a `*` fan-out all threads read at once; about
one wins the trylock, the rest skip the cache read silently (cache_call returns 0). Cached rows then only appear with the network answer.

## Fix
- src/library/db/worker.c: sel_library_nowait(2) = brief wait: poll the trylock up to 300 ms (usleep 1 ms) before skipping.
- src/engine/engine.c search_job_main: use nowait(2) around search_cache_load, restore after.

## Status
Code only. Build never ran: buildq heavy lane stayed 3-4 builds deep for the whole session. After-timing missing.
Re-measure: build selecta-cli, pty-run `*` fan-out on db copy, expect cached rows of every cached source at ~0.5 s.
