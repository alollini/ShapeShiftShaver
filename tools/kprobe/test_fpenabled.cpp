// test_fpenabled.cpp - frsp and fres with the FPU's exceptions enabled (VE OE
// UE ZE XE on; Mac OS programs run with MSR[FE0,FE1] = 0, so nothing traps),
// one operation at a time as a real G4 did them: reads lines
//   <frsp|fres> <rounding mode 0-3> <value, 16 hex> [<result> <FPSCR after>]
// runs "mtfsf 255 ; op f1,f1 ; mffs" on the CPU core and checks our result
// and FPSCR against the line's (target = source register, as in the G4's run:
// an enabled invalid operation or zero divide leaves the value there). Lines
// without a result are printed with ours. g4_fpenabled.txt holds the G4's 80 lines (Power
// Mac G4 MDD, 7455, Mac OS 9.2.2 started natively, 16 Dec 2026, measured by
// GaiaVoyage's probe 0.21 at our request).
// Usage: test_fpenabled < g4_fpenabled.txt     (exit status 1 if any differs)
#include "glue.inc"

int main(void)
{
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *c = new test_cpu;
	extern void ppc_fp_forget_last_op(void);
	char op[16]; int mode; unsigned long long v, wr; unsigned wf;
	char line[200];
	int k = 0, bad = 0;
	while (fgets(line, sizeof(line), stdin)) {
		const int got = sscanf(line, "%15s %d %llx %llx %x", op, &mode, &v, &wr, &wf);
		if (got < 3 || mode < 0 || mode > 3)
			continue;
		const bool frsp = !strcmp(op, "frsp");
		if (!frsp && strcmp(op, "fres"))
			continue;
		const uint32 base = CODE_BASE + (k++ & 63) * 0x40;
		const uint32 code[] = {
			(63u << 26) | (255u << 17) | (0u << 11) | (711u << 1),			// mtfsf 255,f0
			frsp ? (63u << 26) | (1u << 21) | (1u << 11) | (12u << 1)		// frsp f1,f1
				 : (59u << 26) | (1u << 21) | (1u << 11) | (24u << 1),		// fres f1,f1
			(63u << 26) | (31u << 21) | (583u << 1),						// mffs f31
			POWERPC_EMUL_OP };
		for (int i = 0; i < 4; i++)
			vm_write_memory_4(base + 4 * i, code[i]);
		c->f(0) = UVAL64(0xfff8000000000000) | (uint32)mode | 0xf8;
		c->f(1) = v; c->f(31) = 0;
		c->fs() = 0;
		ppc_fp_forget_last_op();
		c->invalidate_cache_range(base, base + 16);
		c->execute(base);
		const unsigned long long r = c->f(1); const unsigned f = (unsigned)(c->f(31) & 0xffffffff);
		if (got < 5)
			printf("%s %d %016llx %016llx %08x\n", op, mode, v, r, f);
		else if (r != wr || f != wf) {
			printf("%s mode %d of %016llx: %016llx %08x, the G4: %016llx %08x\n", op, mode, v, r, f, wr, wf);
			bad++;
		}
	}
	printf("frsp and fres with the exceptions enabled: %d operations, %s\n", k, bad ? "DIFFERENT from the G4" : "all as on the G4");
	return bad ? 1 : 0;
}
