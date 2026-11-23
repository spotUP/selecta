# I1223f: Beepola support-file download action

## Done (branch worktree-agent-a6c8da0515f3a0724, not merged)
- Engine: `sel_support_get_plugin(cache, plugin, consent, &total, &worst)` in src/library/support.c/.h. Loops the existing manifest for one plugin ("beepola" = zx48.rom, p1d-samples.bin, svg-table-tail.bin), reuses `sel_support_get` (consent gate, SHA-256, cut pieces, `<cache>/support/`, no request when cached). Returns files present afterwards.
- Uimodel (single source): include/selecta/uimodel/support.h + src/uimodel/support.c: `sel_uim_support_label(have,total)`, `sel_uim_support_enabled(consent,have,total)`, `sel_uim_support_status(consent,have,total,result,...)`. Takes the `sel_support_result` number, no library link.
- Test: tests/uimodel/support_test.c, ctest `uim-support` (consent 0 makes no request and still counts cached files, unknown plugin, unreachable server with consent, all label/status strings).
- Existing `selecta-cli support get beepola-data` already is the CLI path; unchanged.

## Findings
- Mirror endpoint does NOT exist: no "support"/"beepola"/"zx48" in ~/Code/hippoplayer.se/thoughts/shared/server-changes-for-agents.md. The manifest still points at raw.githubusercontent.com (https, pinned commit). Not changed, no live URL invented.
- Amiga HTTP: `sel_http_request` (src/library/net) is the one client; it also does https via src/library/net/tls_amissl.c. A plain `http://` mirror URL in the manifest works through the same call, so no new client is needed.
- Proposed scheme: `http://hippoplayer.se/support/<file>` (zx48.rom, p1d-samples.bin, svg-table-tail.bin, default.wdb), whole files, no cut. Manifest rows then get cut_len 0, size = file size, sha256 = file hash (piece hashes already in the manifest). The hippoplayer.se session must add the route; then flip the manifest urls (one edit in k_builtin). Needs Johan's decision: mirror hosting of maker-owned files that "may not be passed on" is the same licence question as the upstream fetch.

## Not done (unfinished, ledger rows)
- Mac desktop wiring: the desktop plugin reaches the engine only through commands, so it needs (a) a new command SUPPORT_GET in include/selecta/commands.def + engine handler calling `sel_support_get_plugin` on a worker thread, with consent from `library.support_downloads`, (b) a state field have/total/last result, (c) a button + status row under the Settings rows in plugins/ui/desktop/desktop_ui.c (draw_settings / settings_click, before the About block) using the model helper. Estimated one sonnet agent row.
- MUI twin: Settings window button + status using the same helper.
- Text UI twin: Settings page line + key.
- Amiga rig check of the plain-http fetch once the mirror exists.
- Pref label: "library.support_downloads" row still reads as the raw pref; the status text says "Turn on Support Downloads in Settings first".
