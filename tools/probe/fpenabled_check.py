#!/usr/bin/env python3
"""fpenabled_check.py - the probe 1.4 group "fpu-enabled" against the PowerPC
books (Book I 4.4), exact fractions, before the G4 has run it.

Usage: fpenabled_check.py RESULTS.txt [cases.json]
Checks the cases where an ENABLED exception decides the result:
  VE + invalid, ZE + zero divide: target unchanged, FR FI cleared, FPRF kept;
  OE + overflow, UE + tiny (exact or not): the exact result with its exponent
  moved by 1536 (double) or 192 (single), rounded once; OX/UX, XX, FR, FI,
  FPRF (+-normal), FX, VX, FEX, CR1.
Other cases (no enabled exception) are left to the G4 comparison. Prints
counts per class and the first differences; exit 1 on any difference.
"""
import sys, os, json
from fractions import Fraction as Fr

HERE = os.path.dirname(os.path.abspath(__file__))
FX, FEX, VX, OX, UX, ZX, XX = 1 << 31, 1 << 30, 1 << 29, 1 << 28, 1 << 27, 1 << 26, 1 << 25
VXSNAN, VXISI, VXIDI, VXZDZ, VXIMZ, VXVC = 1 << 24, 1 << 23, 1 << 22, 1 << 21, 1 << 20, 1 << 19
FR, FI, FPRF = 1 << 18, 1 << 17, 0x1f000
VXSQRT, VXCVI = 1 << 9, 1 << 8
VE, OE, UE, ZE, XE = 0x80, 0x40, 0x20, 0x10, 0x08
VXALL = 0x01f80700
FG, FL = 0x4000, 0x8000

ARITH = {  # op name: (operation, uses, single)
    'fadd': ('add', 'ab', 0), 'fsub': ('sub', 'ab', 0), 'fmul': ('mul', 'ac', 0), 'fdiv': ('div', 'ab', 0),
    'fmadd': ('fma', 'abc', 0), 'fmsub': ('fms', 'abc', 0), 'fnmadd': ('nfma', 'abc', 0), 'fnmsub': ('nfms', 'abc', 0),
    'fadds': ('add', 'ab', 1), 'fsubs': ('sub', 'ab', 1), 'fmuls': ('mul', 'ac', 1), 'fdivs': ('div', 'ab', 1),
    'fmadds': ('fma', 'abc', 1), 'fmsubs': ('fms', 'abc', 1), 'fnmadds': ('nfma', 'abc', 1), 'fnmsubs': ('nfms', 'abc', 1),
    'fres': ('res', 'b', 1), 'frsqrte': ('rsqrte', 'b', 0), 'frsp': ('rsp', 'b', 1),
    'fctiw': ('cti', 'b', 0), 'fctiwz': ('cti', 'b', 0)}

def dec(bits):
    s, e, m = bits >> 63, (bits >> 52) & 0x7ff, bits & ((1 << 52) - 1)
    if e == 0x7ff:
        return ('snan' if m and not (m >> 51) else 'qnan', s) if m else ('inf', s)
    if e == 0 and m == 0:
        return ('zero', s)
    v = Fr(m | ((1 << 52) if e else 0)) * Fr(2) ** ((e if e else 1) - 1075)
    return ('num', -v if s else v)

def rnd(X, p, rn):
    """X != 0 rounded to p bits, exponent unbounded: (value, inexact, up)"""
    s, a = X < 0, abs(X)
    T = a.numerator.bit_length() - a.denominator.bit_length()
    if Fr(2) ** T > a: T -= 1
    if Fr(2) ** (T + 1) <= a: T += 1
    scale = Fr(2) ** (T - (p - 1))
    q, r = divmod(a / scale, 1)
    q = int(q)
    inexact = r != 0
    if rn == 0: up = r > Fr(1, 2) or (r == Fr(1, 2) and q & 1)
    elif rn == 1: up = False
    elif rn == 2: up = inexact and not s
    else: up = inexact and s
    if up: q += 1
    v = q * scale
    return (-v if s else v), inexact, up

def to_bits(v):
    """a finite nonzero Fraction that is a double value -> bits"""
    import struct
    s = v < 0; a = abs(v)
    T = a.numerator.bit_length() - a.denominator.bit_length()
    if Fr(2) ** T > a: T -= 1
    if Fr(2) ** (T + 1) <= a: T += 1
    assert -1022 <= T <= 1023, T
    m = a / Fr(2) ** (T - 52)
    assert m.denominator == 1
    return (int(s) << 63) | ((T + 1023) << 52) | (int(m) & ((1 << 52) - 1))

def expect(meta):
    """(target bits or 'same', fpscr, kind) for an enabled case, else None"""
    w = meta['insns'][-1]
    op = meta['op']
    if op not in ARITH: return None
    kind, uses, single = ARITH[op]
    t, ra, rb, rc_ = (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31
    ov = {(k, i): v for k, i, v in meta['ov']}
    regs = {'a': ra, 'b': rb, 'c': rc_}
    val = {}
    for k in uses:
        if (1, regs[k]) not in ov: return None
        val[k] = dec(ov[(1, regs[k])])
    f = ov.get((7, 0), 0)
    sticky = f & (OX | UX | ZX | XX | VXALL)
    f = (f & ~(VX | FEX)) | (VX if f & VXALL else 0)
    f |= FEX if (f >> 25) & (f >> 3) & 0x1f else 0
    rn = f & 3
    def cls(k): return val[k][0]
    x = 0
    if any(cls(k) == 'snan' for k in uses): x |= VXSNAN
    nan = any(cls(k) in ('snan', 'qnan') for k in uses)
    if not nan:
        A, B, C = (val.get(k) for k in 'abc')
        def inf(v): return v and v[0] == 'inf'
        def zero(v): return v and v[0] == 'zero'
        def sign(v): return v[1] if v[0] in ('inf', 'zero') else int(v[1] < 0)
        if kind in ('add', 'sub') and inf(A) and inf(B) and (sign(A) != sign(B)) == (kind == 'add'): x |= VXISI
        if kind == 'mul' and ((inf(A) and zero(C)) or (zero(A) and inf(C))): x |= VXIMZ
        if kind == 'div':
            if zero(A) and zero(B): x |= VXZDZ
            elif inf(A) and inf(B): x |= VXIDI
            elif zero(B) and not inf(A): x |= ZX
        if kind in ('fma', 'fms', 'nfma', 'nfms'):
            if (inf(A) and zero(C)) or (zero(A) and inf(C)): x |= VXIMZ
            elif (inf(A) or inf(C)) and inf(B):
                ps = sign(A) ^ sign(C)
                bs = sign(B) ^ (kind in ('fms', 'nfms'))
                if ps != bs: x |= VXISI
        if kind == 'rsqrte':
            if B[0] == 'zero': x |= ZX
            elif (B[0] == 'inf' and B[1]) or (B[0] == 'num' and B[1] < 0): x |= VXSQRT
        if kind == 'res' and B[0] == 'zero': x |= ZX
    if kind == 'cti':
        B = val['b']
        out = B[0] in ('snan', 'qnan', 'inf')
        if B[0] == 'num':
            v = B[1]
            r = {0: round(v), 1: int(v)}[0 if op == 'fctiw' and rn == 0 else 1] if (op == 'fctiwz' or rn in (0, 1)) else None
            if op == 'fctiw' and rn == 2: r = -((-v) // 1)
            if op == 'fctiw' and rn == 3: r = v // 1
            if op == 'fctiw' and rn == 0:
                q, rem = divmod(v, 1); r = q + (1 if rem > Fr(1, 2) or (rem == Fr(1, 2) and q % 2) else 0)
            out = not (-2 ** 31 <= r <= 2 ** 31 - 1)
        if out: x |= VXCVI
    new = 0
    if (x & VXALL) and (f & VE): kind_e, target = 'VE', 'same'
    elif (x & ZX) and (f & ZE): kind_e, target = 'ZE', 'same'
    else:
        if nan or x or kind in ('res', 'rsqrte', 'cti'): return None
        if any(val[k][0] == 'inf' for k in uses): return None
        z = {k: (val[k][1] if val[k][0] == 'num' else Fr(0)) for k in uses}
        X = {'add': lambda: z['a'] + z['b'], 'sub': lambda: z['a'] - z['b'], 'mul': lambda: z['a'] * z['c'],
             'div': lambda: z['a'] / z['b'], 'fma': lambda: z['a'] * z['c'] + z['b'],
             'fms': lambda: z['a'] * z['c'] - z['b'], 'nfma': lambda: z['a'] * z['c'] + z['b'],
             'nfms': lambda: z['a'] * z['c'] - z['b'], 'rsp': lambda: z['b']}[kind]()
        if X == 0: return None
        p, emin, emax, adj = (24, -126, 127, 192) if single else (53, -1022, 1023, 1536)
        R, inexact, up = rnd(X, p, rn)
        if abs(R) >= Fr(2) ** (emax + 1) and f & OE: R *= Fr(2) ** -adj; x |= OX; kind_e = 'OE'
        elif abs(X) < Fr(2) ** emin and f & UE: R *= Fr(2) ** adj; x |= UX; kind_e = 'UE'
        else: return None
        if inexact: x |= XX
        if kind in ('nfma', 'nfms'): R = -R
        if abs(R) >= Fr(2) ** (emax + 1) or abs(R) < Fr(2) ** emin: return None   # out of range anyway: undefined
        target = to_bits(R)
        new = (FI if inexact else 0) | (FR if up else 0) | (FL if R < 0 else FG)
    # FPSCR out
    g = f & ~(FR | FI)
    if target != 'same': g = (g & ~FPRF) | new
    if x & ~g & (OX | UX | ZX | XX | VXALL): g |= FX
    g |= x
    g = (g & ~(VX | FEX)) | (VX if g & VXALL else 0)
    if (g >> 25) & (g >> 3) & 0x1f: g |= FEX
    return target, g, kind_e, t, w & 1

def main(argv):
    res = argv[1]
    cj = argv[2] if len(argv) > 2 else os.path.join(HERE, 'cases.json')
    meta = {c['id']: c for c in json.load(open(cj))['cases']}
    got = {}
    for line in open(res, 'rb').read().decode('latin-1').replace('\r', '\n').split('\n'):
        p = line.split()
        if p and p[0].isdigit(): got[int(p[0])] = dict(t.partition('=')[::2] for t in p[2:])
    counts, bad = {}, []
    for cid, m in meta.items():
        if m['g'] != 'fpu-enabled' or cid not in got: continue
        e = expect(m)
        if not e: counts['default (G4 decides)'] = counts.get('default (G4 decides)', 0) + 1; continue
        target, fs, kind, t, rc = e
        counts[kind] = counts.get(kind, 0) + 1
        d = got[cid]
        problems = []
        if target == 'same':                              # the output lists changed registers only
            if 'f%d' % t in d: problems.append('f%d %s, books: unchanged' % (t, d['f%d' % t]))
        elif d.get('f%d' % t) != '%016x' % target:
            problems.append('f%d %s, books %016x' % (t, d.get('f%d' % t), target))
        if d.get('fs') != '%08x' % fs:
            problems.append('fs %s, books %08x' % (d.get('fs'), fs))
        if rc and int(d.get('cr', '0'), 16) >> 24 & 0xf != fs >> 28:
            problems.append('cr1 %s, books %x' % (d.get('cr'), fs >> 28))
        if problems: bad.append('%d %s %s: %s' % (cid, m['op'], kind, '; '.join(problems)))
    print('fpu-enabled vs the books:', ', '.join('%s %d' % kv for kv in sorted(counts.items())))
    print('different: %d' % len(bad))
    for b in bad[:25]: print('  ' + b)
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv))
