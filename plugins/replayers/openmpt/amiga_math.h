/* Amiga (libnix, GCC 16 libstdc++) lacks the C++11 std::log2/round/trunc/lround that libopenmpt's mpt/base/math.hpp calls.
 * Force-included into the libopenmpt and bbmp engine sources on the Amiga (I1503A-C17). Plain C89 math only. */
#pragma once
#include <cmath>

namespace std {
#define SEL_AMIGA_MATH(T)                                                                             \
    inline T log2(T x) { return static_cast<T>(::log(static_cast<double>(x)) / 0.69314718055994530942); } \
    inline T trunc(T x) { return x < 0 ? static_cast<T>(::ceil(static_cast<double>(x))) : static_cast<T>(::floor(static_cast<double>(x))); } \
    inline T round(T x) { return x < 0 ? -static_cast<T>(::floor(-static_cast<double>(x) + 0.5)) : static_cast<T>(::floor(static_cast<double>(x) + 0.5)); }
SEL_AMIGA_MATH(float)
SEL_AMIGA_MATH(double)
SEL_AMIGA_MATH(long double)
#undef SEL_AMIGA_MATH
inline long lround(double x) { return static_cast<long>(round(x)); }
inline long lround(float x) { return static_cast<long>(round(x)); }
inline long lround(long double x) { return static_cast<long>(round(x)); }
} // namespace std
