ShapeShift Probe - hardware oracle for ShapeShiftShaver
=======================================================

What it is
  A classic Mac OS application (PowerPC, Mac OS 8.6 to 9.2.2) that runs the
  same 21,684 tests (1 to 4 instructions) everywhere and writes what changed:
  integer, FPU (all rounding modes, sticky flags, rounding-mode idioms such
  as mtfsb1 + fctiw), AltiVec (incl. vD = vA/vB aliasing), loads/stores,
  condition-register logic, branches and loops, string loads/stores (1.3),
  AltiVec edges and the FPU with its exceptions enabled (1.4: vec-edge,
  fpu-enabled; fpenabled_check.py checks the latter against the books),
  plus a BlockMoveData test (overlaps, all alignments) and a speed test.
  Run on the real G4, then in ShapeShiftShaver on each host: compare.py
  shows where the emulator differs from the hardware.

Files
  gen_cases.py   cases (deterministic, seeded; CRC printed in each result)
  ppcenc.py      encoders + edge-case values (frozen copy)
  gen_runner.py  the runner: loads a full CPU state, runs the 4-word slot,
                 stores the state, restores the caller (ABI-safe)
  probe_core.c   portable engine (Mac OS and Linux)
  probe_mac.c    Mac OS main: Gestalt, files, BlockMoveData, speed
  sim_test.py    runs the real engine + runner in Unicorn (QEMU 7447A):
                 checks every case runs and the caller state survives
  compare.py     compare result files (first = reference, usually the G4)

Result line
  <id> <first insn> cr= xer= fs=<FPSCR> [vs=<VSCR>] then only what changed:
  rN= fN= vN= m<row>= (16 memory bytes) lr= ctr= r30=+<delta> (update forms)

Build: GitHub does it for every release (.github/workflows/build.yml, job
probe-app, official Retro68 container ghcr.io/autc04/retro68); the zip
holds ShapeShiftProbe.bin, ShapeShiftProbe.dsk and readme-mac.txt.
By hand (Linux, Retro68 PowerPC toolchain, no 68k/Carbon needed)
  python3 gen_runner.py .        (needs binutils-powerpc-linux-gnu)
  python3 gen_cases.py .
  python3 sim_test.py vec        (optional check, needs python3-unicorn)
  mkdir build && cd build
  cmake .. -DCMAKE_TOOLCHAIN_FILE=<retro68>/build/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
  make    ->  ShapeShiftProbe.bin (MacBinary) and ShapeShiftProbe.dsk

Registers: r1 (stack), r30 (data pointer), r31 (state pointer) are never
test destinations. FPSCR enable bits are never set (no traps). The AltiVec
Java-mode group (vec-java, denormals with NJ = 0) runs last: if a system
traps there, all earlier results are already on disk.
