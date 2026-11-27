# SYNC-SPEED-D4F7: in-app AMP sync 20x slower than CLI

Agent a0a04718, 2026-11-27. Commit d96ed0afb on branch worktree-agent-a0a047188997a3a17.

## Cause (from code; in-app split not measured)

Measured earlier (agent-reports/d4f7-amp-sync2.md): the CLI syncs about 700 rows/s. The app syncs 25-50 rows/s on the 776k-song library, about 40 min for the 89399 AMP rows.

The CLI has no UI, so it does not run the model refresh. In the app, while a sync runs:

- `lib_gen_poll` (engine.c) publishes `library_serial` every `SEL_LIB_GEN_MIN_MS` (500 ms).
- Each publish makes `lib_models_follow` re-read the open page, folders, formats, composers, stats and the SOURCES rows.
- `lib_reads_flush` also re-reads top composers, a group-by over the whole catalogue. That re-read was guarded only for a scan (`!scan_running`), so it ran on every publish during a sync.
- All these reads use the one sqlite connection (worker.c `call_lock`), the same one the sync's `cat_flush` batches use. The batches wait behind the reads in every 500 ms window.

## Fix (d96ed0afb, src/engine/engine.c)

1. `SEL_LIB_GEN_SYNC_MS` is 5000. While only a sync runs (no scan), publishes come at most every 5 s. A scan keeps 500 ms. The flush at the end of a sync still publishes at once.
2. The top composers re-read is skipped while a sync runs, the same as during a scan.
3. The start-up offer (`SRC_DUE` in `sources_row`) excludes a source whose sync is running or queued (`sync_pending`).

## Resume: chosen design

The smallest correct fix is that a running or queued sync is never offered again.

A sync cut by a quit still restarts at row 0. The rows are idempotent upserts, and at near-CLI speed AMP takes about 2-3 min. `sync.amp` stays unset, so the next launch offers AMP once, which is correct.

A true row-cursor resume was not built. The UHC index order can change between fetches, so a saved offset can skip rows. Upgrade path: stamp a per-source "rows done" meta per batch, and skip the keys that are already present.

## WAL: do not switch

- In the app all reads and writes share one connection. WAL does not remove the contention that caused the crawl.
- The Amiga `amiga_vfs.c` wraps unix-none (no locks, no shared memory). WAL needs shm, so it is unsafe or untested there. WAL is also unsafe on network filesystems. Backups would have to copy the -wal and -shm files.
- WAL would help only external readers, such as the CLI or a backup while Selecta runs. If wanted later, enable it only under `#if !defined(__amigaos__) && !defined(__EMSCRIPTEN__)` in db.c next to the TRUNCATE pragma.

## Checks done

- Host syntax check of engine.c and the test passed, with the sdl compile_commands flags.
- Amiga syntax check of engine.c passed, with build/amiga/compile_commands.json.

## Build and tests to run (not run: no build allowed)

```
~/.claude/bin/buildq --purpose "d4f7: sync speed" --result <scratchpad>/sync.rc -- nice -n 19 cmake --build build/sdl --target selecta -- -j3
```

Also build the `src_plugin_reach_test` target, then run:

- `ctest -R 'src-plugin-reach'`. This is the pinning test: tests/engine/src_plugin_reach_test.c checks that testsrc is due before a sync, not due while a 1.5 s slow sync runs, and not due after the sync.
- `ctest -R 'dui-live-refresh-source|uhc|engine-library-ui-nowait|dui-sync'`. These check that the refresh at the end of a sync and the sync bar still work.

## Unverified

- The in-app rows/s after the fix. The synthetic 500k-song db was still seeding when the budget ran out, and it was deleted.
- How the time splits between the individual reads. No `sample` was taken.
- That `sync_running` is set by the first pump after `LIBRARY_SYNC`. The new test assumes it; if the job starts later, the queue entry covers the gap through `sync_next`.
- The UI shows live counts only every 5 s during a sync. The progress bar uses `sel_engine_sync_progress`, not the publish, so it should still move.
