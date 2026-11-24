/* I1503A: libnix's libm has no long double functions (math.h declares them only when long double == double; on 68k it is
 * the 96-bit extended type). adplug's binio (adplug, bbmp_adlib) calls the first three, berotracker and smufi the rest.
 * shortcut: double precision behind a long double signature; upgrade if a module needs the extra 11 mantissa bits. Linked last into every Amiga LoadSeg module
 * (archive: only modules that call them pull it in). */
#include <math.h>

long double floorl(long double x) { return floor((double)x); }
long double frexpl(long double x, int* e) { return frexp((double)x, e); }
long double ldexpl(long double x, int e) { return ldexp((double)x, e); }
long double sinl(long double x) { return sin((double)x); }
long double cosl(long double x) { return cos((double)x); }
long double fabsl(long double x) { return fabs((double)x); }
long double exp2l(long double x) { return pow(2.0, (double)x); } /* libnix has no exp2 */
long double log2l(long double x) { return log((double)x) / _M_LN2; }
long double truncl(long double x) { return trunc((double)x); }
long double nearbyintl(long double x) { return nearbyint((double)x); }
