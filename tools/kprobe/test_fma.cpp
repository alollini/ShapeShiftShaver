// test_fma: the fused multiply-add of mathlib.cpp (0.1.53) against the C
// library's fma()/fmaf() (exact by definition): result bits and the IEEE
// flags, in the four rounding modes, on millions of operands: random bits,
// plain values of every exponent distance, cancellations, exact ties and
// near-ties, subnormal operands, results near the ends of the double range.
// Then speed: ns per call for each way. Exit 0 when nothing differs.
//   test_fma [cases per kind, default 400000]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <fenv.h>
#include <time.h>

#if !(defined(__x86_64__) && defined(__GNUC__) && defined(__SIZEOF_INT128__))
// Other processors (arm64: fmadd is one instruction) keep the C library's fma
int main() { printf("test_fma: x86-64 only, nothing to compare here\n"); return 0; }
#else
typedef uint64_t u64;
extern int mathlib_fma_way;
extern int mathlib_fma_choose(void);
extern double mathlib_fma_fma3(double, double, double);
extern float mathlib_fmaf_fma3(float, float, float);
extern double mathlib_fma_int(double, double, double);
extern float mathlib_fmaf_rn_int(float, float, float);

static u64 rs = 88172645463325252ULL;
static inline u64 rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static inline double dbl(u64 u) { double d; memcpy(&d, &u, 8); return d; }
static inline u64 bits(double d) { u64 u; memcpy(&u, &d, 8); return u; }
static inline u64 bitsf(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

// a double with a random 53-bit significand, exponent e (unbiased), random sign
static double plain(int e)
{
	return dbl(((rnd() & 1) << 63) | ((u64)(e + 1023) << 52) | (rnd() & 0x000fffffffffffffULL));
}

static const int modes[4] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
static const char *mode_name[4] = { "nearest", "toward 0", "upward", "downward" };
static const int FL = FE_INEXACT | FE_OVERFLOW | FE_UNDERFLOW | FE_INVALID | FE_DIVBYZERO;
static long bad = 0, done = 0;

typedef double (*fma_fn)(double, double, double);
static void check(fma_fn f, const char *way, int m, double x, double y, double z)
{
	double volatile vx = x, vy = y, vz = z;
	feclearexcept(FE_ALL_EXCEPT);
	const double want = fma(vx, vy, vz);
	const int fw = fetestexcept(FL);
	feclearexcept(FE_ALL_EXCEPT);
	const double got = f(vx, vy, vz);
	const int fg = fetestexcept(FL);
	done++;
	const bool same = bits(want) == bits(got) || (want != want && got != got);
	if (!same || fw != fg) {
		if (bad++ < 20)
			printf("DIFF %s %s: fma(%a, %a, %a) = %a flags %02x, got %a flags %02x\n",
				   way, mode_name[m], x, y, z, want, fw, got, fg);
	}
}

static void kinds(fma_fn f, const char *way, int m, long n)
{
	for (long i = 0; i < n; i++) {
		// 1. any bits (NaN, infinities, subnormals, zeros)
		check(f, way, m, dbl(rnd()), dbl(rnd()), dbl(rnd()));
		// 2. plain values, the addend 0..130 places above or below the product
		const int ex = (int)(rnd() % 121) - 60, ey = (int)(rnd() % 121) - 60;
		const double x = plain(ex), y = plain(ey);
		const int dz = (int)(rnd() % 261) - 130;
		check(f, way, m, x, y, plain(ex + ey + dz));
		// 3. cancellation: z = -(x*y) rounded, and its neighbours
		double p = x * y;
		check(f, way, m, x, y, -p);
		check(f, way, m, x, y, -nextafter(p, 0));
		check(f, way, m, x, y, -nextafter(p, 2 * p));
		// 4. ties and near-ties: z plus exactly half its last place, a bit
		//    more, a bit less (x*y = 2^k * (1 +- 2^-52))
		const int ez = (int)(rnd() % 1601) - 800;
		const double zz = plain(ez);
		const double half = ldexp(1.0, ez - 53);
		const double sgn = (rnd() & 1) ? 1.0 : -1.0;
		check(f, way, m, half, sgn, zz);
		check(f, way, m, half, sgn * (1 + 0x1p-52), zz);
		check(f, way, m, half, sgn * (1 - 0x1p-53), zz);
		check(f, way, m, half * 3, sgn, zz);			// 1.5 places
		// 5. subnormal operands with plain products
		const double sub = dbl(rnd() & 0x800fffffffffffffULL);
		check(f, way, m, sub, plain((int)(rnd() % 200) + 800), plain((int)(rnd() % 400) - 200));
		// 6. results near the ends of the range (and on both sides of the limits)
		const int et = (rnd() & 1) ? 990 + (int)(rnd() % 40) - 25 : -950 - (int)(rnd() % 140);
		check(f, way, m, plain(et / 2), plain(et - et / 2), plain(et + (int)(rnd() % 5) - 2));
		check(f, way, m, plain(et / 2), plain(et - et / 2), plain(et - 60));
		// 7. exact products (small integers): exact zero sums (their sign
		//    depends on the rounding mode) and exact short sums
		const double ix = ldexp((double)(rnd() % 1048575 + 1) * ((rnd() & 1) ? 1 : -1), (int)(rnd() % 81) - 40);
		const double iy = ldexp((double)(rnd() % 1048575 + 1), (int)(rnd() % 81) - 40);
		check(f, way, m, ix, iy, -(ix * iy));
		check(f, way, m, ix, iy, ldexp((double)(rnd() % 4194303 + 1) * ((rnd() & 1) ? 1 : -1), ilogb(ix * iy) - (int)(rnd() % 30)));
		// 8. (0.1.64: rounded by mathlib itself, no C library) results in
		//    the subnormal range and at its top (2^-1023..2^-1022), and past
		//    the largest double
		const int eu = -1022 - (int)(rnd() % 64);
		const double zu = dbl(((rnd() & 1) << 63) | ((rnd() & 0x000fffffffffffffULL) >> (rnd() % 40)));
		check(f, way, m, plain(eu / 2), plain(eu - eu / 2), zu);
		check(f, way, m, plain(-511), plain(-512) * (1 + 0x1p-52 * (double)(rnd() % 8)), (rnd() & 1) ? -0x1p-1074 : 0x1p-1074);
		const int eo = 1016 + (int)(rnd() % 12);
		check(f, way, m, plain(eo / 2), plain(eo - eo / 2), plain(eo - 8 + (int)(rnd() % 8)));
	}
}

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static double speed(fma_fn f)
{
	double x = 1.0000001, y = 0.9999999, acc = 0.5;
	const long N = 4000000;
	const double t = now();
	for (long i = 0; i < N; i++)
		acc = f(x, y, acc) * 0.5;					// a dependent chain, as in a loop
	const double dt = now() - t;
	if (acc == 12345.0) printf(" ");
	return dt / N * 1e9;
}
static double libm_fma(double x, double y, double z) { return fma(x, y, z); }

int main(int argc, char **argv)
{
	const long n = argc > 1 ? atol(argv[1]) : 400000;
	mathlib_fma_choose();
	const bool fma3 = mathlib_fma_way == 1;
	printf("host: %s\n", fma3 ? "FMA3" : "no FMA3 (integer way by default)");
	for (int m = 0; m < 4; m++) {
		fesetround(modes[m]);
		kinds(mathlib_fma_int, "int", m, n);
		if (fma3)
			kinds(mathlib_fma_fma3, "fma3", m, n / 4);
	}
	fesetround(FE_TONEAREST);
	// single, round to nearest (AltiVec)
	long badf = 0, donef = 0;
	for (long i = 0; i < n * 8; i++) {
		float x, y, z;
		if (i & 1) {
			uint32_t a = (uint32_t)rnd(), b = (uint32_t)rnd(), c = (uint32_t)rnd();
			memcpy(&x, &a, 4); memcpy(&y, &b, 4); memcpy(&z, &c, 4);
		} else {
			x = (float)plain((int)(rnd() % 61) - 30);
			y = (float)plain((int)(rnd() % 61) - 30);
			const int k = (int)(rnd() % 3);
			z = k == 0 ? -(x * y) : k == 1 ? (float)plain((int)(rnd() % 121) - 60)
				: (float)(-(double)x * y + ldexp((rnd() & 1) ? 1.0 : -1.0, ilogb((double)x * y) - 24));
		}
		if (i % 4 == 2) {
			// double-rounding trap: x*y = half a place of z, minus 2^-46 of
			// it (rounded once: down; rounded through double: a tie)
			z = (float)ldexp((double)((rnd() % 0x800000) | 0x800001) * ((rnd() & 1) ? 1 : -1), (int)(rnd() % 120) - 60 - 23);
			x = 1 + 0x1p-23f;
			y = (float)(ldexp(1.0, ilogb(z) - 24) * (1 - 0x1p-23) * ((rnd() & 1) ? 1 : -1));
		}
		float volatile vx = x, vy = y, vz = z;
		const float want = fmaf(vx, vy, vz);
		const float got = mathlib_fmaf_rn_int(vx, vy, vz);
		donef++;
		if (bitsf(want) != bitsf(got) && !(want != want && got != got)) {
			if (badf++ < 10)
				printf("DIFF fmaf %a %a %a = %a, got %a\n", x, y, z, want, got);
		}
		if (fma3 && bitsf(mathlib_fmaf_fma3(vx, vy, vz)) != bitsf(want) && want == want)
			badf++;
	}
	printf("double: %ld cases x 4 rounding modes compared, %ld differ\n", done, bad);
	printf("single (round to nearest): %ld cases, %ld differ\n", donef, badf);
	printf("speed, ns per fused multiply-add (dependent chain): C library %.1f, integers %.1f",
		   speed(libm_fma), speed(mathlib_fma_int));
	if (fma3) printf(", FMA3 %.1f", speed(mathlib_fma_fma3));
	printf("\n");
	return bad || badf ? 1 : 0;
}
#endif
