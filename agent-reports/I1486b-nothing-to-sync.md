# I1486b: Sync Sources with nothing syncable

Cause: the shared state (sel_uim_sync_all_done) already ended the ask when no row was syncable, but nobody told the user: text UI left its start status "Syncing sources", MUI set no status.
Fix (shared): new sel_uim_sync_all_status(n) in src/uimodel/sources.c returns "Syncing sources" (n > 0) or "Nothing to sync" (n == 0). Callers: text UI sets cmd.status when _done fires (n = sync_all.n); MUI sets status line + toast from mui_srcs_sync_all's started count. Desktop (Mac) search_sync_start has no status text and no sync_all state, so unchanged; it sends syncs directly.
Test: tests/uimodel/search_group_test.c, ctest uim-search-group: PASS (no syncable row -> done + "Nothing to sync"; one remote syncable row -> queued n=1, done, "Syncing sources").
Builds: build/host uim_search_group_test, sel_plugin_text_ui, sel_plugin_mui_ui OK; build/amiga sel_plugin_mui_ui + selecta_uimodel OK.
Worktree was behind main; fast-forwarded to 3d7b3cde first.
Unverified: live text UI / rig run (later); Mac shows no message for the zero case.
Deleted: build/host and build/amiga in this worktree.
