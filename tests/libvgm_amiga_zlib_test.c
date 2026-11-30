/* AMIGA-LIBVGM-ZLIB: the Amiga libvgm zlib shim (plugins/replayers/libvgm/amiga_zlib/zlib.h) on the host. A .vgz is built at
 * test time (miniz raw deflate + a gzip header carrying FEXTRA/FNAME/FCOMMENT/FHCRC) and inflated the way libvgm's
 * MemoryLoader does (inflateInit2(0x20|15), Z_SYNC_FLUSH); a zlib stream through the same auto-detect, a truncated header
 * and the gz* stubs are checked too. */
#include "zlib.h"
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

static int inflate_all(const unsigned char *src, size_t n, unsigned char *dst, size_t cap, size_t *out)
{
	z_stream zs;
	int ret;
	memset(&zs, 0, sizeof zs);
	zs.next_in = (z_const Bytef *)src;
	zs.avail_in = (unsigned)n;
	ret = inflateInit2(&zs, 0x20 | 15);
	if (ret != Z_OK)
		return ret;
	zs.next_out = dst;
	zs.avail_out = (unsigned)cap;
	ret = inflate(&zs, Z_SYNC_FLUSH);
	*out = cap - zs.avail_out;
	inflateEnd(&zs);
	return ret;
}

int main(void)
{
	unsigned char plain[4096], comp[8192], vgz[8192], out[8192];
	size_t i, n, got;
	z_stream ds;
	unsigned long zlen;
	static const unsigned char hdr[] = {0x1f, 0x8b, 8, 4 | 8 | 16 | 2, 0, 0, 0, 0, 0, 3, /* FEXTRA */ 3, 0, 'a', 'b', 'c',
		/* FNAME */ 't', '.', 'v', 'g', 'm', 0, /* FCOMMENT */ 'x', 0, /* FHCRC */ 0, 0};

	memcpy(plain, "Vgm ", 4);
	for (i = 4; i < sizeof plain; i++)
		plain[i] = (unsigned char)((i * 7) ^ (i >> 5));

	/* raw deflate body */
	memset(&ds, 0, sizeof ds);
	CHECK(mz_deflateInit2(&ds, 6, MZ_DEFLATED, -15, 9, 0) == Z_OK);
	ds.next_in = plain;
	ds.avail_in = sizeof plain;
	ds.next_out = comp;
	ds.avail_out = sizeof comp;
	CHECK(mz_deflate(&ds, Z_FINISH) == Z_STREAM_END);
	n = sizeof comp - ds.avail_out;
	mz_deflateEnd(&ds);

	memcpy(vgz, hdr, sizeof hdr);
	memcpy(vgz + sizeof hdr, comp, n);
	memset(vgz + sizeof hdr + n, 0, 8); /* CRC32 + ISIZE trailer; not checked by the shim */
	n += sizeof hdr + 8;

	CHECK(sel_gzip_header_len(vgz, n) == (long)sizeof hdr);
	CHECK(inflate_all(vgz, n, out, sizeof out, &got) == Z_STREAM_END);
	CHECK(got == sizeof plain && memcmp(out, plain, got) == 0);

	/* zlib-wrapped data through the same 0x20|15 auto-detect */
	zlen = sizeof comp;
	CHECK(mz_compress(comp, &zlen, plain, sizeof plain) == Z_OK);
	CHECK(inflate_all(comp, zlen, out, sizeof out, &got) == Z_STREAM_END);
	CHECK(got == sizeof plain && memcmp(out, plain, got) == 0);

	/* header cut inside FNAME fails cleanly */
	CHECK(inflate_all(vgz, 14, out, sizeof out, &got) == Z_DATA_ERROR);

	/* gz* stubs fail cleanly */
	CHECK(gzopen("t.vgz", "rb") == NULL);

	puts("libvgm_amiga_zlib_ok");
	return 0;
}
