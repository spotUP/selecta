# NIGHT-D4F7: bbmp_psycle Amiga build, std::this_thread missing

## Cause
bebbo gcc 6.5.0b's libstdc++ has no gthreads, so `<thread>` declares nothing. Every Amiga LoadSeg C++ source force-includes
`plugins/shared/sel_amiga_cxx_compat.h`, which already supplies a stand-in `std::thread` but no `std::this_thread`.
`universalis/stdlib/thread.hpp:13` aliases `std::this_thread`, breaking Machine.cpp, Player.cpp, internal_machines.cpp.
Once past that, internal_machines.cpp:1643 also failed on `std::log10f` (a C++17 name gcc 6.5 lacks).

## Fix (not the furnace amiga_thread/ way, on purpose)
A first try with a psycle `amiga_thread/thread` shadow header failed: `redefinition of 'struct std::thread'` against
sel_amiga_cxx_compat.h:94. The shared compat header owns the thread stand-in, so it was extended there instead:
- `plugins/shared/sel_amiga_cxx_compat.h`: `thread::hardware_concurrency()` returns 1 and `namespace this_thread`
  (`yield`, no-op `sleep_for`/`sleep_until`), inside the existing `#ifndef SEL_NOTHREADS_H` guard so furnace is unchanged.
- `third_party/bbmp_psycle/bbmp/compat/amiga.hpp`: `std::log10f` forwarding to `::log10`.
Both are Amiga-only (the compat header is guarded by `__amigaos__` and only force-included in Amiga seg builds; amiga.hpp is
only force-included under SEL_AMIGA). Mac untouched.

`hardware_concurrency()` = 1 sends `Player::start_threads` down its existing single-thread path (`thread_count < 2`).

## Verification
The three objects were compiled with the exact `sel_seg_bbmp_psycle` commands from `build/amiga/compile_commands.json`,
force-include paths pointed at this worktree's headers, outputs to the scratchpad (main build dir untouched), via buildq.
Result: see ledger row NIGHT-D4F7.

## Not done
- Not linked, not run on a rig; other psycle objects not recompiled (the compat change only adds declarations).
