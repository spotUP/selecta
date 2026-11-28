# d4f7: AMP / Modules.pl still offered after sync (SYNC-AGAIN-D4F7, round 2)

Agent a5f21a38, 2026-11-27, base main 4616e2407 (contains a30389c24 + 63342eef3). No code change committed.

## Answer: "asks again" = the AMP sync never finishes, so no time is stored
- a30389c24 works: the UHC fetch now succeeds (curl ampsearch 200, 15.3 MB, 2.5 s; 94709 entries, 89399 kept rows).
- Built CLI (build/sdl selecta-cli 21:16), local copy of that JSON served on 127.0.0.1 via SELECTA_AMP_UHC:
  - empty db: 89399 rows in 35 s, `sync.amp` written. So the sync code stamps on completion; no key mismatch.
  - copy of Johan's 1 GB db (776181 songs): ~64000 rows in 91 s (~700 rows/s), then killed.
- Live app pid 22228 (build c233199a7), same db: source_songs amp 2478 -> 3374 (30 s) -> 18053 (12 min) -> 22021,
  i.e. ~25-50 rows/s, ~20x slower than the CLI on the same data. At that rate AMP needs ~40 min; no socket open,
  CPU 30-75%: the time is spent on the db side inside the app, not network.
- One walk per sync (uhc_sync.c: one GET, parse, 128-row SCAN_BATCH commits, stamp + `sync.amp` only at the end).
  No resume: rows already written stay, but quit/cancel/fail mid-walk stores no time, so the next start offers it again
  and the next sync redoes the whole walk (upserts).
- Modules.pl: same path, ~8900 rows; never got its turn (queued after AMP), source_songs still 12, no sync.modulespl.

## Likely cause of the in-app crawl (NOT proven)
- engine.c lib_gen_poll: during a sync the engine republishes library_serial every SEL_LIB_GEN_MIN_MS = 500 ms;
  lib_models_follow then re-reads the open collection page, folders, formats, composers, stats and SOURCES rows,
  all through the same single library worker (worker.c call_lock) the sync batches queue on. On a 776k-song library
  those re-reads likely take most of each 500 ms window. Needs a measurement (worker request timings in the app) before
  a fix; candidate fix: much longer publish interval while sync_running, or skip heavy follows during a sync.
- library.db journal_mode = delete (not WAL): every 128-row commit fsyncs journal + db, and any reader's SHARED lock
  blocks the writer (busy_wait gives up after 5 s -> batch fails -> sync_failed).

## Incident (my fault)
- My `sqlite3 -readonly .backup` of the live db (22:10-22:16, rollback-journal mode) held read locks for minutes.
  The live AMP sync stopped at 22021 rows at the same time and never resumed (no sync thread in `sample 22228`).
  Most likely my reader made a batch commit give up after 5 s, ending Johan's sync as failed. He needs to sync AMP again.
  Lesson for briefs: never read the live library.db while Selecta runs (copy only with the app closed).

## Unverified
- Which follow read (or other in-app work) eats the time; the 20x gap is measured, its split is not.
- That my backup ended the live sync (timing match only; no app log, stderr is /dev/null).
- No build, no test run. No host test changed: the real cause is not proven yet.

## Next row suggested
Instrument worker request time per kind during an in-app AMP sync (SELECTA_LIB watch stats exist: g_watch in worker.c),
then fix the follow rate. Consider WAL for library.db (also removes reader/writer blocking). Until then: AMP sync takes
~40 min in the app and must not be quit.

Scratch deleted: db copies (2 GB), JSON copy.
