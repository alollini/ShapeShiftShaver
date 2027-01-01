ShapeShift Probe - the G4's results, and the gate before a publication
======================================================================

What it is
  21,684 tests of 1 to 4 PowerPC instructions, and what real G4s answered
  (results/). They are run on ShapeShiftShaver's processor core on this
  computer (tools/kprobe), before each publication: one wrong value, and
  nothing is published.
  integer, FPU (all rounding modes, sticky flags, rounding-mode idioms such
  as mtfsb1 + fctiw), AltiVec (incl. vD = vA/vB aliasing), loads/stores,
  condition-register logic, branches and loops, string loads/stores (1.3),
  AltiVec edges and the FPU with its exceptions enabled (1.4: vec-edge,
  fpu-enabled; fpenabled_check.py checks the latter against the books).

The Mac OS 9 program is no longer here (Alex, 1 Jan 2027)
  GaiaBench, in alollini/classic-mac-tools, runs the same cases in Mac OS 9
  and writes them in its log, from "# ShapeShift Probe" to "# done": that part
  is what compare.py reads. The old program: git show 155f7c17:tools/probe/.
  GaiaBench has copies of probe_core.*, runner_code.h, gen_cases.py and
  ppcenc.py: they are changed here only, then asked through docs/threads.txt.

Files
  gen_cases.py   cases (deterministic, seeded; CRC printed in each result)
  ppcenc.py      encoders + edge-case values (frozen copy)
  gen_runner.py  the runner: loads a full CPU state, runs the 4-word slot,
                 stores the state, restores the caller (ABI-safe)
  probe_core.c   portable engine (Mac OS and Linux)
  sim_test.py    runs the real engine + runner in Unicorn (QEMU 7447A):
                 checks every case runs and the caller state survives
  compare.py     compare result files (first = reference, usually the G4)

Result line
  <id> <first insn> cr= xer= fs=<FPSCR> [vs=<VSCR>] then only what changed:
  rN= fN= vN= m<row>= (16 memory bytes) lr= ctr= r30=+<delta> (update forms)

Build: tools/kprobe/build.sh makes the cases and runs them. By hand:
  python3 gen_runner.py .        (needs binutils-powerpc-linux-gnu)
  python3 gen_cases.py .
  python3 sim_test.py vec        (optional check, needs python3-unicorn)

Registers: r1 (stack), r30 (data pointer), r31 (state pointer) are never
test destinations. FPSCR enable bits are never set (no traps). The AltiVec
Java-mode group (vec-java, denormals with NJ = 0) runs last: if a system
traps there, all earlier results are already on disk.
