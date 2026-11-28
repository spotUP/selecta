# d4f7 ctest triage (agent a864f644, 2026-11-28)

Build build/sdl came from e46508173. I re-ran each test alone with -j1. Logs are in
/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/d4f7-triage/<test>.log

| Test | Verdict | Evidence |
|---|---|---|
| dui-sync-banner | Flake under load | Passes alone (rc=0) |
| src-plugin-reach | Real regression, cause not found | Fails alone at tests/engine/src_plugin_reach_test.c:126 `g_test_rows == 1 && g_count == 3`, the SOURCES call after the second sync. d96ed0afb (SYNC-SPEED-D4F7) added that check. The Release test binary is stripped, so lldb could not read the counters, and no build was allowed. |
| dui-queue | Stale golden, change intended | Hash for desktop/queue-rgba32-1280x800@1.hash: got a629404af8da6d44, want c6476cc10cbde574. The golden was last blessed in ee0925bc4 (11-20). Since then the Queue page gained the view chooser (88aae0520) and the filter field (5f12cbeab), and the engine Radios row left the sidebar (de1271ebb). Check the frame by eye before reblessing. |
| dui-live-refresh-source | Real regression, not fixed | live_refresh_source.cmake:47 fails with "no drill row0": the --stats output has no drill line. Suspects: sidebar shift from de1271ebb, or the drill chooser from 61641157b. |
| dui-sidebar-radio | Real regression (test fixture), not fixed | sidebar_radio.cmake:97 "Radios stations matching module": got 0, want 1. The test from c47e74175 relies on the seeded Radios playlist, but a64287de1 and de1271ebb removed that seed on scripted runs. The test needs its own station fixture. |
| dui-collection-page | Real regression, not fixed | collection_page.cmake:170 "no chooser rectangle on the collection_views line". The chooser was moved or hidden; suspects 2d1376a44 and fe81a2d9a. |
| youtube-video | Real or timing, not fixed | youtube_video.cmake:135 "I285g-5: STOP did not kill the yt-dlp -g helper" fails alone, even after d44ee89ed. |
| library-source-drill | Real hang, not fixed | It also times out when run alone, after 600 s (library-source-drill.log). Next step: take a stack sample of library_source_drill_test while it hangs. |

No commits and no fix branch. The ledger notes under NIGHT-D4F7 are edited in the main checkout but not committed: the worktree guard refuses git commands in the main checkout.
