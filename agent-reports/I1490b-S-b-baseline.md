# I1490b S-b baseline on main (d11b3ba4)

Question: do mui-mac-hook-parity, mui-open-nomui, mui-song-arg, mui-exec-queue fail on main without S-b (1931a04b)?

Method: scratchpad build dir, `cmake -S . -G Ninja -DCMAKE_BUILD_TYPE=Release` from main HEAD, `buildq ... --target selecta -j3`, ctest -R on the 4 tests.

Results on main:
- mui-mac-hook-parity: FAIL. It is a pure cmake script (tests/ui/mui_mac_hook_parity.cmake, no binary). It reports desktop sel_uim_* hooks with no MUI twin and no entry in tests/ui/mui_mac_hook_parity.exempt. Same failure as S-b saw, so not caused by S-b.
- mui-open-nomui, mui-song-arg, mui-exec-queue: FAIL on main, "exit no such file or directory" (selecta binary absent). INCONCLUSIVE as a baseline: the selecta target did not finish building. Run 1 was killed by buildq at 3600 s (about 2200 of 2514 steps), run 2 was killed by buildq "no CPU progress for 634 s (hung)" while queued behind other sessions' builds. The failure cause is the missing binary, identical to what S-b reported, so these 3 are not evidence of an S-b regression, but they are also not proven to pass on main.

Conclusion: S-b did not cause the mui-mac-hook-parity failure. The other 3 need a built selecta; rerun them where a selecta build exists (e.g. S-b branch build vs main build) to settle.
Scratch build dir deleted.
