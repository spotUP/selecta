/* I1503A: force-included into every C++ source of an Amiga LoadSeg module (cmake/selecta_plugin.cmake sel_add_seg).
 * m68k GCC 6.5's libstdc++ on libnix leaves out the C++11 <cmath> wrappers (no _GLIBCXX_USE_C99_MATH_TR1) and
 * predates the C++17 std::clamp and std::gcd. libnix has lrint/lrintf/lround/rint/nearbyint but no exp2. */
#pragma once
#if defined(__GNUC__) && __GNUC__ < 7
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <type_traits>

namespace std {
using ::lrint;
using ::lrintf;
using ::lround;
using ::nearbyint;
using ::rint;
inline long lrint(float x) { return ::lrintf(x); }
inline long lround(float x) { return ::lround(static_cast<double>(x)); }
inline float rint(float x) { return static_cast<float>(::rint(static_cast<double>(x))); }
inline float nearbyint(float x) { return static_cast<float>(::nearbyint(static_cast<double>(x))); }
inline double exp2(double x) { return ::pow(2.0, x); }
inline float exp2(float x) { return static_cast<float>(::pow(2.0, static_cast<double>(x))); }
template <class T> constexpr const T& clamp(const T& v, const T& lo, const T& hi) { return v < lo ? lo : (hi < v ? hi : v); }
template <class M, class N> constexpr typename common_type<M, N>::type gcd(M m, N n) {
    typename common_type<M, N>::type a = m < 0 ? -m : m, b = n < 0 ? -n : n;
    while (b != 0) {
        typename common_type<M, N>::type t = a % b;
        a = b;
        b = t;
    }
    return a;
}
} // namespace std
#endif
