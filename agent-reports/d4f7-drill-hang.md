# NIGHT-D4F7-DRILLHANG: library-source-drill hang and youtube-video step 6

Agent a16caa1c, 2026-11-28. Branch worktree-agent-a16caa1c00b5063f9.

## library-source-drill (I1521a, browse design sections 3-6 and 9)

Root cause: the test, not the product. The test opens the library at the fake a060 tier
(8 MB memsys5 heap, ~3 MB page cache) and fills 600k songs with random artists while all
~12 songs indexes exist. Each insert lands at a random spot in every index; the small cache
spills and re-reads index pages per row. Two stack samples showed pread, pagerStress pwrite
and fsync. The fill was still running after 6 min; ctest killed it at 600 s.

Fix (commit 51ed70b01, tests/library_source_drill_test.c): treat the fill as a bulk load.
Save the songs index SQL from sqlite_master, drop the indexes, insert, then run the saved
CREATE INDEX statements once. The recreate runs under `PRAGMA temp_store=FILE`, as the
schema.c index builds do (I787a): the build uses SQLITE_TEMP_STORE=2, and the in-memory
sorter ran the 8 MB heap dry (SQLITE_NOMEM, rc=7). The drill levels then run on the same
indexes as before, so the query budgets the test checks are unchanged.

Tried and rejected: lower cache_size (still NOMEM), fill at the host tier and reopen at
a060 (still NOMEM at the recreate).

Proof: the worktree test compiled against main's build/sdl libraries, run alone at nice 19:
`library_source_drill_ok`, real 126.6 s. Every drill level passed, including the letters
and formats CPU budgets.

Unverified: the ctest entry through main's build (scratchpad/mac-night4.rc did not exist).

## youtube-video step 6 (I285g-5)

Not reproduced. Step 6 alone (copy of the test with diagnostics), 3 runs one after the
other on a near-idle machine: 3/3 PASS, took 25 / 10 / 10 s, one `-g` run each, the helper
pid dead after STOP. The triage failures ran with other test runners and builds loaded.

Code reading: the cancel state in youtube.c (g_vid.pid, g_vid.cancelled) is per process,
not per lookup. engine.c video_stop already names the gap as a shortcut: a job that answers
between the state exchange and the cancel leaves a cancel nobody consumes. That gap makes a
later lookup give up early; it does not let a helper survive STOP. No evidence for a
product bug, so no product change. Verdict: load timing; the 25 s first run shows how close
a loaded machine gets to the test's 30 s bound.

If it fails again: run it alone and keep the diagnostics (pid state, `-g` count). A sleeping
non-zombie survivor or `-g runs=2` would point at the per-process cancel; the fix then is a
per-lookup cancel token in the source API.
