Third test release. Everything from 0.1.1, plus:

**Intel Macs and Linux: the JIT now gives a real G4's results too.** Its old fast code got some floating-point and AltiVec answers wrong (multiply-add, NaN, rounding, single-precision loads); those instructions now run the exact code. Checked with ShapeShift Probe through the JIT: identical to the exact interpreter on all 17,464 tests. Speed: unchanged for normal programs; pure floating-point loops run at about half the speed of the old (inexact) code. The setting `jitfastfpu true` in the settings file brings the old behaviour back.

**Downloads**
- **macOS 12 or later**, Apple silicon and Intel: `ShapeShiftShaver-0.1.2-macOS.zip`. First launch: double-click, then System Settings > Privacy & Security > Open Anyway (the app is not notarized by Apple).
- **Linux x86_64** (Debian 13, Q4OS): `sh ShapeShiftShaver-0.1.2-linux-x86_64.run` installs or updates it, menu entry and desktop icon, no sudo.
- **Windows 10/11, 64-bit: UNTESTED** when present: built automatically, nobody has tried it on Windows yet. It runs the exact interpreter (no JIT), so it is accurate but slower. Reports welcome.
- **ShapeShift Probe 1.2**: the Mac OS test app (17,464 processor tests).

Tip for Apple silicon: Finder > Get Info on ShapeShiftShaver > "Open using Rosetta" runs its Intel version, JIT included, so both can be tested on one Mac.

You need your own Mac OS ROM and disk image. ShapeShiftShaver keeps its own settings and PRAM; it never touches SheepShaver's.
