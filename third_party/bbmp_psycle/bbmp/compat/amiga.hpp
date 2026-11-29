// I1503A: AmigaOS (m68k, bebbo gcc, no threads, no dlopen) prelude for the Psycle engine, included before compat.hpp when SEL_AMIGA is set.
// diversalis cannot detect this platform; it is told here (generic unix, big endian) and universalis gets single-thread stand-ins.
#pragma once
#define DIVERSALIS__OS
#define DIVERSALIS__OS__UNIX
#define DIVERSALIS__CPU
#define DIVERSALIS__CPU__ENDIAN 4321
#define DIVERSALIS__CPU__ENDIAN__BIG
#include <cstddef>
#include <cstdlib>
#include <cmath>
// newlib hides sincos behind __GNU_VISIBLE and has no sincosl; libstdc++ leaves asinh out of std (universalis cmath.hpp needs all three)
extern "C" { void sincos(double, double*, double*); void sincosf(float, float*, float*); }
static inline void sincosl(long double x, long double* s, long double* c) { double a, b; sincos(double(x), &a, &b); *s = a; *c = b; }
static inline long lrintl(long double x) { return lrint(double(x)); }
static inline long long llrintl(long double x) { return llrint(double(x)); }
static inline long lroundl(long double x) { return lround(double(x)); }
static inline long long llroundl(long double x) { return llround(double(x)); }
namespace std { using ::asinh; using ::asinhf; using ::acosh; using ::atanh; }
#include <mutex>
// posix_memalign (universalis aligned_alloc) is not in libnix.
inline int posix_memalign(void** p, std::size_t, std::size_t n) { *p = std::malloc(n); return *p ? 0 : 12; }
#define DIVERSALIS__OS__POSIX
// thread_name.cpp names threads by pthread_self(); host gets <pthread.h> through other headers. One thread runs everything here,
// so it has a fixed id and libpthread (a runtime for a threaded process) is not linked into the LoadSeg module.
#include <pthread.h>
extern "C" inline pthread_t pthread_self(void) { return 1; }
namespace std {
using ::lround;
inline float log10f(float x) { return static_cast<float>(::log10(static_cast<double>(x))); } // C++17 name, not in gcc 6.5 libstdc++ (internal_machines.cpp)
// libstdc++ keeps lock_guard, unique_lock and once_flag; only the mutex classes need gthreads.
// One thread runs everything, so the locks are empty (the helper's host.cpp already says so for the thread pool).
#ifndef SEL_AMIGA_CXX_COMPAT_H // the force-included shared compat header already gives std::mutex
struct mutex { void lock() {} void unlock() {} bool try_lock() { return true; } };
#endif
struct recursive_mutex : mutex {};
struct timed_mutex : mutex {};
struct recursive_timed_mutex : mutex {};
struct condition_variable { void notify_one() {} void notify_all() {} template<class L> void wait(L&) {} template<class L, class P> void wait(L&, P) {} };
struct condition_variable_any : condition_variable {};
enum class cv_status { no_timeout, timeout };
}
#include <time.h>
#ifndef CLOCK_PROCESS_CPUTIME_ID
#define CLOCK_PROCESS_CPUTIME_ID 2 // clocks.cpp names them; the process clock is reported as unsupported on this OS
#define CLOCK_THREAD_CPUTIME_ID 3
#endif
inline int clock_getcpuclockid(int, clockid_t*) { return 1; } // no per-process CPU clock
typedef unsigned long cpu_set_t; // universalis sched.hpp names it; the single-thread helper never sets an affinity
// universalis sched.cpp (Player.cpp sets thread priority and affinity): one CPU, one thread, no realtime scheduler.
// The calls succeed as no-ops so the player keeps its single thread; libpthread is not linked (see pthread_self above).
#include <sched.h>
#include <sys/types.h>
#define CPU_SETSIZE 32
#define CPU_ZERO(s) (*(s) = 0)
#define CPU_SET(i, s) (*(s) |= 1UL << (i))
#define CPU_CLR(i, s) (*(s) &= ~(1UL << (i)))
#define CPU_ISSET(i, s) ((*(s) >> (i)) & 1UL)
inline int sched_getaffinity(pid_t, std::size_t, cpu_set_t* s) { *s = 1; return 0; }
inline int sched_setaffinity(pid_t, std::size_t, cpu_set_t const*) { return 0; }
inline int pthread_getaffinity_np(pthread_t, std::size_t, cpu_set_t* s) { *s = 1; return 0; }
inline int pthread_setaffinity_np(pthread_t, std::size_t, cpu_set_t const*) { return 0; }
inline int sched_setscheduler(pid_t, int, sched_param const*) { return 0; }
extern "C" inline int sched_get_priority_min(int) { return 0; }
extern "C" inline int sched_get_priority_max(int) { return 0; }
extern "C" inline int pthread_setschedparam(pthread_t, int, sched_param const*) { return 0; }
