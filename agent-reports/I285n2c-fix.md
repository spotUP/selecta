# I285n2c save-merge ctest fix (design 2026-11-25-i285n2-merge-saved-row section 11 row 3)

Root cause: the test, not the engine. Violated invariant: an engine result that lands on the pump (scan_collect, wq done callbacks)
only happens while the shell pumps. `selecta-cli script` pumps only after a protocol line (sel_engine_pump_reads, which waits for the
write queue but not for a scan); `@sleep` is a bare usleep with no pump. So after `LIBRARY_SCAN` / `SOURCE_SAVE` the scan finished on
its thread (the file row was written) but scan_collect never ran, merge_origin_submit never queued SEL_LIB_REQ_MERGE_ORIGIN, and the
online songs row stayed. Proved with lldb on the 184c426f CLI: sel_library_scan_batch hit, sel_library_scrape_kick and
sel_library_merge_origin never hit. The merge SQL itself works on the failing db (pick query and merge_one_origin statements run clean
in the sqlite shell; library-meta-origin ctest passes).

Fix: tests/net/youtube_save_merge.cmake waits with `@scan_stats` (sel_engine_scan_wait pumps until the scan ends, scan_collect queues the
merge) then `STATUS` (pump_reads pumps until the write queue is empty: merge ran, queue keys retargeted, saved_merged logged) in place of
`@sleep 3000`. Added a check that the save runs print the `saved_merged local:` log line (the shells' toast, section 11). No engine or
library code changed; section 11 behaviour unchanged.

I285n2d (origin_owned in sel_library_scan_batch): only skips rows of pin batches; a LIBRARY_SCAN / save scan is not a pin batch, so no
interaction. Unverified at runtime: build/host is 184c426f, which predates the I285n2d merge b52c894a.

Files: tests/net/youtube_save_merge.cmake.

Checks: the edited script run by `cmake -P` against build/host (184c426f) binaries, all 4 cases (merge, conflict, restart, soundcloud)
print youtube_save_merge_ok, rc 0; saved_merged log seen in merge, conflict, soundcloud. Before: ctest youtube-save-merge-restart failed
"online songs row left: got '1', want '0'". No C file changed, so no cc -fsyntax-only run.

Ledger line:
[CODED 2026-11-25 branch worktree-agent-aad43c6dfc382d43a 1bdc4ad8, report agent-reports/I285n2c-fix.md; root cause was the test: CLI @sleep never pumps, so scan_collect never queued the merge; 4/4 cases pass via cmake -P against 184c426f binaries (youtube_save_merge_ok, saved_merged log seen); test-only change, no C touched, syntax check n/a; not built, needs combined build ctest save-merge*]
