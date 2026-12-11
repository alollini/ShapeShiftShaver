// bench_bmd: ShapeShift Probe's BlockMoveData test on the emulator's CPU core
// (no Mac OS, no screen, no noise), with Mac OS's own BlockMoveData (from the
// user's ROM) or a host memmove behind the same import, as ShapeShiftShaver's
// "nativeblockmove" does (0.1.46). The probe's compiled code is run as it is:
// bm_one and its driver loop (probe 1.3 as CI built it for v0.1.43; the words
// at the offsets used are checked). Nothing of the ROM or of the probe is in
// this file: both are read at run time.
//   python3 -I tools/kprobe/pef_code.py ShapeShiftProbe.bin /tmp/probe-code.bin
//   OUT/bench_bmd {rom|native} {jit|interp} /tmp/probe-code.bin "Mac OS ROM" [big]
// "big" instead times 2000 copies of 64 KB through the same glue (MB/s).
// Lab, 11 Dec 2026 (2.1 GHz VM, JIT): probe test 75.6 ms with Mac OS's
// routine, 63.3 with memmove (G4: 48.1); 64 KB copies 3.0 vs 40.8 GB/s.
#include "glue.inc"
#include <time.h>
static double now() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }

struct bmd_cpu : public test_cpu {
	bmd_cpu() { static const instr_info_t ii = { "bmove", (execute_pmf)&bmd_cpu::execute_bmove,
		PPC_I(MAX), D_form, 1, 0, CFLOW_JUMP }; init_decoder_entry(&ii); }
	void execute_bmove(uint32) {
		const uint32 s = gpr(3), d = gpr(4); const int32 n = (int32)gpr(5);
		if (n > 0) memmove(vm_do_get_real_address(d), vm_do_get_real_address(s), n);
		pc() = lr();
	}
};

// LZSS decoder of SheepShaver's rom_patches.cpp (Christian Bauer et al., GPL)
static void decode_lzss(const uint8 *src, uint8 *dest, int size)
{
	char dict[0x1000];
	int run_mask = 0, dict_idx = 0xfee;
	for (;;) {
		if (run_mask < 0x100) {
			if (--size < 0) break;
			run_mask = *src++ | 0xff00;
		}
		const bool bit = run_mask & 1;
		run_mask >>= 1;
		if (bit) {
			if (--size < 0) break;
			const int c = *src++;
			dict[dict_idx++] = c; *dest++ = c; dict_idx &= 0xfff;
		} else {
			if (--size < 0) break;
			int idx = *src++;
			if (--size < 0) break;
			int cnt = *src++;
			idx |= (cnt << 4) & 0xf00;
			cnt = (cnt & 0x0f) + 3;
			while (cnt--) {
				const char c = dict[idx++];
				dict[dict_idx++] = c; *dest++ = c;
				idx &= 0xfff; dict_idx &= 0xfff;
			}
		}
	}
}

// The 4 MB toolbox image at Mac address "at": a plain image, or the "Mac OS
// ROM" file of Mac OS 9 (CHRP-BOOT script + LZSS)
static void load_rom(const char *path, uint32 at)
{
	FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(2); }
	fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET);
	uint8 *d = (uint8 *)calloc(n + 1, 1), *img = (uint8 *)calloc(0x400000, 1);
	if (fread(d, 1, n, f) != (size_t)n) { fprintf(stderr, "short %s\n", path); exit(2); }
	fclose(f);
	uint32 off, size;
	if (n == 0x400000)
		memcpy(img, d, n);
	else if (!strncmp((char *)d, "<CHRP-BOOT>", 11) && strstr((char *)d, "constant lzss-offset")
			 && sscanf(strstr((char *)d, "constant lzss-offset") - 7, "%06x", &off) == 1
			 && strstr((char *)d, "constant lzss-size")
			 && sscanf(strstr((char *)d, "constant lzss-size") - 7, "%06x", &size) == 1 && off + size <= (uint32)n)
		decode_lzss(d + off, img, size);
	else { fprintf(stderr, "%s: not a 4 MB image nor an LZSS Mac OS ROM file\n", path); exit(2); }
	for (uint32 i = 0; i < 0x400000; i++) vm_write_memory_1(at + i, img[i]);
	free(d); free(img);
}

static void load(const char *path, uint32 at, uint32 off, uint32 len)
{
	FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(2); }
	fseek(f, off, SEEK_SET);
	uint8 *buf = (uint8 *)malloc(len); if (fread(buf, 1, len, f) != len) { fprintf(stderr, "short %s\n", path); exit(2); }
	fclose(f);
	for (uint32 i = 0; i < len; i++) vm_write_memory_1(at + i, buf[i]);
	free(buf);
}

int main(int argc, char **argv)
{
	// bench_bmd {rom|native} {interp|jit} PROBE_CODE_SECTION ROM_IMAGE
	if (argc < 5) { fprintf(stderr, "usage\n"); return 1; }
	const bool native = !strcmp(argv[1], "native"), jit = !strcmp(argv[2], "jit");
	const uint32 PC = 0x30000000, D = 0x31000000, ROM = 0x40000000;
	map_fixed(CODE_BASE, 0x10000);
	map_fixed(PC, 0xE0000); map_fixed(D, 0x20000); map_fixed(ROM, 0x400000);
	bmd_cpu *cpu = new bmd_cpu;
	if (jit) cpu->enable_jit();
	load(argv[3], PC, 0, 892928);
	load_rom(argv[4], ROM);
	// probe 1.3 as built for v0.1.43: bm_one at 0x840, its driver loop at 0x12e8,
	// the loop's exit at 0x1404, the BlockMoveData import glue at 0xd9e28;
	// ROM 1.6: BlockMoveData at 0x129f54
	if (vm_read_memory_4(PC + 0x840) != 0x7d800026 || vm_read_memory_4(PC + 0x12e8) != 0x3ae00000
		|| vm_read_memory_4(PC + 0xd9e28) != 0x81820108 || vm_read_memory_4(ROM + 0x129f54) != 0x4c842242) {
		fprintf(stderr, "this probe build or ROM differs from the ones measured (offsets to find again)\n");
		return 2;
	}
	vm_write_memory_4(PC + 0x1404, POWERPC_EMUL_OP);		// end of the length loop: back to us
	const uint32 ref = D, buf = D + 0x1000, calls = D + 0x2000, errs = D + 0x2004, extra = D + 0x2100;
	const uint32 TOC = D + 0x3000, TV = D + 0x4000, STUB = D + 0x5000;
	static const uint16 ex[] = {48, 63, 64, 65, 96, 127, 128, 129, 200, 255, 256, 257, 511, 512, 513, 1000};
	for (int i = 0; i < 16; i++) vm_write_memory_2(extra + 2 * i, ex[i]);
	vm_write_memory_4(TOC + 304, ref); vm_write_memory_4(TOC + 308, buf);
	vm_write_memory_4(TOC + 312, calls); vm_write_memory_4(TOC + 316, errs);
	vm_write_memory_4(TOC + 264, TV);
	vm_write_memory_4(STUB, 0x04000000);					// bmove: host memmove, return to LR
	vm_write_memory_4(TV, native ? STUB : ROM + 0x129f54); vm_write_memory_4(TV + 4, TOC);
	if (argc > 5) {		// big: BlockMoveData(src, dst, 64 KB) x 2000 through the same glue
		const uint32 S = D + 0x40000, T = D + 0x60000, DRV = D + 0x6000;
		map_fixed(S, 0x40000);
		for (uint32 a = 0; a < 0x10000; a += 4) vm_write_memory_4(S + a, a * 2654435761u);
		const uint32 drv[] = { 0x3E800000, 0x629407D0, 0x7EA3AB78, 0x7EC4B378, 0x3CA00001,
			0x81820108, 0x90410014, 0x800C0000, 0x804C0004, 0x7C0903A6, 0x4E800421, 0x80410014,
			0x3694FFFF, 0x4082FFD4, POWERPC_EMUL_OP };
		for (unsigned i = 0; i < sizeof(drv) / 4; i++) vm_write_memory_4(DRV + 4 * i, drv[i]);
		double bb = 1e9;
		for (int k = 0; k < 5; k++) {
			cpu->g(21) = S; cpu->g(22) = T; cpu->g(2) = TOC; cpu->g(1) = D + 0x10000;
			const double t = now(); cpu->execute(DRV);
			const double d = (now() - t) * 1000;
			if (d < bb) bb = d;
		}
		const bool same = vm_read_memory_4(T + 0xfffc) == vm_read_memory_4(S + 0xfffc);
		printf("big %-6s %-6s 2000 x 64 KB in %.1f ms = %.0f MB/s%s\n", argv[1], argv[2], bb,
			   2000 * 65536 / (bb * 1000), same ? "" : "  WRONG");
		return 0;
	}
	double best = 1e9;
	for (int k = 0; k < 5; k++) {
		vm_write_memory_4(calls, 0); vm_write_memory_4(errs, 0);
		cpu->g(19) = 0; cpu->g(16) = extra - 82; cpu->g(2) = TOC; cpu->g(1) = D + 0x10000;
		const double t = now(); cpu->execute(PC + 0x12e8);
		const double d = (now() - t) * 1000;
		if (d < best) best = d;
	}
	printf("bmd %-6s %-6s %8.2f ms (best of 5; G4 48.07), calls %u, errors %u\n", argv[1], argv[2], best,
		   vm_read_memory_4(calls), vm_read_memory_4(errs));
	return vm_read_memory_4(errs) != 0;
}
