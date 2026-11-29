# 8c4f psycle Amiga build check (2026-11-30)

Verdict: nothing to fix. All three failures in the brief come from stale logs.

- tasks/b4l6chclx.output (29 Nov 15:10): `universalis::os::sched::thread::thread()` undefined. Fixed earlier by 6288d8041 "Compile universalis sched.cpp into the Amiga psycle module" (CMakeLists.txt:28 lists os/sched.cpp). Root cause was a missing source in the build, not a call path to stub; the thread class compiles, Player only constructs it.
- tasks/b1fro62df.output (29 Nov 22:21): same timestamp as scratchpad amiga-psy3.rc (build 3, 37 of 65, bbpsy_machines.cpp FAILED). Fixed by ac1e47bfb (sincos/sincosl/asinh shims) and c256f0908 (lrintl/llrintl/lroundl/llroundl shims) in compat/amiga.hpp. That covers eq3, slicit, feedme, phantom, pluckedstring, sublime.
- Proof: scratchpad amiga-psy5.rc = 0 (22:35, "65 of 65 plugins built") and amiga-psy.rc = 0 (23:44, worktree with section-rename fix ec4e4336c, 65 of 65, 0 `_ZTV2mi` duplicate-section warnings; 33 remaining duplicates are identical psycle::host::Machine inline functions, harmless).
- ec4e4336c is on main (merge fa63162bf). third_party/bbmp_psycle is a plain directory, not a submodule.
- acidate.psy machines (from agent-reports/8c4f-psy-start.md): blitz12, gamefx13, filter-2-poles, delay, arguru-compressor; none of the six druttis plugins.

Pending: build 6 of build/amiga from main ("8c4f session: amiga build for psycle rig check", result scratchpad amiga-psy6.rc) is queued behind the rating build. Resume when amiga-psy6.rc exists: check rc 0 and "65 of 65", then the silent rig 2 acidate.psy check (row PSY-AMIGA-SILENCE).
