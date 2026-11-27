# CTFIX8-D4F7: 8 failing ctests on main (2026-11-27)

Branch worktree-agent-aad57ab945e970698, commit de1271ebb. Nothing below was rebuilt in the worktree: main's build/sdl compiles main's sources, so the main session must merge, then build and run the tests.

| Test | Kind | Root cause and fix | Verified |
|---|---|---|---|
| dui-collection-page | code bug | sel_engine_create seeded Radios unconditionally (I1554, 12671ac9c), defeating the scripted/--exec gate in apps/selecta/main.c (a64287de1). Test lib.db had `1 Radios, 2 alpha`, so PLAYLIST_ADD_SONG 1 filled Radios. Engine seed removed; main.c still seeds every UI. | no (needs build) |
| dui-live-refresh-source | code bug (same) | Dump showed sidelib_row "Radios" shifting the source rows. Same fix. | no (needs build) |
| dui-queue | golden | Hash a629404af8da6d44 vs c6476cc10cbde574. Part is the Radios sidebar row (fixed above), the rest is probably the Queue chooser (88aae0520). After the build, refresh with SELECTA_GOLDEN_UPDATE=1 only if the remaining diff is the chooser. | no |
| engine-source-drill | test bug | 6823efa89 added the HVSCFILTER noart page after the last stats read, so its drill rows were counted into `before`. The test now re-reads the stats. | no (needs build) |
| dui-source-drill | intended change | Root now has 5 rows (Letters, I1521a). Expectation 4 changed to 5. | yes: patched script vs main's Selecta, rc=0 |
| dui-sync-banner | intended change + open | Line 103: Jamendo without credentials is syncable but not due (f7f9cf1d3); the regex now collects `due=1 syncable=1`. Line 85 "no sync dialog at launch" also fails with main's unpatched script on the same binary that passed it earlier (engine_pumps=0 at the 800 ms dump). Looks like timing/load. Unresolved. | no |
| src-plugin-reach | stale binary | tests/src_plugin_reach_test (21:17) and sel_testsrc.dylib (21:16) predate the test change in d96ed0afb (22:42); the FAIL line matches old source. Rebuild only. | no |
| engine-library-ui-nowait | flaky | Passed on re-run (15.4 s) under load. No change. | yes (re-run PASS) |

## Main session next steps

    ~/.claude/bin/buildq --purpose "d4f7: ctest fix" --result <scratch>/ctfix.rc -- nice -n 19 cmake --build /Users/spot/Code/MusicPlayer/build/sdl -- -j3
    nice -n 19 ctest -j2 -R '^(engine-source-drill|engine-library-ui-nowait|src-plugin-reach|dui-queue|dui-sync-banner|dui-collection-page|dui-source-drill|dui-live-refresh-source|dui-sidebar-radio)$'

Also re-run the radios seed test: it may have expected the engine seed. If it does, move its expectation to the main.c path instead of restoring the engine seed.
