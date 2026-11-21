# I1484 + I1486 MUI source page

## Changes (plugins/ui/mui/mui_ui.c)
- I1484: source on/off check (icon-only, last in the source row, as on the Mac) via mui_make_check; click calls mui_srcs_toggle -> mui_source_toggle -> sel_uim_sources_off_line (shared uimodel). Refresh resets state from engine truth (MUIA_NoNotify).
- I1486: Sync Sources now uses shared sel_uim_sync_all (as text UI, I1485): start, send SOURCES, collect rows from SOURCES LIBRARY_RESULT, then mui_srcs_sync_all once sel_uim_sync_all_done.
- tests/ui/mui_mac_hook_parity.exempt: dropped sel_engine_sources_pending exemption (MUI now calls it).

## Commits
7b9affcb (both rows, one commit), d09f0329 (exemption).

## Tests
Host build + parity test mui-mac-hook-parity PASS after exemption fix; Amiga cross build OK. Engine tests `sources`, `sources-off` Not Run (missing build/host/tests/songs, environment).

## Rig
NOT VERIFIED. Rig 2 start (--ram 256) stayed "down" for 5+ minutes (queued behind other sessions' starts, fs-uae hang known). Stopped, build/rig2 removed (rig clear saved 39 MB under UP-Term build/rig-saved/2, left untouched). Needs a rig check: HVSC source page, toggle switch, press Sync Sources.

## Cleanup
Deleted worktree build/amiga and build/host (173 MB total).
