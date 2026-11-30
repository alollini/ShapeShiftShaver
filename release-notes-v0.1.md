First test release of ShapeShiftShaver: Mac OS 9.0.4 on today's Macs and on Linux, aiming at the accuracy of a real PowerPC G4.

**Downloads**
- **Linux x86_64** (Debian 13, Q4OS): `ShapeShiftShaver-0.1-linux-x86_64.run`. Install with menu entry and desktop icon, no sudo:
  `sh ShapeShiftShaver-0.1-linux-x86_64.run` (remove: `sh ShapeShiftShaver-0.1-linux-x86_64.run --uninstall`)
- **macOS 12 or later**, Apple Silicon and Intel: `ShapeShiftShaver-0.1-macOS.zip` (added from the M4 build). First launch: System Settings > Privacy & Security > Open Anyway.
- **ShapeShift Probe 1.1**: the Mac OS test app (16,200 processor tests) used to compare with a real G4.

You need your own Mac OS ROM and disk image. ShapeShiftShaver keeps its own settings and PRAM; it never touches SheepShaver's.

**Changes from SheepShaver 2.5 (kanjitalk755)**, checked against a real Mac mini G4 (7447A): wrong results 516 -> 137 of 16,200 tests.
- AltiVec: correct results when the destination register is also a source (vperm, merge, pack, unpack...).
- FPU: rounding-mode changes (mtfsb1, mtfsfi), fused multiply-add, fres/frsqrte, lfs/stfs special values, arm64 and x86 host differences.
- Code changed inside an already-run routine now runs (self-modifying code).
- Own name, settings, PRAM file and bundle id; version 0.1.
