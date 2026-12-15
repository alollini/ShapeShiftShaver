#!/usr/bin/env python3
"""gen_cases.py - test cases for ShapeShift Probe (run on real G4 and emulators).

Each case = 1..4 instruction words + input overrides on a fixed background
state. Registers: r1 stack, r30 data pointer (base of 256-byte memory area),
r31 ctx are reserved; tests use r0, r2..r29, all FPRs and VRs.
Writes cases_data.c (blob for the Mac app) and cases.json (for comparing).
Notes in cases.json mark results the PowerPC books leave undefined or
implementation-specific, so differences there are knowledge, not bugs.
"""
import sys, os, re, json, zlib, struct, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ppcenc import Gen, D, X, XO, M, A, XL, SPR, d2b

GP = [0] + list(range(2, 30))            # usable GPRs
K_GPR, K_FPR, K_VR, K_CR, K_XER, K_LR, K_CTR, K_FPSCR, K_VSCR, K_MEM = range(10)
VSCR_NJ, VSCR_SAT = 0x00010000, 0x00000001

def VX(d, a, b, xo): return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | xo
def VXR(d, a, b, rc, xo): return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | (rc << 10) | xo
def VA(d, a, b, c, xo): return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | xo

class Case:
    def __init__(self, G):
        self.G, self.insns, self.ov, self.notes = G, [], {}, {}
    def g(self, r, v): self.ov[(K_GPR, r)] = v & 0xffffffff
    def f(self, r, bits): self.ov[(K_FPR, r)] = bits & 0xffffffffffffffff
    def v(self, r, b16): self.ov[(K_VR, r)] = bytes(b16)
    def mem(self, off, data):                          # write bytes into rows
        rows = {}
        for i, byte in enumerate(data):
            o = off + i
            row = o // 16
            if (K_MEM, row) not in self.ov:
                self.ov[(K_MEM, row)] = bytearray(background_mem()[row * 16:row * 16 + 16])
            self.ov[(K_MEM, row)][o % 16] = byte
    def spec(self, k, v): self.ov[(k, 0)] = v & 0xffffffff

_BG_MEM = None
def background_mem():
    global _BG_MEM
    if _BG_MEM is None:
        _BG_MEM = bytes(((i * 37) + 11) & 0xff for i in range(256))
    return _BG_MEM

# ---- value helpers ----------------------------------------------------------------
def fpscr_in(G, c):
    """Random FPSCR input: rounding mode, some sticky bits, rare NI; never enables."""
    R = G.r
    v = R.randint(0, 3) if R.random() < 0.35 else 0
    if R.random() < 0.2:
        sticky = R.getrandbits(32) & 0x1ff80700
        if sticky & 0x01f80700: sticky |= 0x20000000
        if sticky: sticky |= 0x80000000
        v |= sticky
    if R.random() < 0.05:                              # NI (non-IEEE) mode
        v |= 0x4; c.notes['impl'] = 'NI=1 non-IEEE mode: implementation-specific'
    if v: c.spec(K_FPSCR, v)

def vec_int(G):
    R = G.r; p = R.random()
    if p < 0.35: return bytes(R.getrandbits(8) for _ in range(16))
    if p < 0.7:
        w = R.choice([1, 2, 4]); out = b""
        sp = {1: [0, 1, 0x7f, 0x80, 0xff, 0xfe, 0x81], 2: [0, 1, 0x7fff, 0x8000, 0xffff, 0x7f, 0x80, 0xff, 0x100],
              4: [0, 1, 0x7fffffff, 0x80000000, 0xffffffff, 0x7fff, 0x8000, 0xffff, 0x10000]}[w]
        for _ in range(16 // w):
            x = R.choice(sp) if R.random() < 0.6 else R.getrandbits(8 * w)
            out += x.to_bytes(w, "big")
        return out
    return bytes(R.choice([0, 1, 2, 3, 0xfc, 0xfd, 0xfe, 0xff, 0x7f, 0x80]) for _ in range(16))

def vec_float(G):
    return b"".join(G.single_bits().to_bytes(4, "big") for _ in range(4))

def vregs(G, n, alias=0.35):
    """n distinct-ish VRs, first is destination; often equal to a source (aliasing bug class)."""
    R = G.r
    r = [R.randint(0, 31) for _ in range(n)]
    if n > 1 and R.random() < alias: r[0] = r[R.randint(1, n - 1)]
    if n > 2 and R.random() < 0.1: r[2] = r[1]
    return r

def gregs(G, n, alias=0.25):
    R = G.r
    r = [R.choice(GP) for _ in range(n)]
    if n > 1 and R.random() < alias: r[0] = r[R.randint(1, n - 1)]
    return r

# ---- integer ALU ---------------------------------------------------------------
XO_OPS = [('add', 266, 0), ('addc', 10, 0), ('adde', 138, 0), ('subf', 40, 0), ('subfc', 8, 0),
          ('subfe', 136, 0), ('mullw', 235, 0), ('divw', 491, 0), ('divwu', 459, 0), ('addme', 234, 1),
          ('addze', 202, 1), ('subfme', 232, 1), ('subfze', 200, 1), ('neg', 104, 1),
          ('mulhw', 75, 2), ('mulhwu', 11, 2)]
LOG_OPS = [('and', 28), ('andc', 60), ('or', 444), ('orc', 412), ('xor', 316), ('nand', 476), ('nor', 124),
           ('eqv', 284), ('slw', 24), ('srw', 536), ('sraw', 792)]
ONE_OPS = [('cntlzw', 26), ('extsb', 954), ('extsh', 922)]

def int_alu(G, add):
    R = G.r
    def xer(c):
        if R.random() < 0.5: c.spec(K_XER, R.getrandbits(3) << 29)
    for name, xo, kind in XO_OPS:
        for _ in range(110):
            c = Case(G); t, a, b = gregs(G, 3)
            if kind == 1: b = 0
            c.g(a, G.u32());
            if kind != 1: c.g(b, G.u32())
            if name in ('divw', 'divwu') and R.random() < 0.15: c.g(b, R.choice([0, 0xffffffff]))
            if name == 'divw' and R.random() < 0.1: c.g(a, 0x80000000); c.g(b, 0xffffffff)
            xer(c)
            c.insns = [XO(t, a, b, 0 if kind == 2 else R.randint(0, 1), xo, R.randint(0, 1))]
            if name.startswith('div'): c.notes['undef'] = 'rD undefined for /0 and 0x80000000/-1'
            add(c, name)
    for name, op in [('addi', 14), ('addis', 15), ('addic', 12), ('addic.', 13), ('subfic', 8), ('mulli', 7)]:
        for _ in range(70):
            c = Case(G); t, a = gregs(G, 2); c.g(a, G.u32()); xer(c)
            c.insns = [D(op, t, a, R.choice([0, 1, -1, 0x7fff, -0x8000, R.getrandbits(16)]))]
            add(c, name)
    for name, mk in [('cmp', lambda bf, a, b: X(31, bf << 2, a, b, 0)), ('cmpl', lambda bf, a, b: X(31, bf << 2, a, b, 32))]:
        for _ in range(70):
            c = Case(G); a, b = gregs(G, 2, 0.1); c.g(a, G.u32()); c.g(b, G.u32()); xer(c)
            c.insns = [mk(R.randint(0, 7), a, b)]; add(c, name)
    for name, op in [('cmpi', 11), ('cmpli', 10)]:
        for _ in range(70):
            c = Case(G); a = R.choice(GP); c.g(a, G.u32()); xer(c)
            c.insns = [D(op, R.randint(0, 7) << 2, a, R.getrandbits(16))]; add(c, name)
    for name, xo in LOG_OPS:
        for _ in range(70):
            c = Case(G); s_, a, b = gregs(G, 3); c.g(s_, G.u32())
            c.g(b, R.randint(0, 63) if name in ('slw', 'srw', 'sraw') and R.random() < 0.7 else G.u32())
            xer(c); c.insns = [X(31, s_, a, b, xo, R.randint(0, 1))]; add(c, name)
    for name, xo in ONE_OPS:
        for _ in range(50):
            c = Case(G); s_, a = gregs(G, 2); c.g(s_, G.u32())
            c.insns = [X(31, s_, a, 0, xo, R.randint(0, 1))]; add(c, name)
    for _ in range(70):
        c = Case(G); s_, a = gregs(G, 2); c.g(s_, G.u32()); xer(c)
        c.insns = [X(31, s_, a, R.randint(0, 31), 824, R.randint(0, 1))]; add(c, 'srawi')
    for name, op in [('ori', 24), ('oris', 25), ('xori', 26), ('xoris', 27), ('andi.', 28), ('andis.', 29)]:
        for _ in range(50):
            c = Case(G); s_, a = gregs(G, 2); c.g(s_, G.u32())
            c.insns = [D(op, s_, a, R.getrandbits(16))]; add(c, name)
    for name, op in [('rlwinm', 21), ('rlwnm', 23), ('rlwimi', 20)]:
        for _ in range(110):
            c = Case(G); s_, a, b = gregs(G, 3); c.g(s_, G.u32()); c.g(a, G.u32())
            sh = R.randint(0, 31)
            if op == 23: c.g(b, R.getrandbits(32)); sh = b
            c.insns = [M(op, s_, a, sh, R.randint(0, 31), R.randint(0, 31), R.randint(0, 1))]; add(c, name)
    for name, xo in [('crand', 257), ('cror', 449), ('crxor', 193), ('crnand', 225), ('crnor', 33),
                     ('creqv', 289), ('crandc', 129), ('crorc', 417)]:
        for _ in range(30):
            c = Case(G); c.spec(K_CR, R.getrandbits(32))
            c.insns = [XL(R.randint(0, 31), R.randint(0, 31), R.randint(0, 31), xo)]; add(c, name)
    for _ in range(30):
        c = Case(G); c.spec(K_CR, R.getrandbits(32))
        c.insns = [XL(R.randint(0, 7) << 2, R.randint(0, 7) << 2, 0, 0)]; add(c, 'mcrf')
    for _ in range(30):
        c = Case(G); c.spec(K_CR, R.getrandbits(32)); c.spec(K_XER, R.getrandbits(32) & 0xe000007f)
        c.insns = [X(31, R.randint(0, 7) << 2, 0, 0, 512)]; add(c, 'mcrxr')
    for _ in range(15):
        c = Case(G); c.spec(K_CR, R.getrandbits(32)); c.insns = [X(31, R.choice(GP), 0, 0, 19)]; add(c, 'mfcr')
    for _ in range(50):
        c = Case(G); s_ = R.choice(GP); c.g(s_, R.getrandbits(32)); c.spec(K_CR, R.getrandbits(32))
        c.insns = [(31 << 26) | (s_ << 21) | (R.getrandbits(8) << 12) | (144 << 1)]; add(c, 'mtcrf')
    for name, n, xo in [('mfxer', 1, 339), ('mflr', 8, 339), ('mfctr', 9, 339), ('mtxer', 1, 467),
                        ('mtlr', 8, 467), ('mtctr', 9, 467)]:
        for _ in range(15):
            c = Case(G); r = R.choice(GP); c.g(r, G.u32())
            c.spec({1: K_XER, 8: K_LR, 9: K_CTR}[n], R.getrandbits(32))
            c.insns = [(31 << 26) | (r << 21) | (SPR(n) << 11) | (xo << 1)]; add(c, name)

# ---- integer loads/stores (rA = r30 = data area base) ------------------------------
def int_ldst(G, add):
    R = G.r
    D_OPS = [('lbz', 34, 0, 1, 1), ('lbzu', 35, 1, 1, 1), ('lhz', 40, 0, 2, 1), ('lhzu', 41, 1, 2, 1),
             ('lha', 42, 0, 2, 1), ('lhau', 43, 1, 2, 1), ('lwz', 32, 0, 4, 1), ('lwzu', 33, 1, 4, 1),
             ('stb', 38, 0, 1, 0), ('stbu', 39, 1, 1, 0), ('sth', 44, 0, 2, 0), ('sthu', 45, 1, 2, 0),
             ('stw', 36, 0, 4, 0), ('stwu', 37, 1, 4, 0)]
    for name, op, u, sz, ld in D_OPS:
        for _ in range(25):
            c = Case(G); t = R.choice(GP); off = R.randrange(0, 256 - sz + 1, sz)
            if ld: c.mem(off, [R.getrandbits(8) for _ in range(sz)])
            else: c.g(t, G.u32())
            c.insns = [D(op, t, 30, off)]; add(c, name)
    X_OPS = [('lbzx', 87, 1, 1), ('lhzx', 279, 2, 1), ('lhax', 343, 2, 1), ('lwzx', 23, 4, 1), ('lwzux', 55, 4, 1),
             ('lhbrx', 790, 2, 1), ('lwbrx', 534, 4, 1), ('stbx', 215, 1, 0), ('sthx', 407, 2, 0),
             ('stwx', 151, 4, 0), ('stwux', 183, 4, 0), ('sthbrx', 918, 2, 0), ('stwbrx', 662, 4, 0)]
    for name, xo, sz, ld in X_OPS:
        for _ in range(25):
            c = Case(G); t, b = gregs(G, 2, 0)
            while b == t: b = R.choice(GP)
            off = R.randrange(0, 256 - sz + 1, sz); c.g(b, off)
            if ld: c.mem(off, [R.getrandbits(8) for _ in range(sz)])
            else: c.g(t, G.u32())
            c.insns = [X(31, t, 30, b, xo)]; add(c, name)
    for _ in range(25):                                     # lswi: rD..last <= r29
        c = Case(G); nb = R.randint(1, 32); n = (nb + 3) // 4; t = R.randint(2, 30 - n)
        off = R.randrange(0, 256 - nb + 1); c.mem(off, [R.getrandbits(8) for _ in range(nb)])
        c.insns = [D(14, 30, 30, off), X(31, t, 30, nb & 31, 597)]; add(c, 'lswi')   # addi r30,r30,off ; lswi
    for _ in range(25):
        c = Case(G); nb = R.randint(1, 32); n = (nb + 3) // 4; t = R.randint(2, 30 - n)
        regs = [t + k for k in range(n)]
        for r in regs: c.g(r, R.getrandbits(32))
        off = R.randrange(0, 256 - nb + 1)
        c.insns = [D(14, 30, 30, off), X(31, regs[0], 30, nb & 31, 725)]; add(c, 'stswi')
    for _ in range(25):                                     # lswx: count from XER
        c = Case(G); nb = R.randint(0, 32); n = (nb + 3) // 4; t = R.randint(2, 29 - max(n, 1))
        b = R.choice([r for r in GP if not (t <= r < t + n)]); off = R.randrange(0, 256 - nb + 1)
        c.g(b, off); c.spec(K_XER, nb); c.mem(off, [R.getrandbits(8) for _ in range(nb)])
        if nb == 0: c.notes['undef'] = 'lswx with count 0: rD undefined'
        c.insns = [X(31, t, 30, b, 533)]; add(c, 'lswx')
    for _ in range(20):                                     # lwarx + stwcx. pair
        c = Case(G); t, s_, b = R.sample(GP, 3); off = R.randrange(0, 253, 4); c.g(b, off); c.g(s_, G.u32())
        c.insns = [X(31, t, 30, b, 20), X(31, s_, 30, b, 150, 1)]; add(c, 'lwarx+stwcx.')
    for _ in range(20):                                     # dcbz: 32-byte line on 750/74xx
        c = Case(G); b = R.choice(GP); c.g(b, R.randrange(0, 256))
        c.insns = [X(31, 0, 30, b, 1014)]; add(c, 'dcbz')

# ---- FPU ---------------------------------------------------------------------------
FARITH = [('fadd', 63, 21, 'ab'), ('fsub', 63, 20, 'ab'), ('fmul', 63, 25, 'ac'), ('fdiv', 63, 18, 'ab'),
          ('fmadd', 63, 29, 'abc'), ('fmsub', 63, 28, 'abc'), ('fnmadd', 63, 31, 'abc'), ('fnmsub', 63, 30, 'abc'),
          ('fsel', 63, 23, 'abc'), ('frsqrte', 63, 26, 'b'), ('fadds', 59, 21, 'ab'), ('fsubs', 59, 20, 'ab'),
          ('fmuls', 59, 25, 'ac'), ('fdivs', 59, 18, 'ab'), ('fmadds', 59, 29, 'abc'), ('fmsubs', 59, 28, 'abc'),
          ('fnmadds', 59, 31, 'abc'), ('fnmsubs', 59, 30, 'abc'), ('fres', 59, 24, 'b')]

def fpu_arith(G, add):
    R = G.r
    for name, op, xo, use in FARITH:
        for _ in range(140):
            c = Case(G); t, a, b, cc = (R.randint(0, 31) for _ in range(4))
            if R.random() < 0.3: t = R.choice([a, b, cc])
            single = op == 59 and name != 'fres'
            for k, r in zip('abc', (a, b, cc)):
                if k in use: c.f(r, G.single_rep() if single else G.double())
            fpscr_in(G, c)
            c.insns = [A(op, t, a if 'a' in use else 0, b if 'b' in use else 0, cc if 'c' in use else 0, xo, R.randint(0, 1))]
            if name in ('fres', 'frsqrte'): c.notes['impl'] = 'estimate: precision is implementation-specific'
            add(c, name)

def fpu_misc(G, add):
    R = G.r
    for name, xo in [('frsp', 12), ('fctiw', 14), ('fctiwz', 15), ('fmr', 72), ('fneg', 40), ('fabs', 264), ('fnabs', 136)]:
        for _ in range(100):
            c = Case(G); t, b = R.randint(0, 31), R.randint(0, 31); c.f(b, G.double()); fpscr_in(G, c)
            c.insns = [X(63, t, 0, b, xo, R.randint(0, 1))]
            if name.startswith('fctiw'): c.notes['undef'] = 'FRT high word and FPRF undefined'
            add(c, name)
    for name, xo in [('fcmpu', 0), ('fcmpo', 32)]:
        for _ in range(70):
            c = Case(G); a, b = R.randint(0, 31), R.randint(0, 31); c.f(a, G.double()); c.f(b, G.double()); fpscr_in(G, c)
            c.insns = [X(63, R.randint(0, 7) << 2, a, b, xo)]; add(c, name)
    for _ in range(20):
        c = Case(G); fpscr_in(G, c); c.insns = [X(63, R.randint(0, 31), 0, 0, 583, R.randint(0, 1))]
        c.notes['undef'] = 'mffs: FRT high word undefined'; add(c, 'mffs')
    for _ in range(70):                                     # mtfsf, enables (bits 24-28) kept 0
        c = Case(G); b = R.randint(0, 31); val = R.getrandbits(32) & ~0xf8
        c.f(b, (R.getrandbits(32) << 32) | val); fpscr_in(G, c)
        c.insns = [(63 << 26) | (R.getrandbits(8) << 17) | (b << 11) | (711 << 1) | R.randint(0, 1)]; add(c, 'mtfsf')
    for _ in range(60):
        c = Case(G); bf = R.randint(0, 7); imm = R.randint(0, 15)
        if bf == 6: imm = 0
        if bf == 7: imm &= 7
        fpscr_in(G, c); c.insns = [(63 << 26) | (bf << 23) | (imm << 12) | (134 << 1) | R.randint(0, 1)]; add(c, 'mtfsfi')
    for name, xo in [('mtfsb0', 70), ('mtfsb1', 38)]:
        for _ in range(60):
            c = Case(G); bt = R.choice([b for b in range(32) if b not in (1, 2) and not (name == 'mtfsb1' and 24 <= b <= 28)])
            fpscr_in(G, c); c.insns = [X(63, bt, 0, 0, xo, R.randint(0, 1))]; add(c, name)
    for _ in range(40):
        c = Case(G); fpscr_in(G, c)
        if R.random() < 0.7: c.spec(K_FPSCR, (R.getrandbits(32) & 0xfff80700) | R.randint(0, 3))
        c.insns = [X(63, R.randint(0, 7) << 2, R.randint(0, 7) << 2, 0, 64)]; add(c, 'mcrfs')
    # rounding-mode idioms used by real programs: set RN with mtfsb1/mtfsfi, then fctiw
    for _ in range(60):
        c = Case(G); b = R.randint(0, 31); t = R.randint(0, 31); c.f(b, G.double())
        mode = R.choice([[X(63, 31, 0, 0, 38)], [X(63, 30, 0, 0, 38), X(63, 31, 0, 0, 38)], [X(63, 30, 0, 0, 38)],
                         [(63 << 26) | (7 << 23) | (R.randint(0, 3) << 12) | (134 << 1)]])
        c.insns = mode + [X(63, t, 0, b, 14)]; c.notes['undef'] = 'FRT high word undefined'; add(c, 'setRN+fctiw')

def fpu_ldst(G, add):
    R = G.r
    D_OPS = [('lfs', 48, 0, 4, 1), ('lfsu', 49, 1, 4, 1), ('lfd', 50, 0, 8, 1), ('lfdu', 51, 1, 8, 1),
             ('stfs', 52, 0, 4, 0), ('stfsu', 53, 1, 4, 0), ('stfd', 54, 0, 8, 0), ('stfdu', 55, 1, 8, 0)]
    for name, op, u, sz, ld in D_OPS:
        for _ in range(45):
            c = Case(G); t = R.randint(0, 31); off = R.randrange(0, 256 - sz + 1, sz)
            if ld: c.mem(off, (G.single_bits() if sz == 4 else G.double()).to_bytes(sz, "big"))
            else: c.f(t, G.double())
            fpscr_in(G, c); c.insns = [D(op, t, 30, off)]; add(c, name)
    X_OPS = [('lfsx', 535, 4, 1), ('lfdx', 599, 8, 1), ('stfsx', 663, 4, 0), ('stfdx', 727, 8, 0), ('stfiwx', 983, 4, 0)]
    for name, xo, sz, ld in X_OPS:
        for _ in range(45):
            c = Case(G); t = R.randint(0, 31); b = R.choice(GP); off = R.randrange(0, 256 - sz + 1, sz); c.g(b, off)
            if ld: c.mem(off, (G.single_bits() if sz == 4 else G.double()).to_bytes(sz, "big"))
            else: c.f(t, G.double())
            fpscr_in(G, c); c.insns = [X(31, t, 30, b, xo)]; add(c, name)

# ---- AltiVec -----------------------------------------------------------------------
# AltiVec instructions of kpx_cpu's decode table (name, form, xo), frozen
VEC_TABLE = [
    ('mfvscr', 'F_VX', 1540), ('mtvscr', 'F_VX', 1604), ('vaddcuw', 'F_VX', 384), ('vaddfp', 'F_VX', 10),
    ('vaddsbs', 'F_VX', 768), ('vaddshs', 'F_VX', 832), ('vaddsws', 'F_VX', 896), ('vaddubm', 'F_VX', 0),
    ('vaddubs', 'F_VX', 512), ('vadduhm', 'F_VX', 64), ('vadduhs', 'F_VX', 576), ('vadduwm', 'F_VX', 128),
    ('vadduws', 'F_VX', 640), ('vand', 'F_VX', 1028), ('vandc', 'F_VX', 1092), ('vavgsb', 'F_VX', 1282),
    ('vavgsh', 'F_VX', 1346), ('vavgsw', 'F_VX', 1410), ('vavgub', 'F_VX', 1026), ('vavguh', 'F_VX', 1090),
    ('vavguw', 'F_VX', 1154), ('vcfsx', 'F_VX', 842), ('vcfux', 'F_VX', 778), ('vcmpbfp', 'F_VXR', 966),
    ('vcmpeqfp', 'F_VXR', 198), ('vcmpequb', 'F_VXR', 6), ('vcmpequh', 'F_VXR', 70), ('vcmpequw', 'F_VXR', 134),
    ('vcmpgefp', 'F_VXR', 454), ('vcmpgtfp', 'F_VXR', 710), ('vcmpgtsb', 'F_VXR', 774), ('vcmpgtsh', 'F_VXR', 838),
    ('vcmpgtsw', 'F_VXR', 902), ('vcmpgtub', 'F_VXR', 518), ('vcmpgtuh', 'F_VXR', 582), ('vcmpgtuw', 'F_VXR', 646),
    ('vctsxs', 'F_VX', 970), ('vctuxs', 'F_VX', 906), ('vexptefp', 'F_VX', 394), ('vlogefp', 'F_VX', 458),
    ('vmaddfp', 'F_VA', 46), ('vmaxfp', 'F_VX', 1034), ('vmaxsb', 'F_VX', 258), ('vmaxsh', 'F_VX', 322),
    ('vmaxsw', 'F_VX', 386), ('vmaxub', 'F_VX', 2), ('vmaxuh', 'F_VX', 66), ('vmaxuw', 'F_VX', 130),
    ('vmhaddshs', 'F_VA', 32), ('vmhraddshs', 'F_VA', 33), ('vminfp', 'F_VX', 1098), ('vminsb', 'F_VX', 770),
    ('vminsh', 'F_VX', 834), ('vminsw', 'F_VX', 898), ('vminub', 'F_VX', 514), ('vminuh', 'F_VX', 578),
    ('vminuw', 'F_VX', 642), ('vmladduhm', 'F_VA', 34), ('vmrghb', 'F_VX', 12), ('vmrghh', 'F_VX', 76),
    ('vmrghw', 'F_VX', 140), ('vmrglb', 'F_VX', 268), ('vmrglh', 'F_VX', 332), ('vmrglw', 'F_VX', 396),
    ('vmsummbm', 'F_VA', 37), ('vmsumshm', 'F_VA', 40), ('vmsumshs', 'F_VA', 41), ('vmsumubm', 'F_VA', 36),
    ('vmsumuhm', 'F_VA', 38), ('vmsumuhs', 'F_VA', 39), ('vmulesb', 'F_VX', 776), ('vmulesh', 'F_VX', 840),
    ('vmuleub', 'F_VX', 520), ('vmuleuh', 'F_VX', 584), ('vmulosb', 'F_VX', 264), ('vmulosh', 'F_VX', 328),
    ('vmuloub', 'F_VX', 8), ('vmulouh', 'F_VX', 72), ('vnmsubfp', 'F_VA', 47), ('vnor', 'F_VX', 1284),
    ('vor', 'F_VX', 1156), ('vperm', 'F_VA', 43), ('vpkpx', 'F_VX', 782), ('vpkshss', 'F_VX', 398),
    ('vpkshus', 'F_VX', 270), ('vpkswss', 'F_VX', 462), ('vpkswus', 'F_VX', 334), ('vpkuhum', 'F_VX', 14),
    ('vpkuhus', 'F_VX', 142), ('vpkuwum', 'F_VX', 78), ('vpkuwus', 'F_VX', 206), ('vrefp', 'F_VX', 266),
    ('vrfim', 'F_VX', 714), ('vrfin', 'F_VX', 522), ('vrfip', 'F_VX', 650), ('vrfiz', 'F_VX', 586),
    ('vrlb', 'F_VX', 4), ('vrlh', 'F_VX', 68), ('vrlw', 'F_VX', 132), ('vrsqrtefp', 'F_VX', 330),
    ('vsel', 'F_VA', 42), ('vsl', 'F_VX', 452), ('vslb', 'F_VX', 260), ('vsldoi', 'F_VA', 44),
    ('vslh', 'F_VX', 324), ('vslo', 'F_VX', 1036), ('vslw', 'F_VX', 388), ('vspltb', 'F_VX', 524),
    ('vsplth', 'F_VX', 588), ('vspltisb', 'F_VX', 780), ('vspltish', 'F_VX', 844), ('vspltisw', 'F_VX', 908),
    ('vspltw', 'F_VX', 652), ('vsr', 'F_VX', 708), ('vsrab', 'F_VX', 772), ('vsrah', 'F_VX', 836),
    ('vsraw', 'F_VX', 900), ('vsrb', 'F_VX', 516), ('vsrh', 'F_VX', 580), ('vsro', 'F_VX', 1100),
    ('vsrw', 'F_VX', 644), ('vsubcuw', 'F_VX', 1408), ('vsubfp', 'F_VX', 74), ('vsubsbs', 'F_VX', 1792),
    ('vsubshs', 'F_VX', 1856), ('vsubsws', 'F_VX', 1920), ('vsububm', 'F_VX', 1024), ('vsububs', 'F_VX', 1536),
    ('vsubuhm', 'F_VX', 1088), ('vsubuhs', 'F_VX', 1600), ('vsubuwm', 'F_VX', 1152), ('vsubuws', 'F_VX', 1664),
    ('vsumsws', 'F_VX', 1928), ('vsum2sws', 'F_VX', 1672), ('vsum4sbs', 'F_VX', 1800), ('vsum4shs', 'F_VX', 1608),
    ('vsum4ubs', 'F_VX', 1544), ('vupkhpx', 'F_VX', 846), ('vupkhsb', 'F_VX', 526), ('vupkhsh', 'F_VX', 590),
    ('vupklpx', 'F_VX', 974), ('vupklsb', 'F_VX', 654), ('vupklsh', 'F_VX', 718), ('vxor', 'F_VX', 1220),
]

def vtable():
    return VEC_TABLE

ONLY_B = {'vrefp', 'vrsqrtefp', 'vexptefp', 'vlogefp', 'vrfim', 'vrfin', 'vrfip', 'vrfiz', 'vupkhpx',
          'vupkhsb', 'vupkhsh', 'vupklpx', 'vupklsb', 'vupklsh'}
UIMM_A = {'vspltb': 15, 'vsplth': 7, 'vspltw': 3, 'vcfsx': 31, 'vcfux': 31, 'vctsxs': 31, 'vctuxs': 31}
FLOAT_IN = {'vaddfp', 'vsubfp', 'vmaddfp', 'vnmsubfp', 'vmaxfp', 'vminfp', 'vrefp', 'vrsqrtefp', 'vexptefp',
            'vlogefp', 'vrfim', 'vrfin', 'vrfip', 'vrfiz', 'vctsxs', 'vctuxs', 'vcmpbfp', 'vcmpeqfp',
            'vcmpgefp', 'vcmpgtfp'}
PERM = {'vperm', 'vsel', 'vsldoi', 'vsl', 'vsr', 'vslo', 'vsro', 'vpkpx', 'vupkhpx', 'vupklpx'} | \
       {n for n in ['vmrghb', 'vmrghh', 'vmrghw', 'vmrglb', 'vmrglh', 'vmrglw', 'vspltb', 'vsplth', 'vspltw',
                    'vspltisb', 'vspltish', 'vspltisw']} | \
       {n for n in ['vpkshss', 'vpkshus', 'vpkswss', 'vpkswus', 'vpkuhum', 'vpkuhus', 'vpkuwum', 'vpkuwus',
                    'vupkhsb', 'vupkhsh', 'vupklsb', 'vupklsh']}
ESTIMATE = {'vrefp', 'vrsqrtefp', 'vexptefp', 'vlogefp'}

def vec_case(G, name, form, xo, java=False):
    R = G.r; c = Case(G)
    fl = name in FLOAT_IN
    val = (lambda: vec_float(G)) if fl or name in ('vaddfp',) else (lambda: vec_int(G))
    if name in ('vcfsx', 'vcfux'): val = lambda: vec_int(G)
    vscr = VSCR_NJ
    if java: vscr = 0
    if R.random() < 0.1: vscr |= VSCR_SAT
    if vscr != VSCR_NJ: c.spec(K_VSCR, vscr)
    if name == 'mfvscr':
        c.spec(K_VSCR, R.choice([0, 1, VSCR_NJ, VSCR_NJ | 1])); c.insns = [VX(R.randint(0, 31), 0, 0, xo)]; return c
    if name == 'mtvscr':
        b = R.randint(0, 31); c.v(b, vec_int(G)); c.insns = [VX(0, 0, b, xo)]; return c
    if name.startswith('vspltis'):
        c.insns = [VX(R.randint(0, 31), R.randint(0, 31), 0, xo)]; return c
    if form == 'F_VA':
        d, a, b, cc = vregs(G, 4)
        c.v(a, val()); c.v(b, val()); c.v(cc, val())
        if name == 'vsldoi': c.insns = [VA(d, a, b, R.randint(0, 15), xo)]; return c
        if name in ('vperm', 'vsel'): c.v(cc, vec_int(G))
        if name in ('vmaddfp', 'vnmsubfp'): c.notes['fused'] = 'multiply-add rounding per 74xx'
        c.insns = [VA(d, a, b, cc, xo)]; return c
    if name in ONLY_B:
        d, b = vregs(G, 2); c.v(b, val()); c.insns = [VX(d, 0, b, xo)]
        if name in ESTIMATE: c.notes['impl'] = 'estimate: precision is implementation-specific'
        return c
    if name in UIMM_A:
        d, b = vregs(G, 2); c.v(b, val()); c.insns = [VX(d, R.randint(0, UIMM_A[name]), b, xo)]; return c
    d, a, b = vregs(G, 3); c.v(a, val()); c.v(b, val())
    if name in ('vsl', 'vsr'):
        if R.random() < 0.85: sh = R.randint(0, 7); c.v(b, bytes((x & 0xf8) | sh for x in vec_int(G)))
        else: c.notes['undef'] = 'shift counts differ between bytes: result undefined'
    if form == 'F_VXR': c.insns = [VXR(d, a, b, R.randint(0, 1), xo)]
    else: c.insns = [VX(d, a, b, xo)]
    return c

def vec_groups(G, add, which):
    for name, form, xo in vtable():
        fl = name in FLOAT_IN or name in ('vcfsx', 'vcfux')
        grp = 'vec-perm' if name in PERM else ('vec-float' if fl else 'vec-int')
        if which == 'vec-java':
            if not (name in FLOAT_IN): continue
            n = 15
        else:
            if grp != which: continue
            n = 40
        for _ in range(n):
            add(vec_case(G, name, form, xo, java=(which == 'vec-java')), name)

def vec_ldst(G, add):
    R = G.r
    for name, xo, sz, ld in [('lvx', 103, 16, 1), ('lvxl', 359, 16, 1), ('lvebx', 7, 1, 1), ('lvehx', 39, 2, 1),
                             ('lvewx', 71, 4, 1), ('lvsl', 6, 0, 1), ('lvsr', 38, 0, 1), ('stvx', 231, 16, 0),
                             ('stvxl', 487, 16, 0), ('stvebx', 135, 1, 0), ('stvehx', 167, 2, 0), ('stvewx', 199, 4, 0)]:
        for _ in range(30):
            c = Case(G); v = R.randint(0, 31); b = R.choice(GP); off = R.randrange(0, 256)
            c.g(b, off)
            if ld and sz: c.mem(off & ~15, [R.getrandbits(8) for _ in range(16)])
            if not ld: c.v(v, vec_int(G))
            if name in ('lvebx', 'lvehx', 'lvewx'): c.notes['undef'] = 'other elements of vD undefined'
            c.insns = [X(31, v, 30, b, xo)]; add(c, name)

# ---- probe 1.2: new groups go at the end, so earlier case numbers never change ----
def normal_float(R, lo=110, hi=144):                  # normal float, 2^-17 .. 2^17
    return (R.getrandbits(1) << 31) | (R.randint(lo, hi) << 23) | R.getrandbits(23)

def vec_round(G, add):
    """AltiVec float ops with FPSCR[RN] = 1, 2, 3 (and 0 as control): AltiVec
    has no rounding mode and always rounds to nearest (AltiVec PEM)."""
    R = G.r; vt = {n: (f, x) for n, f, x in VEC_TABLE}
    for name in ('vaddfp', 'vsubfp', 'vmaddfp', 'vnmsubfp', 'vcfsx', 'vcfux'):
        form, xo = vt[name]
        for i in range(40):
            c = Case(G); rn = (i % 4)
            if rn: c.spec(K_FPSCR, rn)
            if name in ('vcfsx', 'vcfux'):
                d, b = vregs(G, 2)
                c.v(b, b"".join(R.getrandbits(32).to_bytes(4, "big") for _ in range(4)))
                c.insns = [VX(d, R.randint(0, 31), b, xo)]
            else:
                e = R.randint(112, 142)               # near exponents: real rounding
                vals = lambda: b"".join(normal_float(R, e - 2, e + 2).to_bytes(4, "big") for _ in range(4))
                if form == 'F_VA':
                    d, a, b, cc = vregs(G, 4); c.v(a, vals()); c.v(b, vals()); c.v(cc, vals())
                    c.insns = [VA(d, a, b, cc, xo)]
                else:
                    d, a, b = vregs(G, 3); c.v(a, vals()); c.v(b, vals())
                    c.insns = [VX(d, a, b, xo)]
            add(c, name if not rn else 'RN%d+%s' % (rn, name))

def estimates(G, add):
    """Mantissa sweeps of the estimate instructions, to learn the G4's exact
    tables later (roadmap A6). Not bugs when they differ: implementation-specific."""
    R = G.r; vt = {n: (f, x) for n, f, x in VEC_TABLE}
    note = 'estimate: precision is implementation-specific'
    for name, bits, exps in (('vrefp', 10, 1), ('vrsqrtefp', 9, 2)):   # 1024 elements each
        xo = vt[name][1]; n = (1 << bits) * exps
        for k0 in range(0, n, 4):
            c = Case(G); d, b = vregs(G, 2); el = b""
            for k in range(k0, k0 + 4):
                e = 127 + (k >> bits)               # rsqrt: even and odd exponents
                m = ((k & ((1 << bits) - 1)) << (23 - bits)) | R.getrandbits(23 - bits)
                el += ((e << 23) | m).to_bytes(4, "big")
            c.v(b, el); c.insns = [VX(d, 0, b, xo)]; c.notes['impl'] = note; add(c, name)
    for name, op, xo, bits, exps in (('fres', 59, 24, 8, 1), ('frsqrte', 63, 26, 7, 2)):  # 256 each
        n = (1 << bits) * exps
        for k in range(n):
            c = Case(G); t, b = R.randint(0, 31), R.randint(0, 31)
            e = 1023 + (k >> bits)
            m = ((k & ((1 << bits) - 1)) << (52 - bits)) | R.getrandbits(52 - bits)
            if name == 'fres': m &= ~((1 << 29) - 1)    # fres operand: a single value
            c.f(b, (e << 52) | m); c.insns = [A(op, t, 0, b, 0, xo, 0)]
            c.notes['impl'] = note; add(c, name)

# ---- probe 1.3 (appended: every 1.2 case keeps its number) -----------------------
def estimates2(G, add):
    """Sweeps of vexptefp / vlogefp (A6), like the 1.2 estimates group:
    vlogefp on x in [1,2) (10 mantissa bits), vexptefp on [1,2) and [-2,-1)
    (9 bits each); 1024 elements each, random low bits."""
    R = G.r; vt = {n: (f, x) for n, f, x in VEC_TABLE}
    note = 'estimate: precision is implementation-specific'
    for name, bits, signs in (('vlogefp', 10, (0,)), ('vexptefp', 9, (0, 1))):
        xo = vt[name][1]; n = (1 << bits) * len(signs)
        for k0 in range(0, n, 4):
            c = Case(G); d, b = vregs(G, 2); el = b""
            for k in range(k0, k0 + 4):
                s = signs[k >> bits]
                m = ((k & ((1 << bits) - 1)) << (23 - bits)) | R.getrandbits(23 - bits)
                el += ((s << 31) | (127 << 23) | m).to_bytes(4, "big")
            c.v(b, el); c.insns = [VX(d, 0, b, xo)]; c.notes['impl'] = note; add(c, name)

def fpscr_seq(G, add):
    """2-4 FPU instructions in a row (A5): sticky bits accumulate, FX only on
    a new exception, FR/FI belong to the last instruction; mcrfs, mtfsb0/1 and
    fmr/fneg (which leave FPSCR alone) mixed in."""
    R = G.r
    def need(c, r, bits):
        if (K_FPR, r) not in c.ov: c.f(r, bits)
    def arith(c):
        name, op, xo, use = R.choice(FARITH)
        t, a, b, cc = (R.randint(0, 31) for _ in range(4))
        single = op == 59 and name != 'fres'
        for k, r in zip('abc', (a, b, cc)):
            if k in use: need(c, r, G.single_rep() if single else G.double())
        return A(op, t, a if 'a' in use else 0, b if 'b' in use else 0, cc if 'c' in use else 0, xo, 0)
    def misc(c):
        k = R.random()
        if k < 0.35:                                    # frsp, fctiw, fctiwz
            b = R.randint(0, 31); need(c, b, G.double())
            return X(63, R.randint(0, 31), 0, b, R.choice([12, 14, 15]))
        if k < 0.55:                                    # fcmpu, fcmpo
            a, b = R.randint(0, 31), R.randint(0, 31); need(c, a, G.double()); need(c, b, G.double())
            return X(63, R.randint(0, 7) << 2, a, b, R.choice([0, 32]))
        if k < 0.7:                                     # mcrfs: copies, clears that field's exceptions
            return X(63, R.randint(0, 7) << 2, R.randint(0, 7) << 2, 0, 64)
        if k < 0.85:                                    # mtfsb0/1, never enables (24-28) nor NI (29)
            bt = R.choice([b for b in range(32) if b not in (1, 2) and not 24 <= b <= 29])
            return X(63, bt, 0, 0, R.choice([70, 38]))
        return X(63, R.randint(0, 31), 0, R.randint(0, 31), R.choice([72, 40]))   # fmr, fneg
    for _ in range(512):
        c = Case(G); fpscr_in(G, c)
        c.insns = [arith(c) if R.random() < 0.6 else misc(c) for _ in range(R.randint(2, 4))]
        add(c, 'fpscr-seq')

def cr_logic(G, add):
    """Condition register logic: cr* bit operations, mcrf, mtcrf, mfcr, mcrxr."""
    R = G.r
    for name, xo in [('crand', 257), ('cror', 449), ('crxor', 193), ('crnand', 225), ('crnor', 33),
                     ('creqv', 289), ('crandc', 129), ('crorc', 417)]:
        for _ in range(40):
            c = Case(G); c.spec(K_CR, R.getrandbits(32))
            c.insns = [XL(R.randint(0, 31), R.randint(0, 31), R.randint(0, 31), xo)]; add(c, name)
    for _ in range(40):
        c = Case(G); c.spec(K_CR, R.getrandbits(32))
        c.insns = [XL(R.randint(0, 7) << 2, R.randint(0, 7) << 2, 0, 0)]; add(c, 'mcrf')
    for _ in range(60):
        c = Case(G); c.spec(K_CR, R.getrandbits(32)); s = R.choice(GP); c.g(s, G.u32())
        c.insns = [(31 << 26) | (s << 21) | (R.getrandbits(8) << 12) | (144 << 1)]; add(c, 'mtcrf')
    for _ in range(20):
        c = Case(G); c.spec(K_CR, R.getrandbits(32))
        c.insns = [X(31, R.choice(GP), 0, 0, 19)]; add(c, 'mfcr')
    for _ in range(40):                                 # XER spare bits 8-24 kept 0
        c = Case(G); c.spec(K_CR, R.getrandbits(32)); c.spec(K_XER, R.getrandbits(32) & 0xe000007f)
        c.insns = [X(31, R.randint(0, 7) << 2, 0, 0, 512)]; add(c, 'mcrxr')

def branches(G, add):
    """Conditional branches inside the 4-word slot. Forward: bc over one or
    two 'addi' (r5, r6 show taken or not, CTR the decrement). Backward: only
    forms that decrement CTR and need CTR != 0, with CTR 1..40, so every loop
    ends. No link (LR would hold an absolute address), no bclr/bcctr."""
    R = G.r
    bases = [0, 2, 4, 8, 10, 12, 16, 18]                # valid BO (z = 0), + y hint bit
    for _ in range(320):
        c = Case(G); c.spec(K_CR, R.getrandbits(32)); c.g(5, 0); c.g(6, 0)
        c.spec(K_CTR, R.choice([0, 1, 2, 3, 0xffffffff, R.getrandbits(32)]))
        bo = (R.choice(bases) | R.randint(0, 1)) if R.random() < 0.94 else 20
        skip = R.randint(1, 2)
        c.insns = [(16 << 26) | (bo << 21) | (R.randint(0, 31) << 16) | (4 * (skip + 1)),
                   D(14, 5, 5, 1), D(14, 6, 6, 1)]
        add(c, 'bc')
    for _ in range(20):                                 # b +8 / b +12
        c = Case(G); c.g(5, 0); c.g(6, 0)
        c.insns = [(18 << 26) | (4 * (R.randint(1, 2) + 1)), D(14, 5, 5, 1), D(14, 6, 6, 1)]
        add(c, 'b')
    for _ in range(80):                                 # loops: addi r5 ; bdnz/bdnzt/bdnzf back
        c = Case(G); c.spec(K_CR, R.getrandbits(32)); c.g(5, 0); c.spec(K_CTR, R.randint(1, 40))
        bo = R.choice([0, 8, 16]) | R.randint(0, 1)
        c.insns = [D(14, 5, 5, 1), (16 << 26) | (bo << 21) | (R.randint(0, 31) << 16) | ((-4) & 0xfffc)]
        add(c, 'bc-loop')

def strings(G, add):
    """Load/store string: lswi/stswi at r30 (NB 1..32), lswx/stswx at r30 + rB
    with the byte count in XER; registers kept within r2..r29, never rA/rB
    (invalid forms), count never 0 (rD undefined then)."""
    R = G.r
    def regs_from(n, avoid=()):
        while True:
            rd = R.randint(2, 30 - n)
            if not any(rd <= x < rd + n for x in avoid): return rd
    for name, xo, load in [('lswi', 597, 1), ('stswi', 725, 0)]:
        for _ in range(70):
            c = Case(G); nb = R.randint(1, 32); rd = regs_from((nb + 3) // 4)
            c.mem(0, bytes(R.getrandbits(8) for _ in range(32)))
            for r in range(rd, rd + (nb + 3) // 4): c.g(r, G.u32())
            c.insns = [X(31, rd, 30, nb & 31, xo)]; add(c, name)
    for name, xo in [('lswx', 533), ('stswx', 661)]:
        for _ in range(70):
            c = Case(G); cnt = R.randint(1, 28); off = R.randint(0, 255 - cnt)
            rb = R.choice([r for r in GP if r >= 2]); rd = regs_from((cnt + 3) // 4, (rb,))
            c.g(rb, off); c.spec(K_XER, (R.getrandbits(3) << 29) | cnt)
            c.mem(off & ~15, bytes(R.getrandbits(8) for _ in range(min(48, 256 - (off & ~15)))))
            for r in range(rd, rd + (cnt + 3) // 4): c.g(r, G.u32())
            c.insns = [X(31, rd, 30, rb, xo)]; add(c, name)

# ---- probe 1.4 (appended: every 1.3 case keeps its number) -----------------------
from ppcenc import single_to_double_bits
FP_VE, FP_OE, FP_UE, FP_ZE, FP_XE = 0x80, 0x40, 0x20, 0x10, 0x08

def dexp(R, lo, hi):                                   # normal double, exponent lo..hi
    return (R.getrandbits(1) << 63) | ((R.randint(lo, hi) + 1023) << 52) | R.getrandbits(52)

def sexp(R, lo, hi):                                   # normal single (as a double), exponent lo..hi
    return single_to_double_bits((R.getrandbits(1) << 31) | ((R.randint(lo, hi) + 127) << 23) | R.getrandbits(23))

def pow2(R, lo, hi, single=False):                     # +-2^k: exact products and quotients
    k = R.randint(lo, hi)
    return (R.getrandbits(1) << 63) | (d2b(2.0 ** k) if -1022 <= k else (1 << (k + 1074)))

def fpu_enabled(G, add):
    """FPSCR exceptions ENABLED (VE OE UE ZE XE), Book I 4.4: Mac OS 9 runs
    with MSR[FE0,FE1] = 0 (no interrupt), but enabled invalid or zero-divide
    results leave the target alone, overflow/underflow results have their
    exponent moved by 1536 (double) or 192 (single), and an enabled
    underflow counts exact tiny results too. GaiaVoyage's rob.fpu_extremes
    found SSS wrong here (15 Dec 2026): the 1.3 cases never enable."""
    R = G.r
    SNAN, QNAN = 0x7ff4000000000001, 0x7ff8000000000000
    INF, NINF = 0x7ff0000000000000, 0xfff0000000000000
    def sgn(v): return v | (R.getrandbits(1) << 63)
    def fpscr(c, want):
        en = R.choice([want, want | FP_XE, 0xf8, want | R.choice([FP_VE, FP_OE, FP_UE, FP_ZE, FP_XE]),
                       R.getrandbits(5) << 3])
        v = en | R.randint(0, 3)
        if R.random() < 0.3:                               # sticky bits already set
            sticky = R.getrandbits(32) & 0x1ff80700
            if sticky & 0x01f80700: sticky |= 0x20000000
            if sticky: sticky |= 0x80000000
            v |= sticky
        c.spec(K_FPSCR, v)
        return v
    def operands(kind, single, use):
        """values for (a, b, c) of a*c+b-style ops, by the exception wanted"""
        e = (lambda lo, hi: sexp(R, max(lo, -126), min(hi, 127))) if single else (lambda lo, hi: dexp(R, lo, hi))
        big, small = (127, -126) if single else (1023, -1022)
        if kind == 'invalid':
            return R.choice([(SNAN, e(-5, 5), e(-5, 5)), (e(-5, 5), SNAN, e(-5, 5)), (e(-5, 5), e(-5, 5), SNAN),
                             (INF, NINF, INF), (0, INF, e(-5, 5)), (INF, INF, 0)])
        if kind == 'zdiv':  return (e(-30, 30), sgn(0), e(-30, 30))
        if kind == 'over':  return (e(big - 40, big), e(big - 40, big), e(big - 2, big))
        if kind == 'under': return (e(small, small + 40), e(small, small + 40), e(small, small + 2))
        if kind == 'exact-tiny':                           # powers of two: exact, below the normal range
            k = (-149, -100) if single else (-1074, -1000)
            return (pow2(R, k[0] // 2, k[1] // 2), pow2(R, k[0] // 2, k[1] // 2), pow2(R, k[0], k[1]))
        if kind == 'inexact': return (d2b(R.choice([1, -1]) / R.choice([3.0, 7.0, 10.0])), e(-3, 3), e(-3, 3))
        return (d2b(float(R.randint(-50, 50))), d2b(float(R.randint(1, 50))), d2b(float(R.randint(-50, 50))))
    want_of = {'invalid': FP_VE, 'zdiv': FP_ZE, 'over': FP_OE, 'under': FP_UE, 'exact-tiny': FP_UE,
               'inexact': FP_XE, 'plain': 0}
    for name, op, xo, use in FARITH:
        if name == 'fsel': continue
        single = op == 59 and name != 'fres'
        kinds = ['invalid', 'over', 'under', 'exact-tiny', 'inexact', 'plain']
        if name in ('fdiv', 'fdivs', 'fres', 'frsqrte'): kinds.append('zdiv')
        for i in range(70):
            kind = kinds[i % len(kinds)]
            c = Case(G); t, a, b, cc = (R.randint(0, 31) for _ in range(4))
            va, vb, vc = operands(kind, single or name == 'fres', use)
            if name in ('fdiv', 'fdivs') and kind in ('over', 'under'):
                vb = (dexp if not single else sexp)(R, *((-1022, -980) if kind == 'over' else (980, 1023))) \
                     if not single else sexp(R, *((-126, -100) if kind == 'over' else (100, 127)))
            if name in ('fdiv', 'fdivs') and kind == 'zdiv': va, vb = va, sgn(0)
            if name in ('fres', 'frsqrte'):                # one operand: frB
                vb = {'invalid': R.choice([SNAN, d2b(-2.0), NINF]) if name == 'frsqrte' else SNAN,
                      'zdiv': sgn(0), 'over': sexp(R, -149, -127) if name == 'fres' else dexp(R, -1022, -900),
                      'under': sexp(R, 127, 127) if name == 'fres' else dexp(R, 900, 1023),
                      'exact-tiny': pow2(R, 126, 127), 'inexact': d2b(3.0), 'plain': d2b(4.0)}[kind]
                if kind == 'over' and name == 'fres': vb = single_to_double_bits(R.randint(1, 0x7fffff) | (R.getrandbits(1) << 31))
                if kind == 'under' and name == 'fres': vb = sgn(d2b(2.0 ** R.randint(127, 200)))
            if name in ('fadd', 'fadds') and kind in ('over',): vc = va      # +big + +big
            vals = {'a': va, 'b': vb, 'c': vc}
            if name in ('fadd', 'fsub', 'fdiv', 'fadds', 'fsubs', 'fdivs'): vals['b'] = vb if kind != 'over' or name.startswith('fdiv') else (va if name.startswith('fadd') else va ^ (1 << 63))
            regs = {'a': a, 'b': b, 'c': cc}
            for k in use: c.f(regs[k], vals[k] if k in vals else G.double())
            if t in [regs[k] for k in use] and R.random() < 0.7:            # mostly a separate target...
                t = R.choice([x for x in range(32) if x not in [regs[k] for k in use]])
            if (K_FPR, t) not in c.ov: c.f(t, d2b(R.choice([123.0, -7.5, 1e300, 2.0 ** -1000])))   # ...holding a known value
            fpscr(c, want_of[kind])
            c.insns = [A(op, t, a if 'a' in use else 0, b if 'b' in use else 0, cc if 'c' in use else 0, xo, R.randint(0, 1))]
            if name in ('fres', 'frsqrte'): c.notes['impl'] = 'estimate: precision is implementation-specific'
            if single and kind in ('over', 'under') and name not in ('fres',):
                pass                                        # single operands: defined
            add(c, name)
    # frsp, fctiw, fctiwz
    for name, xo in [('frsp', 12), ('fctiw', 14), ('fctiwz', 15)]:
        for i in range(70):
            c = Case(G); t, b = R.randint(0, 31), R.randint(0, 31)
            while t == b: t = R.randint(0, 31)
            kind = ['invalid', 'over', 'under', 'exact-tiny', 'inexact', 'plain'][i % 6]
            if name == 'frsp':
                vb = {'invalid': SNAN | (R.getrandbits(1) << 63), 'over': dexp(R, 128, 318), 'under': dexp(R, -318, -127),
                      'exact-tiny': sexp(R, -126, -100) & ~0xffffffff | 0 if False else pow2(R, -149, -127),
                      'inexact': d2b(1 / 3.0), 'plain': d2b(0.5)}[kind]
            else:
                vb = {'invalid': R.choice([SNAN, QNAN, INF, NINF, d2b(3e9), d2b(-3e9)]), 'over': d2b(2147483647.5),
                      'under': d2b(-2147483648.75), 'exact-tiny': d2b(R.choice([0.5, -0.5, 1.5, 2.5])),
                      'inexact': d2b(R.uniform(-1e6, 1e6)), 'plain': d2b(float(R.randint(-9, 9)))}[kind]
            c.f(b, vb); c.f(t, d2b(R.choice([123.0, -7.5, 1e300])))
            v = fpscr(c, {'invalid': FP_VE, 'over': FP_OE if name == 'frsp' else FP_VE,
                          'under': FP_UE if name == 'frsp' else FP_VE, 'exact-tiny': FP_UE if name == 'frsp' else FP_XE,
                          'inexact': FP_XE, 'plain': 0}[kind])
            c.insns = [X(63, t, 0, b, xo, R.randint(0, 1))]
            if name.startswith('fctiw') and not (v & FP_VE and kind in ('invalid', 'over', 'under')):
                c.notes['undef'] = 'FRT high word and FPRF undefined'
            if name == 'frsp' and kind in ('over', 'under') and v & (FP_OE | FP_UE):
                ex = ((vb >> 52) & 0x7ff) - 1023
                if ex > 127 + 192 or ex < -126 - 192:
                    c.notes['undef'] = 'still out of single range after the 192 adjustment'
            add(c, name)
    # fcmpu, fcmpo with NaNs, VE on or off (VXVC only without VE for fcmpo of an SNaN)
    for name, xo in [('fcmpu', 0), ('fcmpo', 32)]:
        for i in range(30):
            c = Case(G); a, b = R.randint(0, 31), R.randint(0, 31)
            c.f(a, R.choice([SNAN, QNAN, d2b(1.0)])); c.f(b, R.choice([SNAN, QNAN, d2b(2.0)]))
            fpscr(c, FP_VE if i % 2 else 0)
            c.insns = [X(63, R.randint(0, 7) << 2, a, b, xo)]; add(c, name)

def vec_edge(G, add):
    """AltiVec edges the random 1.3 cases rarely reach: sums across elements
    whose partial sums overflow while the total does not (the G4 saturates
    once, at the end), fused vmaddfp/vnmsubfp where rounding the product
    first would differ, and every operand being the destination."""
    R = G.r
    names = {n: (f, x) for n, f, x in vtable()}
    def words(ws): return b"".join((w & 0xffffffff).to_bytes(4, "big") for w in ws)
    def halves(hs): return b"".join((h & 0xffff).to_bytes(2, "big") for h in hs)
    def case(name, vals, regs=None, vscr=VSCR_NJ):
        f, xo = names[name]; c = Case(G)
        n = len(vals) + 1
        r = regs or [R.randint(0, 31) for _ in range(n)]
        for reg, v in zip(r[1:], vals): c.v(reg, v)
        if vscr != VSCR_NJ: c.spec(K_VSCR, vscr)
        if f == 'F_VA': c.insns = [VA(r[0], r[1], r[2], r[3], xo)]
        else: c.insns = [VX(r[0], r[1], r[2], xo)]
        if name in ('vmaddfp', 'vnmsubfp'): c.notes['fused'] = 'multiply-add rounding per 74xx'
        add(c, name)
    M, m = 0x7fffffff, -0x80000000
    for _ in range(40):                                # vsumsws: 4 words of A + word 3 of B
        k = R.randint(1, 1000)
        a = R.choice([[M, M, -M, -M + k], [M, k, M, m], [m, m, M, M], [M, M, M, M], [m, m, m, m]])
        R.shuffle(a)
        case('vsumsws', [words(a), words([R.getrandbits(32) for _ in range(3)] + [R.choice([k, -k, M, m])])],
             vscr=VSCR_NJ | (VSCR_SAT if R.random() < 0.2 else 0))
    for _ in range(30):                                # vsum2sws: pairs
        a = [R.choice([M, m, M - 1, 7]) for _ in range(4)]
        case('vsum2sws', [words(a), words([0, R.choice([1, -1, M, m]), 0, R.choice([5, -5, M, m])])])
    for name, lim in [('vsum4shs', 0x7fff), ('vsum4sbs', 0x7f), ('vsum4ubs', 0xff)]:
        for _ in range(30):
            if name == 'vsum4shs': a = halves([R.choice([lim, -lim - 1, 1]) for _ in range(8)])
            else: a = bytes(R.choice([lim, 0x80, 1, 0xff]) for _ in range(16))
            case(name, [a, words([R.choice([M - 100, m + 100, M, m, 0]) for _ in range(4)])])
    for name in ('vmsumshs', 'vmsumuhs', 'vmsumshm', 'vmsumuhm', 'vmsummbm', 'vmsumubm'):
        for _ in range(25):
            h = [R.choice([0x7fff, 0x8000, 0xffff, 1, 0x4000]) for _ in range(8)]
            g = [R.choice([0x7fff, 0x8000, 0xffff, 2, 0x4001]) for _ in range(8)]
            cw = [R.choice([M, m, -1, 1, M - 0x3fff0001]) for _ in range(4)]
            case(name, [halves(h), halves(g), words(cw)])
    def single(x): return struct.unpack('>I', struct.pack('>f', x))[0]
    for name in ('vmaddfp', 'vnmsubfp'):
        for _ in range(40):                            # a*b needs 25+ bits; c cancels its top
            k1, k2 = R.randint(1, 2047), R.randint(1, 2047)
            e = R.randint(-20, 20)
            av = (1 + k1 * 2.0 ** -12) * 2.0 ** e; bv = 1 + k2 * 2.0 ** -12
            p = av * bv                                # exact in double (24+12 bits)
            cv = -struct.unpack('>f', struct.pack('>f', p))[0] + R.choice([0.0, 2.0 ** (e - 23), -(2.0 ** (e - 23))])
            if name == 'vnmsubfp': cv = -cv
            lanes = [(av, bv, cv)] + [(R.uniform(-4, 4), R.uniform(-4, 4), R.uniform(-4, 4)) for _ in range(3)]
            R.shuffle(lanes)
            A_, B_, C_ = (words([single(l[i]) for l in lanes]) for i in range(3))
            case(name, [A_, C_, B_])                    # vmaddfp vD,vA,vC,vB: vA*vC + vB
    for name in ('vperm', 'vsel', 'vmaddfp', 'vsldoi', 'vmrghw', 'vmrglb', 'vpkuhum', 'vupkhsb', 'vsl', 'vslo',
                 'vaddubs', 'vmulesh', 'vsumsws', 'vrlw', 'vmsumubm', 'vavgsh'):
        f, xo = names[name]
        for _ in range(6):                             # destination = every source
            r = R.randint(0, 31); c = Case(G)
            c.v(r, vec_int(G) if name != 'vmaddfp' else vec_float(G))
            if f == 'F_VA': c.insns = [VA(r, r, r, R.randint(0, 15) if name == 'vsldoi' else r, xo)]
            elif name == 'vupkhsb': c.insns = [VX(r, 0, r, xo)]
            else: c.insns = [VX(r, r, r, xo)]
            if name in ('vsl',): c.notes['undef'] = 'shift counts differ between bytes: result undefined'
            add(c, name)

GROUPS = [('int-alu', int_alu, 0), ('int-ldst', int_ldst, 0), ('fpu-arith', fpu_arith, 0), ('fpu-misc', fpu_misc, 0),
          ('fpu-ldst', fpu_ldst, 0), ('vec-int', None, 1), ('vec-perm', None, 1), ('vec-float', None, 1),
          ('vec-ldst', vec_ldst, 1), ('vec-java', None, 3),
          ('vec-round', vec_round, 1), ('estimates', estimates, 1),
          ('estimates2', estimates2, 1), ('fpscr-seq', fpscr_seq, 0), ('cr-logic', cr_logic, 0),
          ('branch', branches, 0), ('string', strings, 0),
          ('vec-edge', vec_edge, 1), ('fpu-enabled', fpu_enabled, 2)]	# 1.4; enabled FP exceptions last

def encode(c):
    out = bytearray([len(c.insns), len(c.ov)])
    for w in c.insns: out += w.to_bytes(4, "big")
    for (k, i), v in sorted(c.ov.items()):
        out += bytes([k, i])
        if k == K_GPR or k in (K_CR, K_XER, K_LR, K_CTR, K_FPSCR, K_VSCR): out += v.to_bytes(4, "big")
        elif k == K_FPR: out += v.to_bytes(8, "big")
        else: out += bytes(v)
    return bytes(out)

def main(outdir):
    blob = bytearray(); groups = []; meta = []
    for gname, fn, flags in GROUPS:
        G = Gen(zlib.crc32(gname.encode()))
        start, off, n0 = len(meta), len(blob), len(meta)
        def add(c, name):
            assert 1 <= len(c.insns) <= 4 and len(c.ov) < 256
            blob.extend(encode(c))
            meta.append({'id': len(meta), 'g': gname, 'op': name, 'insns': c.insns,
                         'ov': [[k, i, (v.hex() if isinstance(v, (bytes, bytearray)) else v)] for (k, i), v in sorted(c.ov.items())],
                         'notes': c.notes})
        if fn: fn(G, add)
        else: vec_groups(G, add, gname)
        groups.append((gname, off, len(meta) - n0, flags))
    with open(os.path.join(outdir, "cases_data.c"), "w") as f:
        f.write("/* cases_data.c - generated by gen_cases.py, do not edit */\n#include \"probe_core.h\"\n")
        f.write(f"const unsigned char probe_blob[{len(blob)}] = {{\n")
        for i in range(0, len(blob), 24):
            f.write(",".join(str(b) for b in blob[i:i + 24]) + ",\n")
        f.write("};\nconst ProbeGroup probe_groups[] = {\n")
        for gname, off, n, flags in groups:
            f.write(f'  {{"{gname}", {off}L, {n}L, {flags}}},\n')
        f.write(f"}};\nconst int probe_ngroups = {len(groups)};\nconst long probe_ncases = {len(meta)}L;\n")
    json.dump({'groups': groups, 'cases': meta}, open(os.path.join(outdir, "cases.json"), "w"))
    for gname, off, n, flags in groups: print(f"{gname:10s} {n:6d} cases")
    print(f"total {len(meta)} cases, blob {len(blob)} bytes")

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else ".")
