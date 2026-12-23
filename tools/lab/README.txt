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
  drag.sh X1 Y1 X2 Y2                    drag (a window by its title, an icon
                                         onto a folder), Mac screen coordinates
  mb2extfs.py FILE.bin DIR               MacBinary file into the shared folder
  loop.sh BINARY N SECONDS TAG           N starts, counted: rare faults (r77)
  LABDPY=:82 LABSIZE=3840x2160 before start.sh, click.sh, key.sh, shot.sh:
      another display, another screen size (r77).
Sessions run one at a time (one disk copy; the disk lock refuses a second).
Basilisk II (r75): docs/manual.txt sections 11 and 16 (a copy of the repo's
  BasiliskII folder, built in src/Unix; wine/build-b2.sh for Windows).
  macsyntax.sh TREE [FILE.cpp ...]       (r72) the files the Mac build also
      compiles, read as its compiler reads them: clang++, libc++, C++11
      and C++14, SDL 2.26.5's headers. TREE = SheepShaver/src/Unix of the
      configured copy. Before a push that touches code the Mac builds (it
      is built only at a publication). Needs clang, libc++-dev, libc++abi-dev.
  macstubs.sh [FILE.cpp ...]             (r77) the same files with what is
      under __APPLE__, Intel and Apple silicon; Apple's names declared by
      hand in macstub/. After macsyntax.sh (it fetches SDL's headers).
      r79: utils_macosx.mm too.
  timercheck/timercheck.sh [COMMIT]      (r79) the Mac's Time Manager thread
      under Linux, Mach's calls imitated: the tree's or a commit's.
Mac OS 9 programs of the lab (r77; Retro68: cmake with retroppc.toolchain,
  make, then mb2extfs.py): fscheck/ (155 File Manager calls on the start-up
  disk and on UNIX, the answers compared), ovlcheck/ (r78: a window dragged as UX
  fixer d9 or d10 does it, under a colour pointer), videocheck/ (the screen driver's
  calls, then every size and depth), wildcheck/ (18 kinds of access at a wild
  address; "alive" at the end). Each writes its .txt next to itself.

AUDIO CD (r79): tools/cdaudio/fakecd.c, a drive with an audio CD (how to at
  its head; Linux and Wine). Sound to a file: SDL_AUDIODRIVER=disk
  SDL_DISKAUDIOFILE=out.raw (44.1 kHz, 16 bits big-endian, stereo), to compare
  with the disc. A player: "Lecture audio AppleCD" of Alex's 8.1 disk
  (Utilities:Apple Extras), hcopy -m to a small HFS image of its own.
THE EDGES IN FULL SCREEN (r79), as macOS treats them: an SDL event filter that
  drops presses on line 0 (and moves until the release), the button asked of
  X (XQueryPointer) in place of host_press_unheard; "screen dga/1024/768".

LAB BASE DISK (12 Dec, Alex's request): the pristine image as delivered
starts with an alias alert (DragThing 2.9, whose original is on Alex's
shared-folder disk "ShapeShiftShaver") and ATM's "did not shut down
properly" note. labbase.dsk, made once from it in the lab: in System
Folder:Startup Items the broken alias replaced by an alias to the DragThing
2.9 copy on the disk itself (util:DragThing 2.9 f), DragThing's preferences
fixed once, Mac OS shut down cleanly. It starts with no message and with
DragThing's dock, as on Alex's Macs. Make it again (5 minutes) from a fresh
pristine copy with the Finder (lists, File > Make Alias, a drag onto the
Startup Items row, File > Move To Trash, Special > Empty Trash, Special >
Shut Down); keep pristine.dsk untouched next to it. Point the lab at it:
  ln -sfn $LAB/labbase.dsk $LAB/pristine.dsk   (or copy it in place)
The old notes below about the alert and the ATM note apply to pristine.dsk.

DRIVING ALEX'S DISK (0.1.35)
  Keyboard: Mac OS uses a French (AZERTY) layout there, and xdotool types
  through a US one: letters A Q Z W M and the digits come out wrong. Words
  without them ("Photoshop") type fine; digits: keypad keys (KP_3 ...).
  Command: Super (swap_opt_cmd false, the default since 0.1.34) or Alt in
  settings saved earlier with swap_opt_cmd true. Then Cmd-W = alt+z,
  Cmd-Q = alt+a, Cmd-A = alt+q (AZERTY places); Cmd-O/N/F as they are.
  At start-up: the alias alert (Return), a Unix window (Cmd-W), and a yellow
  ATM note ("did not shut down properly") that stays and hides the boot
  disk icon: open programs with Apple menu > Find File instead.
  Big programs: the 250 MB disk is nearly full; in a program's scratch or
  temporary-file settings choose the "Unix" volume (shared folder, 1 GB),
  or, to go through the disk-image driver as on a real user's Mac, a second
  empty HFS image: dd if=/dev/zero of=$LAB/run/scratch.dsk bs=1M count=500;
  hformat -l Scratch $LAB/run/scratch.dsk; add "disk .../scratch.dsk" AFTER
  the work disk's line in the lab settings (a fresh one per run).
  Look before clicking: take a screenshot (shot.sh, or a crop with import)
  after each step; window positions follow the disk's saved Finder state.

WINDOWS LAB (0.1.49): the Windows build, cross-compiled with MinGW and run
under Wine on the same Xvfb, with the same disk copies. Covers Windows' own
code (main_windows, the MEM_BULK memory block, Winsock in slirp, clipboard,
SDL's windows video driver), not the real Windows kernel or GPU drivers.
  sh wine/setup.sh                     packages (mingw-w64, wine64), SDL2 for
                                       MinGW from libsdl.org, Wine prefix
  sh wine/build.sh                     cross build of a repo copy (WIN=/tmp/win)
  sh wine/run.sh NAME SECONDS [ENV=...]  start it on a fresh disk copy
Then shot.sh / click.sh as above (the window is the same SDL window).
Gotchas found on 12 Dec: Ubuntu's Wine 9.0 server aborts ("free(): invalid
pointer") when /run/user/<uid> is missing: setup.sh makes it. MinGW headers
are lower case (WinSock2.h, Windows.h: aliases in $WIN/inc). The program
needs libgcc_s_seh-1.dll and libwinpthread-1.dll next to it. A window title
with " - 68k DR on" does not match the shot/click scripts' "ShapeShiftShaver
<version>" pattern: search the window by its id then.

