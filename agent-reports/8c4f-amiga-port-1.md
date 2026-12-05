# 8c4f-amiga-port-1: next host-only player on the Amiga (I1503A)

## Result
- Ported: snsf (Super Famicom SNSF via bsnes), commit 722df8aa5 on branch fix/8c4f-amiga-port-1. Code only, not built.
- Change: plugins/CMakeLists.txt gate for replayers/snsf now `SELECTA_GPL_PLUGINS AND (SEL_AMIGA OR (NOT EMSCRIPTEN AND NOT WIN32))`, same as qsf/kss.
  The snsf CMakeLists already had the full Amiga branch (sel_seg_snsf LoadSeg module, libco m68k, amiga_posix, amiga_zlib/miniz, -frtti -fexceptions);
  only the top-level gate (b33f4c861, "bsnes ICEs GCC 6.5") kept it off. That ICE is -fsyntax-only only; real -c passes on all 20 units (agent-reports/878b-snsf2.md).

## Host-only players left on main (plugins/CMakeLists.txt, NOT SEL_AMIGA), after this branch
- openmpt, bbmp_mxm, bbmp_onyx, bbmp_skale: off by Johan's decision 2026-11-27 (libopenmpt needs GCC 7.1+; row AMIGA-OPENMPT-GCC). Not touched.
- sunvox_lib: official precompiled SunVox binary library, cannot be built for m68k; sunvox2 (source build) is the Amiga twin. Not a port candidate.
- So no second player was portable in scope.

## Main thread must do
1. Configure + build build/amiga target sel_seg_snsf via buildq (one combined Amiga build). First full link of this module ever: watch for libstdc++ / libnix missing symbols (exceptions + RTTI on), libco m68k link.
2. Record m68k-amigaos-size of Players/sel_snsf; run tools/player_ram.py.
3. Rig check (rig 2, --ram 256, silent): play a real SNSF set (tests/m3 fetch_fixture cache, Wolfenstein 3D or Blackthorne), PASS = non-silent frames.
4. Host build unchanged (gate is the same off-Amiga); host ctest snsf-* need not rerun.

## Unverified
- Link and runtime on 68k never done; real-time speed on 020/060 unmeasured (bsnes is heavy; likely 060-only in practice).
- SEL_RP_MEMORY is a 16 MB estimate (probe.c:27), so the RAM gate will likely disable it on a 16 MB machine; that is the intended "disable the player, not the app" behaviour, but the figure is not measured.
