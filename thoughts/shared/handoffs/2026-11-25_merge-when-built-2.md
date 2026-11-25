---
date: 2026-11-25
topic: Session musicplayer-4e handoff 2, four builds pending merge
tags: [handoff, merge, i1522, i1521a, i1390d, i285g, i1530a]
status: draft
---

# Handoff: four branches waiting on build results

Scratchpad S = /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad
Background scripts write one result file each. They may die when the session ends; if a result file is missing and its buildq job is gone (`~/.claude/bin/buildq --status`), rerun the script from S with run_in_background.

## Next steps (in order, merge each as it passes)

1. Browse speed (I1521a-PERF, branch i1521a-browse, worktree .claude/worktrees/i1521a). Script rb-browse5.sh, result rb-browse5.txt. Build passed 14:39; ctest was on the last test (library-source-drill). On build=0 ctest=0: merge main into branch, merge to main, unlock + remove worktree, delete branch. Then start I1521c (Mac + text browse UI, sonnet) and I1521d (MUI browse, Opus design note first).
2. TV first slice (I1522-T1T20, branch i1522-tv, worktree .claude/worktrees/i1522-tv). Unit tests pass (tv-t1t20.txt). App build script tv-app.sh, result tv-app.txt. On build=0: merge, remove worktree, delete branch, build main, kill old Selectas, launch, give Johan the Mac TV test (steps in todos row I1522-T1T20 notes / design doc thoughts/shared/designs/2026-11-25-i1522-tv-ui.md). Follow-up row I1522-T20b (dead TV Mode item in text/MUI menus).
3. YouTube slow start (I285g-5, worktree .claude/worktrees/agent-a5597dcc982081b2b, branch i285g5-slowstart). First run killed by buildq hang guard at step 1991/2034 (no CPU 302 s). Requeued: yt-slow.sh, result yt-slow.txt. If it hangs again at the same step, find the stuck target in yt-slow-build.log instead of requeueing. On build=0 and youtube tests pass: merge, remove worktree, Mac YouTube test for Johan.
4. AirPlay fix (I1390d, worktree /Users/spot/Code/MusicPlayer-i1390d-airplay). Script airplay-fix.sh, result airplay-fix.txt plus airplay-fix-failnames.txt. Merge when build=0, amiga=0 and fail names are a subset of main-failnames.txt.
5. Amiga player cost (I1530a-r). Render rc 1 was a wrong fixture (C64 polly mod), batch script fixed (ledger e660c9ab). Next: run S/i1530a-batch.sh on rig 2 (--ram 256, silent, stop rig after). If kplayer or playsid still fail there, hunt start_failed at src/engine/engine.c:3338. vamos sweep result i1530r-vamos.txt probably never written (agent stopped).
6. I1449c: about 37 dui title-case test failures on main. Start when disk allows (3.7 GB free at handoff).

## Gotchas

- Known main failures that never block a merge: source-search-view, dui-viz-sid-design, I1449c title-case tests.
- `ami.py exec` returns only the exit code; use `ami.py long` or redirect stderr to a RAM: file.
- Never touch other sessions' branches: i1503*, i285v, mui-flat-cycle-alias, worktree-agent-*, agent-a283fe086d213d98c, agent-a5aa21d41ccad16f6.
- vtcon/build/rig2 (1.5 GB) left in UP-Term; UP-Term is read only for this project.
