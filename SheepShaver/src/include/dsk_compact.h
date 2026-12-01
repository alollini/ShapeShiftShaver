/*
 *  dsk_compact.h - write a compact copy of a Mac disk image
 *
 *  ShapeShiftShaver (C) 2026 alollini, GPL v2 (like SheepShaver).
 *
 *      ShapeShiftShaver --compact-disk IN.dsk [OUT.dsk]
 *
 *  Copies IN to OUT (default: "IN-compact.dsk" next to IN) with the free
 *  allocation blocks of every HFS / HFS+ volume set to zero. Mac OS only
 *  marks a deleted file's blocks as free: the old bytes stay, and a zip has
 *  to carry them. Zeros cost almost nothing in a zip.
 *
 *  Safety: IN is only read. Nothing moves: used blocks, directories, and
 *  everything outside the volumes are copied byte for byte. A second pass
 *  reads both files back and checks it before saying OK. A volume still in
 *  use (or not cleanly closed), a journal not empty, or anything not
 *  understood: refused, OUT removed, nothing else done.
 *  Volumes: plain HFS, HFS+, HFS+ inside an HFS wrapper (Mac OS 9 disks),
 *  bare or in an Apple partition map.
 */

#ifndef DSK_COMPACT_H
#define DSK_COMPACT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <string>
#include <vector>
#include <algorithm>

namespace dskc {

typedef uint64_t u64;
typedef uint32_t u32;

#ifdef _WIN32
static int seek(FILE *f, u64 o) { return _fseeki64(f, (long long)o, SEEK_SET); }
static u64 fsize(FILE *f) { _fseeki64(f, 0, SEEK_END); return (u64)_ftelli64(f); }
#else
static int seek(FILE *f, u64 o) { return fseeko(f, (off_t)o, SEEK_SET); }
static u64 fsize(FILE *f) { fseeko(f, 0, SEEK_END); return (u64)ftello(f); }
#endif

static bool read_at(FILE *f, u64 off, void *buf, size_t n)
{
	return seek(f, off) == 0 && fread(buf, 1, n, f) == n;
}

static u32 be16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static u32 be32(const uint8_t *p) { return ((u32)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static u64 be64(const uint8_t *p) { return ((u64)be32(p) << 32) | be32(p + 4); }
static u32 le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }
static u64 le64(const uint8_t *p) { return le32(p) | ((u64)le32(p + 4) << 32); }

struct range { u64 off, len; };		// bytes to write as zeros

struct volume {
	std::string kind;				// for the summary
	u64 free_bytes;
};

// Free allocation blocks of one volume -> zero ranges. Bitmap: one bit per
// block, most significant bit first, 1 = in use (HFS and HFS+ alike).
static void add_free(std::vector<range> &z, const std::vector<uint8_t> &bm, u64 nblocks,
					 u64 first_block_off, u32 bsize, volume &v)
{
	u64 b = 0;
	while (b < nblocks) {
		if (bm[b >> 3] & (0x80 >> (b & 7))) { b++; continue; }
		u64 e = b;
		while (e < nblocks && !(bm[e >> 3] & (0x80 >> (e & 7)))) e++;
		range r = { first_block_off + b * bsize, (e - b) * bsize };
		z.push_back(r);
		v.free_bytes += r.len;
		b = e;
	}
}

// HFS+ volume starting at byte vol (limit: end of its area). NULL = OK.
static const char *hfsplus(FILE *f, u64 vol, u64 limit, std::vector<range> &z, volume &v)
{
	uint8_t h[512];
	if (!read_at(f, vol + 1024, h, 512)) return "volume header unreadable";
	const u32 sig = be16(h);
	if (sig != 0x482b && sig != 0x4858) return "not an HFS+ volume";	// 'H+' / 'HX'
	const u32 attr = be32(h + 4);
	if (!(attr & 0x0100)) return "volume not cleanly closed (still open in an emulator? shut down the virtual Mac first)";
	if (attr & 0x0800) return "volume marked inconsistent (repair it first)";
	const u32 bsize = be32(h + 40);
	const u64 nblocks = be32(h + 44);
	if (bsize < 512 || (bsize & (bsize - 1)) || vol + nblocks * bsize > limit)
		return "volume size does not fit the image";
	if (attr & 0x2000) {						// journaled: journal must be empty
		uint8_t j[512];
		if (!read_at(f, vol + (u64)be32(h + 12) * bsize, j, 512)) return "journal unreadable";
		const u32 flags = be32(j);
		if (!(flags & 4)) {						// not "needs init"
			if (!(flags & 1)) return "journal on another device";
			if (!read_at(f, vol + be64(j + 36), j, 512)) return "journal unreadable";
			const bool big = be32(j + 4) == 0x12345678;
			if ((big ? be32(j) : le32(j)) != 0x4a4e4c78) return "journal damaged";
			if ((big ? be64(j + 8) : le64(j + 8)) != (big ? be64(j + 16) : le64(j + 16)))
				return "journal not empty (eject it properly from macOS first)";
		}
	}
	// Allocation file (the bitmap): its 8 extents must hold it all
	std::vector<uint8_t> bm((size_t)((nblocks + 7) / 8));
	size_t got = 0;
	for (int i = 0; i < 8 && got < bm.size(); i++) {
		const u64 start = be32(h + 128 + 8 * i), count = be32(h + 132 + 8 * i);
		if (!count) break;
		if (start + count > nblocks) return "allocation file outside the volume";
		const size_t n = (size_t)std::min<u64>(count * bsize, bm.size() - got);
		if (!read_at(f, vol + start * bsize, &bm[got], n)) return "allocation file unreadable";
		got += n;
	}
	if (got < bm.size()) return "allocation file too fragmented (more than 8 pieces)";
	v.kind = sig == 0x482b ? "HFS+" : "HFSX";
	add_free(z, bm, nblocks, vol, bsize, v);
	return NULL;
}

// HFS (or HFS wrapper around HFS+) / HFS+ volume at byte vol
static const char *one_volume(FILE *f, u64 vol, u64 limit, std::vector<range> &z, volume &v)
{
	uint8_t m[512];
	if (!read_at(f, vol + 1024, m, 512)) return "volume header unreadable";
	if (be16(m) != 0x4244)						// not 'BD': HFS+ or nothing
		return hfsplus(f, vol, limit, z, v);
	const u32 alblk = be32(m + 0x14), alst = be16(m + 0x1c);
	if (be16(m + 0x7c) == 0x482b) {				// HFS wrapper: the HFS+ inside it
		const u64 inner = vol + (u64)alst * 512 + (u64)be16(m + 0x7e) * alblk;
		const u64 inner_end = inner + (u64)be16(m + 0x80) * alblk;
		if (inner_end > limit) return "embedded volume does not fit the image";
		const char *err = hfsplus(f, inner, inner_end, z, v);
		if (!err) v.kind = "HFS+ (in HFS wrapper)";
		return err;
	}
	if (!(be16(m + 0x0a) & 0x0100))				// plain HFS
		return "volume not cleanly closed (still open in an emulator? shut down the virtual Mac first)";
	const u64 nblocks = be16(m + 0x12);
	if (alblk < 512 || (alblk % 512) || vol + (u64)alst * 512 + nblocks * alblk > limit)
		return "volume size does not fit the image";
	std::vector<uint8_t> bm((size_t)((nblocks + 7) / 8));
	if (!read_at(f, vol + (u64)be16(m + 0x0e) * 512, &bm[0], bm.size()))
		return "volume bitmap unreadable";
	v.kind = "HFS";
	add_free(z, bm, nblocks, vol + (u64)alst * 512, alblk, v);
	return NULL;
}

// Whole image: Apple partition map (each Apple_HFS partition) or one volume
static const char *find_volumes(FILE *f, u64 size, std::vector<range> &z, std::vector<volume> &vols)
{
	uint8_t b[512];
	if (!read_at(f, 0, b, 512)) return "image too small";
	uint8_t p[512];
	if (be16(b) == 0x4552 && read_at(f, 512, p, 512) && be16(p) == 0x504d) {	// 'ER', 'PM'
		if (be16(b + 2) != 512) return "partition map block size is not 512";
		const u32 n = be32(p + 4);					// map entries
		if (n == 0 || n > 256) return "partition map damaged";
		for (u32 i = 1; i <= n; i++) {
			if (!read_at(f, (u64)i * 512, p, 512) || be16(p) != 0x504d) return "partition map damaged";
			if (strncmp((const char *)p + 48, "Apple_HFS", 32) != 0) continue;
			const u64 start = (u64)be32(p + 8) * 512, len = (u64)be32(p + 12) * 512;
			if (start + len > size) return "partition outside the image";
			volume v; v.free_bytes = 0;
			const char *err = one_volume(f, start, start + len, z, v);
			if (err) return err;
			vols.push_back(v);
		}
		if (vols.empty()) return "no HFS partition in the partition map";
		return NULL;
	}
	volume v; v.free_bytes = 0;
	const char *err = one_volume(f, 0, size, z, v);
	if (err) return err;
	vols.push_back(v);
	return NULL;
}

static bool by_offset(const range &a, const range &b) { return a.off < b.off; }

// Zero the parts of chunk [pos, pos+n) that fall in ranges (sorted); zi
// follows the position from one chunk to the next
static void apply_zero(uint8_t *a, u64 pos, size_t n, const std::vector<range> &z, size_t &zi)
{
	while (zi < z.size() && z[zi].off + z[zi].len <= pos) zi++;
	for (size_t k = zi; k < z.size() && z[k].off < pos + n; k++) {
		const u64 s = std::max(z[k].off, pos), e = std::min(z[k].off + z[k].len, pos + n);
		memset(a + (size_t)(s - pos), 0, (size_t)(e - s));
	}
}

static const char *copy_zeroed(const char *in_path, const char *out_path, u64 size, const std::vector<range> &z)
{
	const size_t CH = 1 << 20;
	std::vector<uint8_t> a(CH);
	FILE *in = fopen(in_path, "rb"), *out = fopen(out_path, "wb");
	if (!in || !out) { if (in) fclose(in); if (out) fclose(out); return "cannot open files for copying"; }
	size_t zi = 0;
	for (u64 pos = 0; pos < size; pos += CH) {
		const size_t n = (size_t)std::min<u64>(CH, size - pos);
		if (fread(&a[0], 1, n, in) != n) { fclose(in); fclose(out); return "read error"; }
		apply_zero(&a[0], pos, n, z, zi);
		if (fwrite(&a[0], 1, n, out) != n) { fclose(in); fclose(out); return "write error (disk full?)"; }
	}
	fclose(in);
	return fclose(out) == 0 ? NULL : "write error (disk full?)";
}

// Independent check, from what is on disk: the copy's own volume structures
// must give the same free blocks, and the copy must equal the original with
// exactly those blocks zeroed (so no used block was touched)
static const char *check_copy(const char *in_path, const char *out_path, u64 size, const std::vector<range> &z)
{
	FILE *out = fopen(out_path, "rb");
	if (!out) return "cannot reopen the copy";
	std::vector<range> z2;
	std::vector<volume> v2;
	const char *err = fsize(out) != size ? "copy has a different size" : find_volumes(out, size, z2, v2);
	fclose(out);
	if (err) return err;
	std::sort(z2.begin(), z2.end(), by_offset);
	if (z2.size() != z.size()) return "check failed: free space differs in the copy";
	for (size_t k = 0; k < z.size(); k++)
		if (z2[k].off != z[k].off || z2[k].len != z[k].len) return "check failed: free space differs in the copy";

	const size_t CH = 1 << 20;
	std::vector<uint8_t> a(CH), c(CH);
	FILE *in = fopen(in_path, "rb");
	out = fopen(out_path, "rb");
	if (!in || !out) { if (in) fclose(in); if (out) fclose(out); return "cannot reopen files to check"; }
	size_t zi = 0;
	for (u64 pos = 0; pos < size && !err; pos += CH) {
		const size_t n = (size_t)std::min<u64>(CH, size - pos);
		if (fread(&a[0], 1, n, in) != n || fread(&c[0], 1, n, out) != n) { err = "check: read error"; break; }
		apply_zero(&a[0], pos, n, z2, zi);
		if (memcmp(&a[0], &c[0], n)) err = "check failed: the copy differs from the original";
	}
	fclose(in); fclose(out);
	return err;
}

static int run(int argc, char **argv)		// argv[0] = IN, argv[1] = OUT (optional)
{
	if (argc < 1 || argc > 2) {
		fprintf(stderr, "usage: ShapeShiftShaver --compact-disk IN.dsk [OUT.dsk]\n"
						"  writes a copy of IN with the free space of its Mac volumes zeroed\n"
						"  (zips much smaller); IN is never modified\n");
		return 2;
	}
	const std::string in_path = argv[0];
	std::string out_path;
	if (argc == 2) out_path = argv[1];
	else {											// "name.dsk" -> "name-compact.dsk"
		const size_t slash = in_path.find_last_of("/\\"), dot = in_path.find_last_of('.');
		if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
			out_path = in_path.substr(0, dot) + "-compact" + in_path.substr(dot);
		else
			out_path = in_path + "-compact";
	}
	FILE *f = fopen(in_path.c_str(), "rb");
	if (!f) { fprintf(stderr, "cannot open %s\n", in_path.c_str()); return 1; }
	FILE *o = fopen(out_path.c_str(), "rb");
	if (o) { fclose(o); fclose(f); fprintf(stderr, "%s already exists: nothing done\n", out_path.c_str()); return 1; }

	const u64 size = fsize(f);
	std::vector<range> z;
	std::vector<volume> vols;
	const char *err = find_volumes(f, size, z, vols);
	fclose(f);
	if (err) { fprintf(stderr, "%s: %s; nothing done\n", in_path.c_str(), err); return 1; }
	std::sort(z.begin(), z.end(), by_offset);

	printf("%s\n", in_path.c_str());
	u64 total = 0;
	for (size_t i = 0; i < vols.size(); i++) {
		printf("  volume %u: %s, free space %.1f MB\n", (unsigned)i + 1, vols[i].kind.c_str(), vols[i].free_bytes / 1048576.0);
		total += vols[i].free_bytes;
	}
	err = copy_zeroed(in_path.c_str(), out_path.c_str(), size, z);
	if (!err) err = check_copy(in_path.c_str(), out_path.c_str(), size, z);
	if (err) {
		remove(out_path.c_str());
		fprintf(stderr, "%s; copy removed, original untouched\n", err);
		return 1;
	}
	printf("  written and checked: %s\n  (%.1f MB of free space zeroed; original untouched)\n",
		   out_path.c_str(), total / 1048576.0);
	return 0;
}

} // namespace dskc

#endif /* DSK_COMPACT_H */
