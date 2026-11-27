/* Amiga (libnix, GCC 6.5 libstdc++ without _GLIBCXX_USE_C99_MATH_TR1) lacks the C++11 std::log2/round/trunc/lround that
 * libopenmpt's mpt/base/math.hpp and the bbmp engines call. Force-included into those sources on the Amiga (I1503A-C17).
 * sel_amiga_cxx_compat.h owns std::trunc(float/double) and std::lround(float/double); this adds only what it lacks. */
#pragma once
#include <cmath>
#include "../../shared/sel_amiga_cxx_compat.h"

#ifndef _GLIBCXX_USE_C99_MATH_TR1
namespace std {
#define SEL_AMIGA_MATH(T)                                                                             \
    inline T log2(T x) { return static_cast<T>(::log(static_cast<double>(x)) / 0.69314718055994530942); } \
    inline T round(T x) { return x < 0 ? -static_cast<T>(::floor(-static_cast<double>(x) + 0.5)) : static_cast<T>(::floor(static_cast<double>(x) + 0.5)); }
SEL_AMIGA_MATH(float)
SEL_AMIGA_MATH(double)
SEL_AMIGA_MATH(long double)
#undef SEL_AMIGA_MATH
inline long double trunc(long double x) { return x < 0 ? ::ceil(static_cast<double>(x)) : ::floor(static_cast<double>(x)); }
inline long lround(long double x) { return static_cast<long>(round(x)); }
} // namespace std
#endif
