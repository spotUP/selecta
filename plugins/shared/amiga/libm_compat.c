/* I1503A: libnix's libm has no long double functions; adplug's binio (adplug, bbmp_adlib) calls these three.
 * Double precision is enough for the IEEE float fields it decodes. Linked last into every Amiga LoadSeg module
 * (archive: only modules that call them pull it in). */
#include <math.h>

long double floorl(long double x) { return floor((double)x); }
long double frexpl(long double x, int* e) { return frexp((double)x, e); }
long double ldexpl(long double x, int e) { return ldexp((double)x, e); }
