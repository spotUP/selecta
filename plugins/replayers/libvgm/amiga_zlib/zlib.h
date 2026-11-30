/* zlib API for libvgm's utils on the Amiga build (AMIGA-LIBVGM-ZLIB, I1503A): the toolchain has no libz. Extends the shared
 * miniz shim (bbmp_ptk/ptk_zlib/zlib.h, also used by furnace) with the two things libvgm needs and miniz lacks:
 *  - inflateInit2 with windowBits 16+/32+ (gzip / auto-detect; MemoryLoader.c passes 0x20|15): the gzip header is skipped here
 *    and the deflate body goes to miniz as a raw stream (-15). The gzip CRC32/size trailer is not checked.
 *  - the gz* file API (FileLoader.c): stubs that fail cleanly, so a .vgz opened by path reports "cannot open" (shim.cpp only
 *    uses MemoryLoader, which handles .vgz through the inflate path above; plain .vgm via FileLoader is unaffected).
 * The mz_* symbols come from selecta_archive. Also compiled on the host by tests/libvgm_amiga_zlib_test.c. */
#ifndef SEL_LIBVGM_AMIGA_ZLIB_H
#define SEL_LIBVGM_AMIGA_ZLIB_H

#include "../../bbmp_ptk/ptk_zlib/zlib.h"
#include <stddef.h>

#ifndef z_const
#define z_const const
#endif

/* Length of the gzip member header at p (RFC 1952 section 2.3), or -1 when it is not a complete gzip header. */
static inline long sel_gzip_header_len(const unsigned char *p, size_t n)
{
	size_t pos = 10;
	unsigned flg;
	if (n < 10 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8)
		return -1;
	flg = p[3];
	if (flg & 0xe0)
		return -1; /* reserved bits set */
	if (flg & 4) { /* FEXTRA */
		size_t xlen;
		if (pos + 2 > n)
			return -1;
		xlen = (size_t)p[pos] | ((size_t)p[pos + 1] << 8);
		pos += 2 + xlen;
	}
	if (flg & 8) { /* FNAME */
		while (pos < n && p[pos] != 0)
			pos++;
		pos++;
	}
	if (flg & 16) { /* FCOMMENT */
		while (pos < n && p[pos] != 0)
			pos++;
		pos++;
	}
	if (flg & 2) /* FHCRC */
		pos += 2;
	return pos <= n ? (long)pos : -1;
}

/* shortcut: the whole gzip header must already sit in next_in at init time (true for MemoryLoader); a streaming caller that
 * feeds input after inflateInit2 would need header parsing inside inflate. */
static inline int sel_inflateInit2(mz_streamp strm, int windowBits)
{
	if (windowBits >= 16 && windowBits <= 47) {
		const int zlib_ok = windowBits >= 32; /* 16+: gzip only, 32+: gzip or zlib */
		const int bits = windowBits & 15;
		if (strm->avail_in >= 2 && strm->next_in[0] == 0x1f && strm->next_in[1] == 0x8b) {
			long hdr = sel_gzip_header_len(strm->next_in, strm->avail_in);
			if (hdr < 0)
				return Z_DATA_ERROR;
			strm->next_in += hdr;
			strm->avail_in -= (unsigned)hdr;
			strm->total_in = (mz_ulong)hdr;
			return mz_inflateInit2(strm, -bits);
		}
		if (zlib_ok)
			return mz_inflateInit2(strm, bits);
		return Z_DATA_ERROR;
	}
	return mz_inflateInit2(strm, windowBits);
}
#undef inflateInit2
#define inflateInit2 sel_inflateInit2

/* gz* file API: not backed (see above); every open fails, so the rest is never reached with a real handle. */
typedef struct sel_gzFile_s *gzFile;
static inline gzFile gzopen(const char *path, const char *mode) { (void)path; (void)mode; return NULL; }
static inline int gzread(gzFile f, void *buf, unsigned len) { (void)f; (void)buf; (void)len; return -1; }
static inline long gzseek(gzFile f, long off, int whence) { (void)f; (void)off; (void)whence; return -1; }
static inline long gztell(gzFile f) { (void)f; return -1; }
static inline int gzeof(gzFile f) { (void)f; return 1; }
static inline int gzclose(gzFile f) { (void)f; return Z_STREAM_ERROR; }

#endif
