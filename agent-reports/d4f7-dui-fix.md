# d4f7 DUI ctest fix (agent adadad0d, 2026-11-28)

Design doc section: I1077 live view refresh (thoughts/spot/plans/2026-11-05-I1077-live-view-refresh.md, I1077a scenario) and the
collection page view chooser (I1388L-VIEW / I1550-KEYS chooser placement, as named in tests/dui/collection_page.cmake).

Verdict for both: the tests are outdated by intended changes. Neither is a product bug. Fix: c9c47eecb on branch
worktree-agent-adadad0d99f4d1d96. NOT RUN YET: main's build (442a8c90d, mac-night4.rc) was still running.

## Evidence (triage dumps, scratchpad/d4f7-triage/*.log)

Neither failing run printed a `plpage`, `collection` or `drill` line. Those lines are printed only while a collection page is open,
so the sidebar click that opens the page missed. The chooser and drill code were never reached. The 24 KB dump buffer was not full
(the logs are 21-23 KB with headers).

### dui-live-refresh-source

- `sidelib_row 25 12 1798 196 48 ... kind=7 Test Source` on a 1280x1600 canvas, so the clicked row is below the canvas.
- Every source plugin is a sidebar row in name order. These sources were added after the test was written (af0ec9ab6, 11-05) and
  sort before "Test Source": AmigaRemix and Remix.Kwed.org (e97466b4f), AMP (de822cc5e), Cat Rave (94b3d1b7e), SoundCloud
  (556799152), Bandcamp and Mixcloud (0e0c4722f). They are intended product additions.
- The suspects de1271ebb (which removes a row, so rows move up) and 61641157b (the drill chooser) are not the cause.
- Fix: click the Sources chip (sidechip 4) first, then find Test Source in that dump. source_drill.cmake already does this for
  the same reason. All checks are unchanged.

### dui-collection-page

- 2d1376a44 added the 1024x700 and 900x600 loop cases and says "Unbuilt: syntax-checked only". They never passed.
- At 1024x700 the sidebar chips wrap to five lines (y 264..486), and `sidelib_row 3 12 674 176 48 ... alpha` overlaps the player
  bar (bar art at y=636, canvas ends at 700). open_run's click lands on the bar, so the page never opens.
- Only the width moves the chooser (col_style_rect checks the room right of the sort button), so the narrow cases now run at
  1024x1000 and 900x1000. Every overlap check is unchanged. fe81a2d9a only fixed the parse error in the same block.

## Unverified / for the resumer

- Resume when scratchpad/mac-night4.rc exists and holds 0. Then run
  /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/dlr/verify.sh
  (nice 19, one test at a time, silent mem backend). If both print rc=0, merge the branch.
- Risk: if the Sources chip list still pushes Test Source past ~1520 px, the live-refresh run fails with "no sidebar row". In that
  case, raise the canvas height.
- Possible product item, not filed: at a 1024x700 window the sidebar chips use about 230 px over five lines, so only two Library
  rows show above the player bar. This is I1221 design (every chip shown on the desktop tier), so Johan decides if it is a defect.
