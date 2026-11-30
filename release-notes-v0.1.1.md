Second test release. **If you use 0.1 on an Intel Mac or on Linux, replace it with 0.1.1**: in 0.1 the Intel just-in-time compiler could crash after floating-point code (an internal layout mistake, fixed here). Apple silicon was not affected.

**Downloads**
- **macOS 12 or later**, Apple silicon and Intel: `ShapeShiftShaver-0.1.1-macOS.zip`. First launch: System Settings > Privacy & Security > Open Anyway.
- **Linux x86_64** (Debian 13, Q4OS): `sh ShapeShiftShaver-0.1.1-linux-x86_64.run` installs it with a menu entry and a desktop icon, no sudo (`--uninstall` removes it). It replaces 0.1.
- **ShapeShift Probe 1.2**: the Mac OS test app, now 17,464 processor tests (the first 16,200 are the same as before).

**What changed since 0.1**, checked against a real Mac mini G4 (7447A):
- Processor emulator: wrong results 137 -> **0** of the 16,200 tests, on Apple silicon and on Intel/Linux alike (both now give exactly the same answers). NaN results, AltiVec non-Java mode (denormals), AltiVec rounding, fctiw rounding, and the values the G4 gives where the PowerPC books leave the result free.
- Intel/Linux note: the just-in-time compiler still does part of the floating-point work with its old code (next step). The probe on Intel may still show a few FPU differences; turning the JIT off in the settings gives the exact results, more slowly.
- Disks: drives formatted by newer Macs (GPT) show their HFS+ partition to Mac OS 9. A real drive is written only if it is safe (a clean HFS or HFS+ volume with an empty journal); otherwise it is shown read-only with a message. Disk image files are not affected.
- Settings for a fresh install now work out of the box: 256 MB, 1024x768 window, dynamic refresh, network on (slirp), raw keyboard codes (right for any keyboard layout; a corrected keycodes file is included, the old one mixed up keys on macOS and Linux), CD-ROM polling off. Existing settings are kept.
- Fixed a crash in the network interrupt when Mac OS (Open Transport) had just closed the network driver.
- Version 0.1.1 in the About box and in Get Info.

You need your own Mac OS ROM and disk image. ShapeShiftShaver keeps its own settings and PRAM; it never touches SheepShaver's.
