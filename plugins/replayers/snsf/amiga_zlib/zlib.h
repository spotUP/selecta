/* zlib API over the vendored miniz for the Amiga build (I1503A): the Amiga toolchain has no libz. psflib.c needs uncompress and
 * crc32; miniz.h maps the first (zlib-compatible names), crc32 is mapped here. The mz_* symbols come from selecta_archive.
 * Same approach as bbmp_ptk/ptk_zlib/zlib.h. */
#ifdef MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#undef MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#endif
#include "miniz.h"
#define crc32 mz_crc32
