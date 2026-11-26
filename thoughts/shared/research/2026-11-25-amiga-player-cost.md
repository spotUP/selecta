---
date: 2026-11-25
topic: Amiga player CPU and RAM cost per tier, and Amiga TCP receive speed (I1530a)
tags: [amiga, pi-offload, performance, players, network, I1530]
status: partial
---

# Amiga player cost per tier (I1530a)

Implements plan `thoughts/shared/plans/2026-11-25-pi-offload.md` section 2, rows A1 (CPU + RAM per tier) and A2 (TCP receive speed). Feeds the I1530d route rule.

## Summary

- Families: 78 `plugins/replayers` dirs. 66 have an Amiga build output (15 on main `build/amiga/Players`, the other 51 only in branch builds: `.claude/worktrees/i1503a-merge/build/amiga-merge/Players` and `.claude/worktrees/agent-a310f593f7f9b0739/build/amiga/Players`, not merged). 12 have no Amiga build at all (the host-only families, `thoughts/spot/agent-reports/amiga-host-only-players.md`).
- Verdict counts, 68020 tier: 13 Pi candidate, 65 unknown.
- Verdict counts, 68060 tier: 13 Pi candidate, 65 unknown.
- Heaviest measured on 020 (CPU percent of real time): none: no CPU cell is measured (see Rig batch result).
- TCP receive: not measured (see Rig batch result).

## Method

**CPU, 68020.** Rig 2, `rig.py start --emu amiberry --exact --ram 256` (68020 cycle-exact, 68882 FPU, no JIT, real speed). `selecta-cli render <song> --output RAM:o.wav --seconds 2 --rate 44100` prints `pump_ms=<n> frames=<n>` on stderr (`apps/selecta-cli/render.c:352`). `pump_ms` comes from `host.clock_ms()`, which is emulated time on the rig, so CPU percent = `pump_ms / (frames / 44100 * 1000) * 100`. Binary: `selecta-cli` + `Players/` from `.claude/worktrees/agent-a310f593f7f9b0739/build/amiga` (the only existing Amiga build that has both a `selecta-cli` and the tier-1 C ports; no new build was made). Script: scratchpad `i1530a-batch.sh`, raw log `i1530a-cpu020.txt`, table generator `i1530a-gen.py`.

**CPU, 68060.** Not measured. The rig's 060 mode runs with JIT at host speed, so its timing is meaningless. Every 060 cell is the 020 number divided by 20 (rough 060/50 MHz vs 020/14 MHz integer ratio), marked EST, and is UNVERIFIED. A real number needs Johan's real 060 (Replay) or a cycle-exact 060 config; neither was used in this task.

**RAM.** Peak RAM numbers are cited from earlier vamos runs (`tools/player_ram.py`, vamos `-l mem_alloc:info`, 68020, 16 MB): `thoughts/spot/agent-reports/I1313.md:50-63` and `thoughts/spot/agent-reports/I1503A-t1rig-b.md:3-26`. Where only a manifest `SEL_RP_MEMORY` exists, the declared value is shown and the peak is UNVERIFIED. No new RAM run was made.

**TCP receive (A2).** On the same rig: Mac `python3 -m http.server` serving a 4 MB random file on 127.0.0.1:18530, Amiga `selecta-cli fetch http://127.0.0.1:18530/blob.bin --out NIL:` (prints `body_bytes` and `elapsed_ms`, `apps/selecta-cli/fetch.c:138`), two runs.

**Important: the TCP number is emulator speed, not Johan's real Replay NIC.** UAE bsdsocket hands the Amiga's socket calls to the Mac's own TCP stack (`~/Code/UP-Term/vtcon/tools/rig/paths.py:200`), so there is no emulated network card, no Amiga TCP stack (Roadshow / AmiTCP) and no wire. It measures the cost of the Amiga-side copy loop in `selecta-cli` at cycle-exact 020 speed plus emulator overhead. The real number must come from the Replay's own NIC; until then, A6's 250 KB/s threshold has no real measurement behind it.

## Rig batch result (2026-11-25, no numbers)

The batch ran end to end on rig 2 (first boot timed out on wasabid, the retry came up after about 300 s; rig stopped and its folder removed by rig.py). Every render exec returned rc 2 and the captured RAM:o.txt was empty, for all 21 players and both fetches. So no pump_ms, frames, body_bytes or elapsed_ms line was produced. Cause not found. Suspects, in order: the AmigaDOS `*>` stderr redirection in the exec line, the a310 selecta-cli failing to start from RAM:sel (stack, missing library, or Players path), or the put of the binary failing silently. Next step: one exec of `RAM:sel/selecta-cli render ... --output RAM:o.wav --seconds 2` with no redirection, read its rc and output, then fix the batch line and re-run. Raw log: scratchpad i1530a-cpu020.txt.

**Rerun 2026-11-25 (later).** Root cause of the empty output: `ami.py exec` returns only the command's stdout through wasabid, and `pump_ms` is printed on stderr, so the old `type RAM:o.txt` step never saw it; the rc 1 rows were the PollyTracker fixture (no Amiga replayer, see ledger I1530a-r). Batch now writes stdout to RAM:o.txt and stderr to RAM:e.txt (`*>`) and reads both back with `ami.py get`; the first row (hively) checks that `*>` works. Rerun launched detached; rig 2 staging was queued behind other sessions' builds. Numbers pending: scratchpad `i1530a-cpu020.txt`.

**Rerun result (I1530a-r2, 2026-11-25).** Still no numbers. The log says `== NOTE no pump_ms with *> on first row` and has 1 pump_ms match: the AmigaDOS `*>` redirection did not put stderr in RAM:e.txt, so every row also logged `ERR: cannot open for reading (Error 205)` from the get of e.txt. The klystron fixture (ringmod.kt) hung for the full 900 s and ignored Ctrl-C. Fix coded instead of another redirection guess: `selecta-cli render --timing stdout` prints the pump_ms line on stdout (default stays stderr), commit 25fd25ca. The batch script now passes `--timing stdout >RAM:o.txt` and no longer reads e.txt. Next: Amiga 020 selecta-cli rebuild (main thread, ask Johan first), rerun the batch on rig 2, then run `i1530a-gen.py` to fill the table. Skip or time-box klystron until its hang is understood.

## Verdict rule

Johan 2026-11-25: a format struggles on a tier if it needs more than about 70 percent CPU, goes over the RAM budget, or has no native Amiga port yet.

- **native**: Amiga build exists, CPU measured at 70 percent or less, peak RAM within budget.
- **Pi candidate**: no Amiga build, or CPU over 70 percent, or RAM over budget.
- **unknown**: Amiga build exists but CPU was not measured (no fixture on the rig, or the render failed).
- RAM budget: 12 MB (16 MB machine minus OS and Selecta) for both tiers. One budget is a shortcut; split per tier when A6 sizes the 060 RAM.

## Caveats

- The rig `--exact` 020 has a 68882 FPU and 8 MB fast + 64 MB Z3 RAM. A stock A1200 has no FPU and a 24-bit bus. Players that use float math (sunvox, pxtone, furnace, stb_vorbis, the C++ ports) will be much slower on a stock A1200 than measured here.
- Offline `render` cost is not the same as live play. kplayer, playsid and nuade drive Paula (or the SID emulation) directly when they play live, so their live cost can be lower than the render number.
- One 2-second excerpt per family. Song choice changes the cost (channel count, effects, sample rate). Treat each number as an order of magnitude.
- 51 of the 66 native builds are on unmerged branches (i1503a-*), so "native yes" for them means "built and loads", not "on main".
- Fixtures used per family are listed in `i1530a-batch.sh`. Families without a row in that list have no fixture on disk or no `selecta-cli` that loads them (the merge build has no `selecta-cli`).

## Table

| family | native Amiga port | CPU % 020 | CPU % 060 | peak RAM | source | verdict 020 | verdict 060 |
|---|---|---|---|---|---|---|---|
| 98fmplayer | yes (branch build) | UNVERIFIED | UNVERIFIED | 0.94 MB | not measured; RAM: thoughts/spot/agent-reports/I1503A-t1rig-b.md:3-26 | unknown | unknown |
| adplug | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| arkos | yes (main) | UNVERIFIED | UNVERIFIED | 0.50 MB declared | not measured; RAM: plugins/replayers/arkos/probe.c:58, peak UNVERIFIED | unknown | unknown |
| bbmp_adlib | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_axs | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_ay | yes (main) | UNVERIFIED | UNVERIFIED | 16.00 MB declared | not measured; RAM: plugins/replayers/bbmp_ay/probe.c:66, peak UNVERIFIED | Pi candidate | Pi candidate |
| bbmp_berotracker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_boyscout | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_buzz | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_buzzic | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_cybertracker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_darkwave | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_digitrekker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_fac | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_iigs | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_jxs | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_kdm | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_maxtrax | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_mgb | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_monotone | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_musicline | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_mxm | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| bbmp_ned | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_nez | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_ntgs | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_onyx | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| bbmp_piece | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_playerpro | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_psycle | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| bbmp_ptk | yes (main) | UNVERIFIED | UNVERIFIED | 0.37 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 (partial) | unknown | unknown |
| bbmp_sbstudio | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_sclub | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_shroom | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_skale | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| bbmp_smufi | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_smx | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_spu | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_synder | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_t0ast | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_tss | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_unitrk | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_vgemm | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| bbmp_victracker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_wsr | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| bbmp_wwsnd | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| chipnsfx | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| dr_flac | yes (main) | UNVERIFIED | UNVERIFIED | 0.14 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| eupmini | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| furnace | no | UNVERIFIED | UNVERIFIED | 8.00 MB declared | not measured; RAM: I1503A-tp-furnace.md:15 (guess), peak UNVERIFIED | Pi candidate | Pi candidate |
| gme | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| goattracker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| hively | yes (main) | UNVERIFIED | UNVERIFIED | 1.61 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| klystron | yes (main) | UNVERIFIED | UNVERIFIED | 1.29 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| kplayer | yes (main) | UNVERIFIED | UNVERIFIED | 0.02 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| kss | yes (branch build) | UNVERIFIED | UNVERIFIED | 1.86 MB | not measured; RAM: thoughts/spot/agent-reports/I1503A-t1rig-b.md:3-26 | unknown | unknown |
| libvgm | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| mdxmini | yes (branch build) | UNVERIFIED | UNVERIFIED | 0.52 MB | not measured; RAM: thoughts/spot/agent-reports/I1503A-t1rig-b.md:3-26 | unknown | unknown |
| minimp3 | yes (main) | UNVERIFIED | UNVERIFIED | 0.04 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 (host shim) | unknown | unknown |
| nuade | yes (main) | UNVERIFIED | UNVERIFIED | 1.97 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| openmpt | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| organya | yes (main) | UNVERIFIED | UNVERIFIED | 0.89 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| playsid | yes (main) | UNVERIFIED | UNVERIFIED | 1.93 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 (partial) | unknown | unknown |
| psgplay | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| pt3 | yes (main) | UNVERIFIED | UNVERIFIED | 0.12 MB declared | not measured; RAM: plugins/replayers/pt3/probe.c:32, peak UNVERIFIED | unknown | unknown |
| pxtone | yes (main) | UNVERIFIED | UNVERIFIED | 0.97 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| qsf | yes (branch build) | UNVERIFIED | UNVERIFIED | 0.51 MB | not measured; RAM: thoughts/spot/agent-reports/I1503A-t1rig-b.md:3-26 | unknown | unknown |
| sawteeth | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| sid | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| sndh | yes (branch build) | UNVERIFIED | UNVERIFIED | 1.61 MB | not measured; RAM: thoughts/spot/agent-reports/I1503A-t1rig-b.md:3-26 | unknown | unknown |
| snsf | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| stb_vorbis | yes (main) | UNVERIFIED | UNVERIFIED | 0.62 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| stonetracker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| sunvox_lib | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |
| sunvox | yes (main) | UNVERIFIED | UNVERIFIED | 1.66 MB | not measured; RAM: thoughts/spot/agent-reports/I1313.md:50-63 | unknown | unknown |
| tiatracker | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| xmp | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| ym | yes (branch build) | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | unknown | unknown |
| zxtune | no | UNVERIFIED | UNVERIFIED | UNVERIFIED | not measured; RAM: - | Pi candidate | Pi candidate |

## Builds needed for the missing numbers (not started; Johan must give a go)

1. `selecta-cli` in the merge tree, so the 51 branch-only players can be timed with their own ABI: `~/.claude/bin/buildq --purpose "musicplayer-4e: I1530a player cost" -- nice -n 19 cmake --build /Users/spot/Code/MusicPlayer/.claude/worktrees/i1503a-merge/build/amiga-merge --target selecta-cli -- -j3`.
2. After that, re-run `i1530a-batch.sh` with `B=` pointing at the merge tree and one fixture per bbmp_* family from `tests/m3/fixtures/.cache` (fetched by the `.SOURCE` sha256 lists).
3. RAM peaks for the 51 branch-only players: `tools/player_ram.py` with `--amiga-bin` on the same merge tree (needs step 1).
