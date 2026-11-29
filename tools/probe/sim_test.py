#!/usr/bin/env python3
"""sim_test.py - check ShapeShift Probe's engine and runner before a real Mac runs it.

Runs the real C engine (probe_core.c + cases_data.c, built as a shared
library) with an exec backend that executes the real runner code in Unicorn
(QEMU's PowerPC 7447A core). An outer PowerPC harness loads random
"caller" state, calls the runner, and stores what the runner hands back:
the ABI-preserved registers must come back unchanged.
Usage: sim_test.py [vec|scl] [outfile]
"""
import ctypes, os, random, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_runner as GR
from unicorn import Uc, UC_ARCH_PPC, UC_MODE_PPC32, UC_MODE_BIG_ENDIAN
from unicorn import ppc_const as P

HERE = os.path.dirname(os.path.abspath(__file__))
VEC = (sys.argv[1] if len(sys.argv) > 1 else "vec") == "vec"
OUTF = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "sim-result.txt")

CODE, CTX, AREA, STACK = 0x10000, 0x20000, 0x30000, 0x7ff00
# outer area layout: IN at 0, OUT at 1024
G2, G13, CRo, VRS, FPS, F, VS, V, R1 = 0, 4, 80, 84, 88, 96, 352, 368, 900

def outer(vec):
    a = ["outer:", "stwu 1,-64(1)", "stw 4,32(1)"]
    e = a.append
    if vec:
        e(f"li 5,{VS}"); e("lvx 0,4,5"); e("mtvscr 0")
        for i in range(32): e(f"li 5,{V + 16 * i}"); e(f"lvx {i},4,5")
        e(f"lwz 5,{VRS}(4)"); e("mtspr 256,5")
    e(f"lfd 0,{FPS}(4)"); e("mtfsf 0xff,0")
    for i in range(32): e(f"lfd {i},{F + 8 * i}(4)")
    e(f"lwz 5,{CRo}(4)"); e("mtcrf 0xff,5")
    e(f"lwz 2,{G2}(4)"); e(f"lmw 13,{G13}(4)")
    e("bl runner")
    e("lwz 4,32(1)")
    o = 1024
    e(f"stmw 13,{o + G13}(4)"); e(f"stw 2,{o + G2}(4)"); e(f"stw 1,{o + R1}(4)")
    e("mfcr 5"); e(f"stw 5,{o + CRo}(4)")
    for i in range(32): e(f"stfd {i},{o + F + 8 * i}(4)")
    e("mffs 0"); e(f"stfd 0,{o + FPS}(4)")
    if vec:
        for i in range(32): e(f"li 5,{o + V + 16 * i}"); e(f"stvx {i},4,5")
        e("mfvscr 0"); e(f"li 5,{o + VS}"); e("stvx 0,4,5")
        e("mfspr 5,256"); e(f"stw 5,{o + VRS}(4)")
    e("addi 1,1,64")
    e("done:"); e("b done")
    return a

def main():
    lib = os.path.join(HERE, "libprobe.so")
    subprocess.check_call(["gcc", "-O2", "-shared", "-fPIC", "-o", lib,
                           os.path.join(HERE, "probe_core.c"), os.path.join(HERE, "cases_data.c")])
    L = ctypes.CDLL(lib)
    code, syms = GR.assemble(outer(VEC) + GR.runner(VEC))
    slot = CODE + syms["slot"]
    done = CODE + syms["done"]

    mu = Uc(UC_ARCH_PPC, UC_MODE_PPC32 | UC_MODE_BIG_ENDIAN)
    mu.ctl_set_cpu_model(P.UC_CPU_PPC32_7447A_V1_2)
    for base in (CODE, CTX, AREA): mu.mem_map(base, 0x10000)
    mu.mem_map(0x70000, 0x10000)
    mu.mem_write(CODE, code)
    rnd = random.Random(1)
    stats = {"cases": 0, "bad": 0, "msgs": []}

    def exec_cb(user, ctxp, insns, n):
        words = [insns[i] & 0xffffffff for i in range(n)] + [0x60000000] * (GR.SLOT_WORDS - n)
        mu.mem_write(slot, b"".join(struct.pack(">I", w) for w in words))
        mu.ctl_remove_cache(slot, slot + 16)
        mu.mem_write(CTX, ctypes.string_at(ctxp, GR.CTX_SIZE))
        # random caller state (ABI-preserved parts must survive)
        area = bytearray(2048)
        g = [rnd.getrandbits(32) for _ in range(20)]
        struct.pack_into(">I", area, G2, g[0])
        for i in range(19): struct.pack_into(">I", area, G13 + 4 * i, g[1 + i])
        cr = rnd.getrandbits(32); struct.pack_into(">I", area, CRo, cr)
        vrs = rnd.getrandbits(32); struct.pack_into(">I", area, VRS, vrs)
        fps = rnd.randint(0, 3) | (rnd.getrandbits(1) << 2)   # RN + NI, no sticky
        struct.pack_into(">Q", area, FPS, fps)
        fr = [rnd.getrandbits(64) for _ in range(32)]
        for i in range(32): struct.pack_into(">Q", area, F + 8 * i, fr[i])
        vscr = rnd.choice([0, 0x10000]); struct.pack_into(">I", area, VS + 12, vscr)
        vr = [rnd.getrandbits(128) for _ in range(32)]
        for i in range(32): area[V + 16 * i:V + 16 * i + 16] = vr[i].to_bytes(16, "big")
        mu.mem_write(AREA, bytes(area))
        mu.reg_write(P.UC_PPC_REG_MSR, mu.reg_read(P.UC_PPC_REG_MSR) | 0x2000 | (0x02000000 if VEC else 0))
        mu.reg_write(P.UC_PPC_REG_1, STACK); mu.reg_write(P.UC_PPC_REG_3, CTX); mu.reg_write(P.UC_PPC_REG_4, AREA)
        try:
            mu.emu_start(CODE, done, count=20000)
        except Exception as ex:
            stats["bad"] += 1; stats["msgs"].append(f"case {stats['cases']}: {ex}")
        pc = mu.reg_read(P.UC_PPC_REG_PC)
        out = mu.mem_read(AREA + 1024, 1024)
        bad = []
        if pc != done: bad.append(f"stopped at {pc:#x}")
        rg = struct.unpack_from(">20I", out, 0)
        if struct.unpack_from(">I", out, G2)[0] != g[0]: bad.append("r2")
        for i in range(19):
            if struct.unpack_from(">I", out, G13 + 4 * i)[0] != g[1 + i]: bad.append(f"r{13 + i}")
        if struct.unpack_from(">I", out, R1)[0] != STACK - 64: bad.append("r1")
        if struct.unpack_from(">I", out, CRo)[0] != cr: bad.append("cr")
        if struct.unpack_from(">Q", out, FPS)[0] & 0xffffffff != fps: bad.append("fpscr")
        for i in range(14, 32):
            if struct.unpack_from(">Q", out, F + 8 * i)[0] != fr[i]: bad.append(f"f{i}")
        if VEC:
            if struct.unpack_from(">I", out, VRS)[0] != vrs: bad.append("vrsave")
            if struct.unpack_from(">I", out, VS + 12)[0] != vscr: bad.append("vscr")
            for i in range(20, 32):
                if int.from_bytes(out[V + 16 * i:V + 16 * i + 16], "big") != vr[i]: bad.append(f"v{i}")
        if bad:
            stats["bad"] += 1
            if len(stats["msgs"]) < 10: stats["msgs"].append(f"case {stats['cases']}: " + " ".join(bad))
        ctypes.memmove(ctxp, bytes(mu.mem_read(CTX, GR.CTX_SIZE)), GR.CTX_SIZE)
        stats["cases"] += 1

    EXEC = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong), ctypes.c_int)
    OUT = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_long)
    class Env(ctypes.Structure):
        _fields_ = [("exec", EXEC), ("out", OUT), ("user", ctypes.c_void_p), ("vec", ctypes.c_int), ("eol", ctypes.c_char_p)]
    chunks = []
    def out_cb(user, s, n): chunks.append(ctypes.string_at(s, n))
    env = Env(EXEC(exec_cb), OUT(out_cb), None, 1 if VEC else 0, b"\n")
    ctxbuf = ctypes.create_string_buffer(GR.CTX_SIZE + 64)
    ctx = (ctypes.addressof(ctxbuf) + 31) & ~31
    L.probe_init()
    L.probe_run_group.restype = ctypes.c_long
    ngroups = ctypes.c_int.in_dll(L, "probe_ngroups").value
    with open(OUTF, "wb") as f:
        f.write(b"# ShapeShift Probe simulator run (Unicorn 7447A)\n")
        for gi in range(ngroups):
            chunks.clear()
            n = L.probe_run_group(ctypes.byref(env), gi, ctypes.c_void_p(ctx))
            f.write(b"## group %d n=%d\n" % (gi, n)); f.write(b"".join(chunks))
            print(f"group {gi}: {n} cases, runner problems so far: {stats['bad']}", flush=True)
    print(f"cases {stats['cases']}, runner ABI problems {stats['bad']}")
    for m in stats["msgs"]: print("  ", m)
    return 1 if stats["bad"] else 0

if __name__ == "__main__":
    sys.exit(main())
