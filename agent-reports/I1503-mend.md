# I1503 bbmp mend backend port

Player: none left; every csrc player and I710 row is ported or blocked. Open blockers: Stonetracker I710ae (blocked finding), NerdTracker 2 I710o (non-commercial), Beepola I709b (I751), iXalance I708b (licence parked), SunVox I706 (plugin exists).
The one unported bbmp piece with no blocker: `mend` (bbmp src/bbmp/backends/mend.py), repair of slightly damaged .hvl/.ahx/.ftc/.sap/.st11 files before the replayer refuses them.

Done: plugins/replayers/zxtune/song_mend.c/.h (GPL, pure C, zx_mend(name, data, size, &out)); zxtune adapter.c rp_open retries zx_shim_open on the mended copy when the first open fails; CMake adds song_mend.c to the module; tests/zx_mend_test.c + ctest zxtune-mend-unit (host only, no ZXTune needed).
Verified: standalone compile -Wall -Wextra -Wshadow -Werror, test prints zx_mend_ok.
Unverified: full cmake/buildq build of the zxtune module and the retry path inside rp_open (no SELECTA_ZXTUNE_SRC checkout here); ctest registration not configured through cmake; no real damaged file decoded (Modland files named in mend.py not at hand). Only .ftc is in the zxtune extension list; .hvl/.ahx/.sap/.st11 rules fire only if the zxtune plugin is offered those files.
