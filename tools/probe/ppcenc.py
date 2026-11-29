"""ppcenc.py - PowerPC encoders and edge-case value generators (from the
difftest tools), frozen here so the probe's case list never changes."""
import random, struct

def D(op, rt, ra, imm):            return (op << 26) | (rt << 21) | (ra << 16) | (imm & 0xffff)
def X(op, rt, ra, rb, xo, rc=0):   return (op << 26) | (rt << 21) | (ra << 16) | (rb << 11) | (xo << 1) | rc
def XO(rt, ra, rb, oe, xo, rc):    return (31 << 26) | (rt << 21) | (ra << 16) | (rb << 11) | (oe << 10) | (xo << 1) | rc
def M(op, rs, ra, sh, mb, me, rc): return (op << 26) | (rs << 21) | (ra << 16) | (sh << 11) | (mb << 6) | (me << 1) | rc
def A(op, t, a, b, c, xo, rc):     return (op << 26) | (t << 21) | (a << 16) | (b << 11) | (c << 6) | (xo << 1) | rc
def XL(t, a, b, xo):               return (19 << 26) | (t << 21) | (a << 16) | (b << 11) | (xo << 1)
def SPR(n):                        return ((n & 0x1f) << 5) | ((n >> 5) & 0x1f)

def d2b(x):  return struct.unpack('>Q', struct.pack('>d', x))[0]
def b2d(b):  return struct.unpack('>d', struct.pack('>Q', b))[0]

def single_to_double_bits(w):
    """Architected lfs conversion (Book I): exact, NaN payload kept, SNaN stays SNaN."""
    sign = (w >> 31) & 1
    exp = (w >> 23) & 0xff
    frac = w & 0x7fffff
    if exp == 0xff:                       # inf / NaN: bit selection
        return (sign << 63) | (0x7ff << 52) | (frac << 29)
    if exp == 0 and frac == 0:
        return sign << 63
    if exp == 0:                          # denormal single -> normal double
        e = -126
        while not (frac & 0x800000):
            frac <<= 1
            e -= 1
        frac &= 0x7fffff
        return (sign << 63) | ((e + 1023) << 52) | (frac << 29)
    return (sign << 63) | ((exp - 127 + 1023) << 52) | (frac << 29)


class Gen:
    """Random operands biased towards edge cases."""
    SPECIAL32 = [0, 1, 2, 3, 0x7fffffff, 0x80000000, 0xffffffff, 0xfffffffe, 0x80000001,
                 0x7ffffffe, 0xffff, 0xffff0000, 0x8000, 0xffff8000, 0x7fff, 0x10000, 31, 32, 33, 63, 64]

    def __init__(self, seed):
        self.r = random.Random(seed)

    def u32(self):
        r = self.r.random()
        if r < 0.25: return self.r.choice(self.SPECIAL32)
        if r < 0.45: return self.r.randint(-300, 300) & 0xffffffff
        return self.r.getrandbits(32)

    def single_bits(self):
        r = self.r.random()
        if r < 0.10: return self.r.choice([0, 0x80000000, 0x7f800000, 0xff800000,
                                            0x3f800000, 0xbf800000, 0x7fc00000])
        if r < 0.18: return (self.r.getrandbits(1) << 31) | self.r.randint(1, 0x7fffff)        # denormal
        if r < 0.24: return (self.r.getrandbits(1) << 31) | 0x7f800000 | self.r.randint(1, 0x3fffff)  # SNaN
        if r < 0.28: return (self.r.getrandbits(1) << 31) | 0x7fc00000 | self.r.getrandbits(22)      # QNaN
        if r < 0.55:                                                                       # moderate range
            return (self.r.getrandbits(1) << 31) | (self.r.randint(100, 154) << 23) | self.r.getrandbits(23)
        return self.r.getrandbits(32)

    def single_rep(self):
        return single_to_double_bits(self.single_bits())

    def double(self):
        r = self.r.random()
        R = self.r
        if r < 0.08: return R.choice([0, 1 << 63, 0x7ff0000000000000, 0xfff0000000000000,
                                       d2b(1.0), d2b(-1.0), d2b(0.5), d2b(-0.5), d2b(2.0), d2b(255.0)])
        if r < 0.14: return (R.getrandbits(1) << 63) | R.randint(1, (1 << 52) - 1)               # denormal
        if r < 0.19: return (R.getrandbits(1) << 63) | (0x7ff << 52) | R.randint(1, (1 << 51) - 1)  # SNaN
        if r < 0.23: return (R.getrandbits(1) << 63) | (0x7ff << 52) | (1 << 51) | R.getrandbits(51)  # QNaN
        if r < 0.33:                                       # near the int32 limits, halves
            base = R.choice([2147483647, 2147483648, -2147483648, -2147483649, 0, 255, -1])
            return d2b(base + R.choice([0.0, 0.5, -0.5, 0.25, 0.75, 0.4999999999, 1e-9, -1e-9]))
        if r < 0.45: return d2b(R.randint(-100000, 100000) + R.choice([0, 0.5, 0.25, 0.125, 1 / 3.0]))
        if r < 0.55: return self.single_rep()
        if r < 0.75:                                       # moderate exponent range
            return (R.getrandbits(1) << 63) | (R.randint(900, 1150) << 52) | R.getrandbits(52)
        return R.getrandbits(64)

