# I285n2j2 + I285n2j3: missing-file toast and queue retarget

Branch worktree-agent-a293ad16ce79b413f, code commit 9fd3c070 (based on main 088edabc, which contains I285n2j 8bc1844f). Not merged and not built.

## Syntax check
The check runs in the buildq light lane (task b7r95pqu0). It had started when this report was written. It checks a git archive of
commit 9fd3c070, so it does not need the removed worktree. Resume when
/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad/syn.log has an `rc=` line.
rc=0 means clean, and each `FAIL <file>` line names a failed file.
The script deletes its archive copy (scratchpad/src9f) when it ends.

Amiga #if balance in engine.c: the depth is 0 at the end of the file and 0 at all three changed functions. No new #if was added.

## I285n2j2: toast "File missing, playing online"
Searched: `toast`, `saved_merged`, `SEL_EVT_LOG`, `sel_uim_open_fail_text`.
No shell acted on SEL_EVT_LOG lines before this change. SEL_EVT_LOG is already the engine event, so no new event was added.
A uimodel helper maps the log line to the text, and the three UIs only call it.
- include/selecta/uimodel/failtext.h, src/uimodel/failtext.c: new `sel_uim_log_toast_text(line)`.
  It returns the toast text for a "file_missing_online <key>" line and NULL for any other line.
- plugins/ui/desktop/desktop_ui.c ~20442 (SEL_EVT_LOG): shows the text with desk_toast.
- plugins/ui/text/text_ui.c ~3521: writes the text to the status line.
- plugins/ui/mui/mui_ui.c ~3600: writes the text to fail_pending, which mui_refresh puts on the status bar.
- Test: uim-failtext (tests/uimodel/failtext_test.c) has new asserts for this function.
- Out of scope: the saved_merged log line also has no shell mapping. The "Saved to Library" toast still fires when the save is sent.

## I285n2j3: queue retarget after the re-key
This mirrors wq_merge_origin_done and sel_queue_retarget.
- src/library/db/db.h: new optional payload `sel_merge_origin_out {char* text; size_t cap;}` for SEL_LIB_REQ_MERGE_ORIGIN.
- src/library/db/db.c:509 passes the payload on. db_internal.h has the new sel_library_merge_origin signature.
- scan.c rekey_missing_origins: after each committed re-key, appends "file\torigin\n" to the payload. A line that does not fit is skipped.
- src/engine/engine.c:
  - New constant SEL_MERGE_REKEY_MAX = 4096.
  - merge_origin_submit allocates op->res. If the allocation fails, the merge still runs, without the retarget.
  - wq_merge_origin_run passes the payload to the merge.
  - wq_merge_origin_done reads the pairs. It retargets each queue entry whose key equals the file key, or the file path without "local:".
    It emits queue_changed when an entry moved.
  - wq_link_done passes res NULL, which the code handles.
- apps/selecta-cli/main.c: new `@queue_keys` hook that prints "QUEUE_KEYS ...".
- Test: library-origin-missing-queue (tests/net/library_origin_missing_queue.cmake, registered in tests/CMakeLists.txt).
  It queues a missing local file twice, once by key and once by plain path, then rescans.
  It expects both queue entries to have the online key and the songs row to have source online.

## Unverified
- Nothing is built and no test has run: uim-failtext, library-origin-missing-queue, library-origin-missing.
- Whether QUEUE_ADD auto-play of the missing file changes the queue before the scan runs.
- Whether CLI STATUS pumps until wq_merge_origin_done has run.
- Re-key pairs past the 4096-byte cap are not retargeted. No test covers this.
- No live check of the toast in any of the three UIs.
- No Amiga compile. The new code is plain C outside any #if.
