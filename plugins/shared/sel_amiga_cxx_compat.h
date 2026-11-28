/* Amiga C++ compat (I1503A): force-included into every C++ source of an Amiga LoadSeg module (sel_add_seg).
 * bebbo's GCC 6.5 libstdc++ is built without _GLIBCXX_USE_C99_MATH_TR1 (no std::lrint & co), without gthreads
 * (no std::mutex / std::once_flag), against libnix which has no <fenv.h>, and predates the C++17 std::gcd and
 * std::clamp; libnix has lrint/lrintf/lround/rint/nearbyint but no exp2. The bbmp engines are written against a modern host toolchain; this header fills exactly those gaps
 * so the vendored sources stay untouched. Host builds never see it. */
#ifndef SEL_AMIGA_CXX_COMPAT_H
#define SEL_AMIGA_CXX_COMPAT_H
#if defined(__cplusplus) && defined(__amigaos__)

#include <cmath>
#include <cfenv>
#include <mutex>
#include <memory> /* engines that use std::unique_ptr via a host header's transitive include */

/* long double maths: libnix's math.h hides them on 68k (long double != double); amiga/libm_compat.c defines them */
extern "C" {
long double floorl(long double);
long double frexpl(long double, int*);
long double ldexpl(long double, int);
long double sinl(long double);
long double cosl(long double);
long double fabsl(long double);
long double exp2l(long double);
long double log2l(long double);
long double truncl(long double);
long double nearbyintl(long double);
}

namespace std {
#ifndef _GLIBCXX_USE_C99_MATH_TR1
using ::lrint;
using ::lrintf;
using ::lround;
using ::llrint;
using ::llround;
using ::nearbyint;
using ::rint;
using ::trunc;
using ::fmin;
using ::fmax;
using ::log1p;
using ::nearbyintl;
inline float trunc(float x) { return ::truncf(x); }
inline long lrint(float x) { return ::lrintf(x); }
inline long lround(float x) { return ::lround(static_cast<double>(x)); }
inline float rint(float x) { return static_cast<float>(::rint(static_cast<double>(x))); }
inline float nearbyint(float x) { return static_cast<float>(::nearbyint(static_cast<double>(x))); }
inline double exp2(double x) { return ::pow(2.0, x); }
inline float exp2(float x) { return static_cast<float>(::pow(2.0, static_cast<double>(x))); }
#endif

#if __GNUC__ < 7
template <class M, class N> constexpr auto gcd(M m, N n) -> decltype(m + n) {
  using T = decltype(m + n);
  T a = m < 0 ? -m : m, b = n < 0 ? -n : n;
  while (b) { T t = a % b; a = b; b = t; }
  return a;
}
template <class T> constexpr const T& clamp(const T& v, const T& lo, const T& hi) {
  return v < lo ? lo : (hi < v ? hi : v);
}
#endif

#ifndef _GLIBCXX_HAS_GTHREADS
/* Furnace shadows <mutex>/<thread> with amiga_thread/sel_nothreads.h (pulled in by the <mutex> include above); it then owns
 * std::mutex/std::thread and its thread never runs its function, which Furnace's log/export threads rely on. */
#ifndef SEL_NOTHREADS_H
/* shortcut: no-op locks; a module runs on the one player task and these guard one-time table setup.
 * Upgrade to SignalSemaphore-backed locks if a module ever runs code on a second task. */
class mutex {
public:
  constexpr mutex() noexcept {}
  mutex(const mutex&) = delete;
  mutex& operator=(const mutex&) = delete;
  void lock() {}
  bool try_lock() { return true; }
  void unlock() {}
};
#endif /* SEL_NOTHREADS_H */
#if __GNUC__ < 7 /* GCC 16's libstdc++ has a single-threaded once_flag/call_once without gthreads */
struct once_flag {
  bool done = false;
  constexpr once_flag() noexcept {}
  once_flag(const once_flag&) = delete;
  once_flag& operator=(const once_flag&) = delete;
};
template <class F, class... A> void call_once(once_flag& f, F&& fn, A&&... a) {
  if (!f.done) { f.done = true; fn(static_cast<A&&>(a)...); }
}
#endif
#ifndef SEL_NOTHREADS_H
/* shortcut: a "thread" runs its function to completion in the constructor (libresidfp's parallel table builds);
 * join is a no-op. Upgrade to CreateNewProc-backed threads if a module needs real concurrency. */
class thread {
public:
  thread() noexcept {}
  template <class F, class... A> explicit thread(F&& fn, A&&... a) { fn(static_cast<A&&>(a)...); }
  thread(const thread&) = delete;
  thread& operator=(const thread&) = delete;
  bool joinable() const noexcept { return false; }
  void join() {}
  void detach() {}
  static unsigned hardware_concurrency() noexcept { return 1; } /* psycle's Player then takes its single-thread path */
};
/* universalis/stdlib/thread.hpp aliases std::this_thread; nothing else runs, so waiting is a no-op */
namespace this_thread {
inline void yield() noexcept {}
template <class D> void sleep_for(const D&) {}
template <class T> void sleep_until(const T&) {}
} // namespace this_thread
#endif /* SEL_NOTHREADS_H */
#endif
} // namespace std

/* libnix has no <fenv.h>: the 68020 build uses soft float with a fixed round-to-nearest mode.
 * shortcut: fesetround is accepted and ignored, so code that switches to FE_TOWARDZERO still rounds to nearest. */
#ifndef FE_TONEAREST
#define FE_TONEAREST 0
#define FE_TOWARDZERO 1
#define FE_UPWARD 2
#define FE_DOWNWARD 3
namespace std {
inline int fegetround() { return FE_TONEAREST; }
inline int fesetround(int) { return 0; }
} // namespace std
#endif

#endif
#endif
