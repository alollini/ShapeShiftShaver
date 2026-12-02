#!/usr/bin/env python3
# fpsingle_check.py - exact referee for test_fpsingle (stdin): every case is
# recomputed with fractions, rounded ONCE to single (as the G4 does, whatever
# the double operands), and the result and FPSCR are checked: XX, OX, UX
# (tiny before rounding), FR, FI, FPRF, FX. Exit 1 on any mismatch.
import sys, struct
from fractions import Fraction as F

FLT_MAX = F((1 << 24) - 1) * F(2) ** 104
FLT_MIN = F(2) ** -126

def num(h):
    return F(struct.unpack('>d', bytes.fromhex(h))[0]), int(h[0], 16) >= 8

def round_single(x, rn):
    """x != 0 -> (magnitude or None for inf, sign, inexact, up, ox, ux)"""
    s = -1 if x < 0 else 1
    a = abs(x)
    E = a.numerator.bit_length() - a.denominator.bit_length()
    if F(2) ** E > a: E -= 1
    q = F(2) ** (E - 23) if E >= -126 else F(2) ** -149
    n = a / q
    i = n.numerator // n.denominator
    rem = n - i
    if rem == 0 or rn == 1: r = i
    elif rn == 0: r = i + 1 if rem > F(1, 2) or (rem == F(1, 2) and i % 2) else i
    elif rn == 2: r = i + 1 if s > 0 else i
    else: r = i + 1 if s < 0 else i
    v = r * q
    up = v > a
    if v > FLT_MAX:								# overflow (unbounded rounding above FLT_MAX)
        if rn == 0 or (rn == 2 and s > 0) or (rn == 3 and s < 0):
            return None, s, True, up, True, False	# inf: FR = significand rounded up
        return FLT_MAX, s, True, False, True, False
    return v, s, v != a, up, False, a < FLT_MIN and v != a

def to_bits(v, s):
    if v is None: x = float('inf')
    else: x = float(v)							# exact: v is a single value
    return struct.unpack('>Q', struct.pack('>d', -x if s < 0 else x))[0]

def expect(op, rn, A, B, C):
    (a, sa), (b, sb), (c, sc) = A, B, C
    if op in ('fadds', 'fsubs'):
        if op == 'fsubs': b, sb = -b, not sb
        x = a + b
        zs = (sa if (a == 0 and b == 0 and sa == sb) else rn == 3)
    elif op == 'fmuls':
        x = a * c; zs = sa != sc
    elif op == 'fdivs':
        x = a / b; zs = sa != sb
    else:
        if op in ('fmsubs', 'fnmsubs'): b, sb = -b, not sb
        p, sp = a * c, sa != sc
        x = p + b
        zs = (sp if (p == 0 and b == 0 and sp == sb) else rn == 3)
    if x == 0:
        v, s, inexact, up, ox, ux = F(0), -1 if zs else 1, False, False, False, False
    else:
        v, s, inexact, up, ox, ux = round_single(x, rn)
    if op.startswith('fnm'): s = -s
    res = to_bits(v, s)
    if v is None: fprf = 0x9000 if s < 0 else 0x5000
    elif v == 0: fprf = 0x12000 if s < 0 else 0x2000
    elif v < FLT_MIN: fprf = 0x18000 if s < 0 else 0x14000
    else: fprf = 0x8000 if s < 0 else 0x4000
    return res, ox, ux, inexact, up, fprf

def main():
    bad = n = 0
    for line in sys.stdin:
        f = line.split()
        if len(f) != 8 or not f[0].startswith('f'): continue
        op, rn, xx0 = f[0], int(f[1]), int(f[2], 16)
        res, ox, ux, inexact, up, fprf = expect(op, rn, num(f[3]), num(f[4]), num(f[5]))
        new = (0x10000000 if ox else 0) | (0x08000000 if ux else 0) | (0x02000000 if inexact else 0)
        fs = xx0 | new | (0x80000000 if new & ~xx0 else 0)
        fs |= (0x40000 if up else 0) | (0x20000 if inexact else 0) | fprf | rn
        got_r, got_fs = int(f[6], 16), int(f[7], 16)
        n += 1
        if got_r != res or got_fs != fs:
            bad += 1
            if bad <= 20:
                print('MISMATCH %s rn=%d a=%s b=%s c=%s\n   result %016x expected %016x   fpscr %08x expected %08x'
                      % (op, rn, f[3], f[4], f[5], got_r, res, got_fs, fs))
    print('single-precision ops vs exact fractions: %d cases, %s' % (n, '%d MISMATCHES' % bad if bad else 'all exact'))
    sys.exit(1 if bad or not n else 0)

main()
