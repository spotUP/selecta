# 8c4f: Amiga link of sel_seg_bbmp_psycle, second pass (universalis sched undefined)

Cause: Player.cpp:888-920 sets thread priority and CPU affinity via universalis::os::sched;
sched.cpp was not in the Amiga source list (plugins/replayers/bbmp_psycle/CMakeLists.txt), so
9 refs (sched::thread ctor/become_realtime/affinity_mask get+set, sched::affinity_mask ctor/size/
operator()/active_count) were undefined. Those 9 were the only undefined refs in psycle.rc.log.

Fix (commit 6288d8041, branch fix-8c4f-psycle-thread-name), same pattern as 8df89047d:
- CMakeLists.txt: add ${BBPSY_U}/os/sched.cpp to the Amiga list.
- bbmp/compat/amiga.hpp: CPU_SETSIZE 32 and CPU_ZERO/SET/CLR/ISSET on the existing
  `unsigned long cpu_set_t`; sched_/pthread_ get/setaffinity report CPU 0 only / succeed;
  sched_setscheduler, pthread_setschedparam, sched_get_priority_min/max are no-op stand-ins
  (one thread, no realtime scheduler; libpthread stays unlinked). Player.cpp untouched.

Probe: sched.cpp compiled with the module's exact Amiga command (compile_commands.json):
no errors; nm shows all sched symbols defined, only std::ios_base::Init undefined (libstdc++).

Link verdict: PENDING. buildq job, result file scratchpad 8c4f7aaa/psycle2.rc (log psycle2.rc.log).
Risk: other objects could surface new undefined refs only if the earlier link stopped early;
ld reports all undefined at once, so the 9 were the full set.
