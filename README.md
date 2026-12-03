# ShapeShiftShaver

Runs Mac OS 9.0.4 on today's Macs (Apple Silicon and Intel) and on Linux,
aiming at the accuracy of a real PowerPC G4. A SheepShaver fork; the name
joins the Amiga's ShapeShifter and SheepShaver.

## Download

Ready-to-run builds are under **Releases** (right side of this page).

- **macOS, Apple Silicon (macOS 11 or later) and Intel (built for macOS 10.13
  High Sierra or later):** `ShapeShiftShaver-<version>-macOS.zip`. Tested on
  macOS 15 (Intel) and 27 (Apple silicon) so far; reports from older macOS
  versions and from Macs running OpenCore Legacy Patcher are welcome.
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
- **Windows 10/11, 64-bit:** `ShapeShiftShaver-<version>-windows-x64.zip`. Exact
  interpreter (no JIT yet), settings in a text file, files pass through the
  UNIX folder next to the .exe; see README.txt inside. Tested on Windows 11:
  ShapeShift Probe gives the same results there as on Linux and macOS.

Every release is built by GitHub from the same source for all three systems,
after the processor test (ShapeShift Probe against a real G4) has passed.

You need your own Mac OS ROM file and Mac OS disk image (not included).
Use "Mac OS ROM" version 1.6 (1999, from Apple's Mac OS ROM Update 1.0):
it is the newest ROM SheepShaver can boot, the one AltiVec needs, and the
one every test against the real G4 was made with. ShapeShiftShaver prints
which ROM it found at startup and at the top of each profile ("checksum
C7CB0323" = 1.6).
ShapeShiftShaver keeps its own settings and PRAM, so it can run next to
SheepShaver without touching SheepShaver's.

## In Mac OS 9: Energy Saver set to Never

The most useful setting inside the emulated Mac: Control Panels > Energy
Saver > "Put the system to sleep whenever it's inactive for" > Never. In an
emulator Mac OS 9's sleep switches nothing off: the emulated Mac only waits,
it needs a click to wake up (with a beep), and network connections
(AppleShare, printers) may drop as they do on a real Mac. ShapeShiftShaver
already lets your computer's processor rest whenever Mac OS 9 waits for you,
and your computer's own sleep settings keep working.

## What is different from SheepShaver

Checked against a real Mac mini G4 (PowerPC 7447A) with ShapeShift Probe,
19,668 processor tests (`tools/probe`): wrong results went from 516
(SheepShaver 2.5) to 0, and wrong status flags (FPSCR, CR, XER) to 0, on
Apple silicon, Intel (interpreter and JIT), Linux and Windows alike. Where
the PowerPC books leave a result free, ShapeShiftShaver gives the G4's own
bits too (all six estimate instructions, XER bits 16-23, stores of tiny
doubles): 13 cases differ, all computed on the G4 by Mac OS X's software
(Java-mode AltiVec denormals), not by the chip (0.1.7).
- AltiVec: correct results when the destination register is also a source;
  NaN, denormal (non-Java mode) and rounding behaviour of the G4.
- FPU: rounding-mode changes, fused multiply-add, NaN results, fres/frsqrte,
  lfs/stfs special values, fctiw; single-precision instructions given double
  operands round once, like the G4; no host maths library behind any result.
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
- Idle (0.1.8, 0.1.10): the host processor rests only after 50 ms of Mac
  OS idling, so programs that yield often run at full speed; time spent
  inside Mac OS's own idle routine is not taken for work. Mac OS time
  follows the host clock either way.
- Double-clicks (0.1.10): mouse clicks reach Mac OS in order, where they
  happened, never faster than a real mouse reports them; Mac OS's
  anti-bounce rule (a press less than 2/60 s after a release is ignored)
  had been eating the second click when input arrived in a batch.
- JIT and rewritten code (0.1.10, 0.1.11): compiled blocks stay inside the
  memory page where they start and the next one, so a code flush only looks
  at two pages (it searched every compiled block: up to 65 % of the time in
  flush storms), and code replaced next to a page border no longer keeps
  running. (0.1.10 kept blocks in one page: a loop crossing a page border
  ran 2x slower; fixed in 0.1.11.)
- Startup chime: "Play startup chime" and the sound file in the settings
  (Linux and macOS); startup.wav is looked for in the current folder, next
  to the ROM file, next to the program and in the settings folder.
- JIT on Apple silicon (0.1.9): PowerPC code is compiled to arm64 too, with
  PocketShaver's arm64 backend (carbjo, Sierra Burkhart) under the same
  rules as on Intel: the FPU and AltiVec float still run the exact routines,
  so the probe gives the same file as the interpreter. Untick "Enable JIT
  compiler" (setting `jit false`) to go back to the interpreter.
- Intel JIT (0.1.9): keeps up to 128 MB of compiled code (8 MB in
  SheepShaver); a full cache means compiling everything again.
- Profiles show the data rate of disk images and of the host folder (MB/s).
- Own identity (name, settings, bundle id; on Windows too), version 0.1.11.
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
