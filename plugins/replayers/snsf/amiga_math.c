/* I1503A: m68k-amigaos gcc 6.5 libnix lacks tanl; nall's biquad (tan of a long double Math::Pi product) needs it.
   shortcut: double precision only, enough for a filter coefficient; drop if libnix gains tanl. */
#include <math.h>
long double tanl(long double x) { return tan((double)x); }
