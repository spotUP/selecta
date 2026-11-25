---
date: 2026-11-25
topic: Merge-when-built of this session's branches; Apple TV + TV window Mac check
tags: [merge, buildq, apple-tv, i1390a, i1390b3, i1521, i285o3, i285p, handoff]
status: draft
---

# Handoff: merge each branch when it builds (session 0fda0ae8, "musicplayer-4e")

## Task(s)

1. **Merge all this session's branches to main** (Johan 2026-11-25 "merge all branches to main", then chose "Merge each when it builds"). Each branch runs a buildq build plus its ctest subset. A result file with `build=0 ctest=0` means merge, then remove the worktree. Only this session's branches. Never touch i1503*, i285v, mui-flat-cycle-alias or worktree-agent-*.
   - DONE: Apple TV now-playing info (i1390a-npinfo), merged f133ed04.
   - DONE: TV screen window (i1390b3-tvwin), merged 392a9065.
   - DONE: Modland md5 list path (i1521a-md5), merged 058cc1ea. Worktree removed, branch deleted.
   - PENDING: UHC sync (i1521b-uhc-sync), sources (i285p-sources), source browse (i1521a-browse), YouTube extras (i285o3-extras). See Next Steps.
2. **Mac check for Johan** ("run it so we can test?"). The main Mac app was built at b88159eb (has f133ed04 + 392a9065) and launched at handoff. Johan still has to test it.
3. **Session handover** (this file).

## Critical References

- Ledger: `thoughts/spot/todos.md`, row `- [ ] MERGE-WHEN-BUILT` in `## Now`. It wins over this file.
- Scratchpad: `/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad` (S below). Result files hold `build=N ctest=N`.
- Design docs: `thoughts/shared/designs/2026-11-25-i1390b-tv-screen.md`, `thoughts/shared/designs/2026-11-25-i1521-source-browse.md`, `thoughts/shared/designs/2026-11-25-i1521d-mui-browse.md`, `thoughts/shared/designs/2026-11-23-i285g-youtube-video.md`.
- Build form: `BUILDQ_MAX_SECS=7200 ~/.claude/bin/buildq --purpose "musicplayer-4e: <task>" -- nice -n 19 cmake --build <dir> -- -j3`. Get Johan's go before any new build.

## Recent Changes (main)

- f133ed04 Apple TV now-playing info merge.
- 392a9065 TV screen window merge.
- 2120c0e4 missing quote fix in `tests/library_source_drill_test.c:87` (browse branch).
- 058cc1ea Modland md5 merge.
- Ledger commits: 8ffd78fc, b88159eb, 77cc3ca9 (agent; also swept others' uncommitted todos.md edits), e7793f10.
- Branch commits waiting for merge: i1521b 60ff1d67 (uhc test expects want_amp=4), i285p 2d46a9c2 (youtube-pipe STOP step), i285o3 7f98e7c1 (stale yt-dlp counts).

## Learnings

- **UHC sync failure** was a stale test expectation. `sel_amp_row` drops the AON row because AON has no extension-table entry. The fix is test-only: want_amp=4.
- **youtube-pipe on i285p** was not the i285o3 cause. OPEN returns at once (timed_ms=0), so the 500 ms sleep ended the script before `@stop_after` (3 s) fired. The fix is a 3500 ms sleep in `tests/net/youtube_pipe.cmake`. The same race likely exists on main (unverified).
- **source-search-view fails on main too** (`FAIL line 225: h_n != UINT32_MAX && h_n + 3u < v->row_n`; log S/main-ssv.log). It is not a branch defect. A non-zero ctest in rb-sources2 or rb-yt can therefore still be mergeable if the other tests pass. Read the ctest log, not only the summary line.
- On i285o3 the "Nothing synced yet" line is missing in source-search-view. yt-fix.sh dumps DBGNS state for it.
- The guard hook rejects agent briefs that lack the hand-back + `git worktree remove` + delete-scratch clause.
- `git worktree remove` of a worktree with a build tree can take several minutes. Run it in the background.

## Artifacts

- Handoff: this file.
- Result files in S: rb-main.txt (build=0), rb-md5.txt (build=0 ctest=0), pending rb-crawl2.txt, rb-sources2.txt (+ rb-sources2-ctest.log), rb-browse.txt, yt-fix-dbg.txt, yt-fix.txt.
- Running scripts: browse2.sh (i1521a-browse), yt-fix.sh (i285o3), rb-crawl2.sh (i1521b), rb-sources2.sh (i285p). All go through buildq.
- Worktrees: `/Users/spot/Code/MusicPlayer-i1521b`, `.claude/worktrees/i285p-build`, `.claude/worktrees/i1521a` (locked, browse), `.claude/worktrees/i285o3`.

## Next Steps (ordered)

1. (done) md5 worktree removed, branch deleted.
2. Get Johan's Mac result for the running app (build/sdl Selecta.app, launched at handoff). If he relaunches it, kill the old Selectas first. Steps for Mac:
   1. Play a song with AirPlay to the Apple TV. PASS: title, artist and cover show on the TV; audio is clean (his report was bad quality and no cover).
   2. Turn on the TV screen window (Settings, TV screen). PASS: the player window appears on the AirPlay display.
3. When rb-crawl2.txt shows build=0 ctest=0: merge i1521b-uhc-sync, remove `/Users/spot/Code/MusicPlayer-i1521b`.
4. When rb-sources2.txt exists: read rb-sources2-ctest.log. If the youtube tests pass (source-search-view fails on main too), merge i285p-sources and remove `.claude/worktrees/i285p-build`.
5. When rb-browse.txt shows build=0 ctest=0: merge i1521a-browse, unlock and remove `.claude/worktrees/i1521a`.
6. When yt-fix-dbg.txt exists: brief an opus agent to fix source-search-view (on main, since it fails there too). Then merge i285o3-extras and give Johan the YouTube video check (Mac).
7. After browse merges: start I1521c (Mac + text browse UI, sonnet) and I1521d (MUI browse, Opus design note first). Then run the Modland sync so the md5 list fills.
8. Tick every row in the ledger with proof as it finishes.

## Other Notes

- Johan deletes `i1390c-build` himself (`git branch -D i1390c-build`; it is not fully merged, and its changes are on main as 9374fbcd).
- Agents ac45d545 and a8e26b3b have reported. a8e26b3b's background run (rb-sources2) is still going.
- Untracked agent-reports/ and design files in the tree are from several sessions. Do not add them in bulk.
