# ShapeShiftShaver

Runs Mac OS 9.0.4 on today's Macs (Apple Silicon and Intel) and on Linux,
aiming at the accuracy of a real PowerPC G4. A SheepShaver fork; the name
joins the Amiga's ShapeShifter and SheepShaver.

## Download

Ready-to-run builds are under **Releases** (right side of this page).

- **macOS 12 or later, Apple Silicon and Intel:** `ShapeShiftShaver-<version>-macOS.zip`.
  Unzip, move ShapeShiftShaver.app with the Finder to Applications (or where
  the previous version was). Opened where it was unzipped, macOS runs it from
  a hidden copy that cannot see the ROM and disk next to it. First launch:
  System Settings > Privacy & Security > Open Anyway (not notarized). If that
  does not stick (app in a Dropbox folder or on another disk), one Terminal
  line removes the "downloaded" mark (no sudo; your own file):
  `xattr -dr com.apple.quarantine /path/to/ShapeShiftShaver.app`
  On Apple silicon, open it normally (native): under Rosetta the JIT's
  generated code is translated a second time, which made boot and the
  user interface slower before 0.1.6 (measured by hand: 28.5 s boot vs
  13.5 s native, window dragging at 5-10 fps vs 60).
- **Linux x86_64 (Debian 13, Q4OS):** `ShapeShiftShaver-<version>-linux-x86_64.run`.
  One command installs it with a menu entry and a desktop icon (no sudo):
  `sh ShapeShiftShaver-<version>-linux-x86_64.run` (add `--uninstall` to remove it)
- **Windows 10/11, 64-bit: UNTESTED.** `ShapeShiftShaver-<version>-windows-x64-UNTESTED.zip`,
  built automatically; nobody has tried it on Windows yet. See README-UNTESTED.txt inside.

**Windows tester wanted.** If you run Windows 10/11 (64-bit) and have a Mac OS 9
ROM and disk image: start ShapeShiftShaver, copy `ShapeShiftProbe` (also in
Releases) into the virtual Mac, run it, and attach the result file it writes
to a new issue here (title: "Windows probe"). Even "it does not start" helps.
One run tells whether the Windows build computes exactly like a real G4.

Every release is built by GitHub from the same source for all three systems,
after the processor test (ShapeShift Probe against a real G4) has passed.

You need your own Mac OS ROM file and Mac OS disk image (not included).
ShapeShiftShaver keeps its own settings and PRAM, so it can run next to
SheepShaver without touching SheepShaver's.

## What is different from SheepShaver

Checked against a real Mac mini G4 (PowerPC 7447A) with ShapeShift Probe,
17,464 processor tests (`tools/probe`): wrong results went from 516 to 0
(0.1.1, processor emulator; 0.1.2: also through the Intel JIT, which now sends the
instructions its old fast code got wrong to the exact code). Since 0.1.3:
the estimate instructions (fres, frsqrte, vrefp, vrsqrtefp) give the G4's own
bits, and the FPU status flags (FPSCR) match the G4 on every test, the same on
Apple silicon and Intel.
- AltiVec: correct results when the destination register is also a source;
  NaN, denormal (non-Java mode) and rounding behaviour of the G4.
- FPU: rounding-mode changes, fused multiply-add, NaN results, fres/frsqrte,
  lfs/stfs special values, fctiw; the same results on Apple silicon and Intel.
- Code changed inside an already-run routine now runs (self-modifying code).
- Drives formatted by Intel/Apple silicon Macs (GPT): their HFS+ partition is
  shown to Mac OS 9. A real drive is written only if it is safe (clean HFS or
  HFS+ volume, empty journal), else shown read-only with a message.
- FPU in the Intel JIT (Intel Macs, Linux, Apple silicon under Rosetta):
  fadd, fsub, fmul, fdiv run as host code, still exact (0.1.5).
- Tiered JIT (0.1.6): code is interpreted until it has run 50 times, then
  compiled. Compiling costs about 30 runs, and most of boot and of the
  user interface runs only a few times: the old JIT compiled it anyway.
- Profiler: `profile true` in the settings file writes where the time goes
  (68k code, FPU, AltiVec, disk/network...) to ShapeShiftShaver-profile-*.txt.
- Own identity (name, settings, bundle id; on Windows too), version 0.1.6.
- Windows: files pass through the folder UNIX next to ShapeShiftShaver.exe
  (a disk named UNIX on the Mac desktop); only that folder is shared.
- Compact copy of a disk image (free space zeroed) for small backups; see below.

## Smaller backups of a disk image

Mac OS only marks a deleted file's space as free, so a .dsk keeps the old
bytes and its zip grows. With the virtual Mac shut down:

    ShapeShiftShaver --compact-disk /path/to/MacOS9.dsk

(on macOS: `/Applications/ShapeShiftShaver.app/Contents/MacOS/ShapeShiftShaver`)
writes `MacOS9-compact.dsk` with the free space zeroed; its zip is about as
small as a fresh disk's. The original is never changed, nothing on the disk
moves, and the copy is checked against the original before the tool says OK.
HFS and HFS+ volumes, with or without a partition map.

SheepShaver and Basilisk II are by Christian Bauer, Marc Hellwig, Gwenole
Beauchesne and contributors; maintained by kanjitalk755. GPL v2.

Thanks to everyone this work stands on: Christian Bauer and Marc Hellwig
(Basilisk II, SheepShaver), Gwenole Beauchesne (the PowerPC core and its
JIT), kanjitalk755 (who maintains the macemu tree this is built from),
Alexei Svitkine, Wells Riley, lucaji, Florian Piesche, ysh86 and every
macemu contributor, Carl Bjorkman (carbjo) and Sierra Burkhart (PocketShaver:
arm64 JIT, Metal acceleration, AltiVec fixes), and the Emaculation community.

ShapeShiftShaver does not compete with them. It adds a hardware test
(ShapeShift Probe, checked against a real G4) and the fixes it finds; those
fixes are offered back to macemu and PocketShaver, and ready-to-run builds
are shared here for anyone who does not want to build.

The original README follows.

---

#### BasiliskII
```
macOS     x86_64 JIT / arm64 non-JIT
Linux x86 x86_64 JIT / arm64 non-JIT
MinGW x86        JIT
```
#### SheepShaver
```
macOS     x86_64 JIT / arm64 non-JIT
Linux x86 x86_64 JIT / arm64 non-JIT
MinGW x86        JIT
```
### How To Build
These builds need to be installed SDL2.0.14+ framework/library.

https://www.libsdl.org
#### BasiliskII
##### macOS
preparation:

Download gmp-6.2.1.tar.xz from https://gmplib.org.
```
$ cd ~/Downloads
$ tar xf gmp-6.2.1.tar.xz
$ cd gmp-6.2.1
$ ./configure --disable-shared
$ make
$ make check
$ sudo make install
```
Download mpfr-4.2.0.tar.xz from https://www.mpfr.org.
```
$ cd ~/Downloads
$ tar xf mpfr-4.2.0.tar.xz
$ cd mpfr-4.2.0
$ ./configure --disable-shared
$ make
$ make check
$ sudo make install
```
On an Intel Mac, the libraries should be cross-built.  
Change the `configure` command for both GMP and MPFR as follows, and ignore the `make check` command:
```
$ CFLAGS="-arch arm64" CXXFLAGS="$CFLAGS" ./configure -host=aarch64-apple-darwin --disable-shared 
```
(from https://github.com/kanjitalk755/macemu/pull/96)

about changing Deployment Target:  
If you build with an older version of Xcode, you can change Deployment Target to the minimum it supports or 10.7, whichever is greater.

build:
```
$ cd macemu/BasiliskII/src/MacOSX
$ xcodebuild build -project BasiliskII.xcodeproj -configuration Release
```

##### Linux
preparation (arm64 only): Install GMP and MPFR.
```
$ cd macemu/BasiliskII/src/Unix
$ ./autogen.sh
$ make
```
##### MinGW32/MSYS2
preparation:
```
$ pacman -S base-devel mingw-w64-i686-toolchain autoconf automake mingw-w64-i686-SDL2
```
note: MinGW32 dropped GTK2 package.
See msys2/MINGW-packages#24490

build (from a mingw32.exe prompt):
```
$ cd macemu/BasiliskII/src/Windows
$ ../Unix/autogen.sh
$ make
```
#### SheepShaver
##### macOS
about changing Deployment Target: see BasiliskII
```
$ cd macemu/SheepShaver/src/MacOSX
$ xcodebuild build -project SheepShaver_Xcode8.xcodeproj -configuration Release
```

##### Linux
```
$ cd macemu/SheepShaver/src/Unix
$ ./autogen.sh
$ make
```
For Raspberry Pi:
https://github.com/vaccinemedia/macemu

##### MinGW32/MSYS2
preparation: same as BasiliskII  
  
build (from a mingw32.exe prompt):
```
$ cd macemu/SheepShaver
$ make links
$ cd src/Windows
$ ../Unix/autogen.sh
$ make
```
### Recommended key bindings for gnome
https://github.com/kanjitalk755/macemu/blob/master/SheepShaver/doc/Linux/gnome_keybindings.txt

(from https://github.com/kanjitalk755/macemu/issues/59)
