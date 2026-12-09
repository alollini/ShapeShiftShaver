ShapeShiftShaver lab - Mac OS 9 booted under Xvfb on Linux, driven by scripts
==========================================================================

Purpose (Alex, 9 Dec 2026): reproduce and fix bugs without a round trip to
Alex's machines. Alex then only tests big workloads (heavy documents,
databases).

What it covers: the Linux x86-64 engine WITHOUT address 0 (configure
--enable-nozero, item 51 of CLAUDE.md). It keeps low memory and kernel data
apart exactly like the Intel Mac build, so it stands for Intel Macs and Linux.
Not covered: macOS code (Cocoa windows, Metal, Rosetta), Windows, the Apple
silicon JIT (CI tests its CPU core only), real GPUs, Alex's network.

RULES (never break them)
- Alex's disk image, its programs and their serial numbers stay in the
  session's private /tmp: never committed, uploaded, published, or quoted in
  reports (no code bytes, no names, no personal data from it).
- The Mac OS ROM is Apple's: same rule.
- The pristine image is read-only. Every session boots a FRESH copy
  (run/work.dsk); fsck.hfsplus -n checks the copy after each session.
- Never change a security setting of the lab machine (vm.mmap_min_addr, ...):
  the nozero engine needs none.

SET-UP in a new session (5 minutes; Alex supplies the disk zip and the ROM)
1. Packages (the session's own Linux, no sudo needed there):
     apt-get install -y xvfb xdotool imagemagick hfsprogs libsdl2-dev libgtk-3-dev
2. Engine, in a copy of the repo (never in the repo itself):
     cp -r <repo> /tmp/sss_nz && cd /tmp/sss_nz/SheepShaver/src/Unix &&
     ./autogen.sh --with-gtk=gtk3 --enable-nozero && make -j2
3. Lab folder (default /tmp/lab; LAB=... to change):
     sh <repo>/tools/lab/setup.sh /path/to/Mac_OS_ROM /path/to/disk.zip
   It unzips the disk in a folder of its own, keeps it read-only as
   pristine.dsk and writes the settings file (home/.config/ShapeShiftShaver).

USE
  boot.sh NAME SECONDS SHOT_EVERY [keep|fresh] [ENV=value...]
      boots a fresh copy, screenshots, profile written and quit at SECONDS,
      then fsck. Log: $LAB/NAME.log; profiles land in $LAB/share (the Mac's
      "Unix" volume). LABHOME=dir uses another settings folder (for example
      one with jit68k true); SSS_DR_INTEL=1 forces the 68k DR emulator on.
  start.sh NAME SECONDS [ENV=value...]   the same in the background, to drive:
  shot.sh NAME [scale%]                  screenshot of the Mac screen
  click.sh X Y [double]                  click at Mac screen coordinates
  key.sh KEYS...                         keys (Return, super+o, "type:text")
  mb2extfs.py FILE.bin DIR               MacBinary file into the shared folder
Sessions run one at a time (one disk copy; the disk lock refuses a second).
An alias alert at start-up on Alex's disk is expected: Return closes it.
