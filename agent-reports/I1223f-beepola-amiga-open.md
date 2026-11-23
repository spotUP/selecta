# I1223f: plastic_galaxy.bbsong open_failed on Amiga Selecta

Verdict: cause found (data dir not seen by the seg). Rig PASS not obtained (UNVERIFIED). No code fix committed.

## Cause (evidence from temporary SYS:st/bb.log lines, since removed)
- Suspect (a), plugin not loaded: rejected. `rp_open size 27399` and `kind 3` (KIND_BEEPOLA) were logged from the seg. The probe maps .bbsong correctly.
- Suspect (b), data dir: CONFIRMED. The seg cannot read `BBMP_BEEPOLA_DATA` (the libnix seg has no usable getenv, and the setenv from the ami.py exec shell is not seen). load_data therefore uses g_data_dir, which is host config `support.dir`, here `SYS:Prefs/Env-Archive/.cache/selecta/support`. That dir was empty on the rig: `load zx48.rom dir=SYS:Prefs/Env-Archive/.cache/selecta/support fp=0`. Missing zx48.rom / p1d-samples.bin / svg-table-tail.bin makes the decoder refuse, so open returns open_failed with no guru. After copying the 3 files there: `fp=1`.
- Suspect (c), decoder refuses by itself: rejected. It refuses only because the data is missing.
- Second finding: with the data present, a seg built from a base WITHOUT I1223e (C++ exceptions) reset the machine on PLAY, twice. I1223e (b9831434, in main) removes that. The worktree branch was merged with main to include it.

## Fix
- Operational: the three Beepola data files must exist in the support dir (`<cache>/support`) on the Amiga. Nothing installs them there; that is the real gap.
- Recommended code fix (not done, over budget): install or fetch the 3 files into `<cache>/support` on first use or ship them with the player pack, and read `BBMP_BEEPOLA_DATA` through dos GetVar on Amiga.
- Host test `ctest --test-dir build/host -R bbmp-beepola-decode`, run in the main checkout (no code changed, no rebuild): 100% passed, 1 of 1, 4.9 s.

## Rig result: UNVERIFIED
- Post-merge seg: QUEUE_ADD rc 0, then PLAY did not return and the daemon stopped answering. Probable cause is the synchronous whole-song render (capped at 6M samples) on the emulated 68020; unconfirmed. The rig 2 process then vanished.
- Restart attempt: my `rig.py start` lacked `UPTERM_RIG=2` and booted RIG 1 (pid 73632, purpose text "Selecta session: Beepola open_failed on Amiga"). Rig 2 was never reachable again. Rig 2 was stopped, and rig.py removed build/rig2. RIG 1 is left running and untouched (never-stop-rig-1 rule); the parent decides.

## Unverified
- That plastic_galaxy plays on Amiga after the merge. open() duration on the 68020, and whether it blocks the daemon.
- Whether missing data alone, after I1223e, now refuses cleanly instead of crashing.

## Cleanup
Deleted rig2 dir (by rig.py). Worktree build/amiga (65 MB) is still to be deleted by the parent if not removed. No screenshots. Temporary logging in adapter.c reverted.
