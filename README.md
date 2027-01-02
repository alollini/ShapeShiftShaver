# ShapeShiftShaver

Runs Mac OS 9.0.4 on today's Macs (Apple silicon and Intel), on Linux and on
Windows, and now on the Raspberry Pi 5 and Haiku, with the results of a real
PowerPC G4. A SheepShaver fork; the name joins the Amiga's ShapeShifter and
SheepShaver.

> **Sorry Steve, no coffin!**
> (alollini's signature on the Mac OS 9 Lives! and E-Maculation forums)

On 6 May 2002, at WWDC in San Jose, Steve Jobs held a funeral for Mac OS 9:
organ music, a coffin rising from the stage, a eulogy. He was right to: Mac
OS 9 would have grown bloated, and its foundations (cooperative multitasking,
no memory protection between programs) already made it fragile. Yet all these
emulators, and the vintage computing community around them, show that people
still want to use its programs and keep this memory alive. We think Mac OS 9
can run more steadily in ShapeShiftShaver than it did on the real machines of
its day: an emulator sees what a real Mac cannot. ShapeShiftShaver checks the
settings and disks before Mac OS starts, refuses a disk already in use by
another copy, records what happened when Mac OS crashes, and offers to wait,
quit or restart when Mac OS freezes.

Its processor is checked against a real Power Mac G4 started in Mac OS 9:
21,684 tests (integer, floating point, AltiVec) and not one difference, on
every kind of computer it runs on.

## What you need

- The file **"Mac OS ROM" version 1.6** (from Apple's Mac OS ROM Update 1.0)
  and a **Mac OS 9.0.4 disk image**. Neither is included.
- ShapeShiftShaver keeps its own settings and PRAM: it runs next to
  SheepShaver without touching it.

## Download

Under **Releases** (right side of this page). At the first launch the
settings window asks for your ROM file and your disk image. Drop them on it, in
any tab, with a folder to share if you like: it knows each by what is in it.
From then on Mac OS starts at once.

- **macOS** (Apple silicon: macOS 11 or later; Intel: macOS 10.13 or later):
  `ShapeShiftShaver-<version>-macOS.zip`. Unzip, move the app where you like,
  open it. First launch: System Settings > Privacy & Security > Open Anyway
  (macOS 12 and older: System Preferences > Security & Privacy). If that does
  not stick, in Terminal, no sudo:
  `xattr -dr com.apple.quarantine /path/to/ShapeShiftShaver.app`
  On Apple silicon, open it as it is, not with Rosetta.
- **Linux x86_64** (Debian 13, Q4OS): `ShapeShiftShaver-<version>-linux-x86_64.run`.
  One command, no sudo, installs it with a menu entry and a desktop icon:
  `sh ShapeShiftShaver-<version>-linux-x86_64.run` (`--uninstall` removes it).
  - Fastest engine, on a personal computer only, never on a server (sudo;
    from the next restart on):
    `echo vm.mmap_min_addr=0 | sudo tee /etc/sysctl.d/60-shapeshiftshaver.conf`
    Without it ShapeShiftShaver uses by itself an engine that needs nothing:
    the same results, a little slower on memory copies. With "the translator
    shared with Ptolemy" on, address 0 is not used: leave this out.
  - A computer whose processor slows down to save power (Mac Pro 2013) runs
    it up to twice slower. Full speed (sudo; from the next restart on;
    more power and heat):
    `echo 'w /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor - - - - performance' | sudo tee /etc/tmpfiles.d/shapeshiftshaver-performance.conf`
- **Windows 10 (version 1903 or later) and 11, 64-bit:**
  `ShapeShiftShaver-<version>-windows-x64.zip`. Unzip, open
  ShapeShiftShaver.exe. The folder UNIX next to it is the shared folder.
- **Raspberry Pi 5** (or 4; 64-bit Debian 13 or Raspberry Pi OS of the same
  generation), from r80 on: `ShapeShiftShaver-<version>-linux-arm64.run`,
  installed as on Linux x86_64. The fastest engine works at once there:
  nothing to set. The Super key with a letter is Command with that letter;
  Super alone opens the desktop's menu, and the desktop keeps the few
  combinations it uses itself (Super+A, Super+Return).
- **Haiku, 64-bit** (R1/beta5 or later), from r80 on:
  `ShapeShiftShaver-<version>-haiku-x86_64.hpkg`. Double-click it to install;
  then Deskbar menu > Applications.
- **Basilisk II** (68k Macs, System 7 to Mac OS 8.1), built from the same
  source, with the same settings window, shared folder, network and
  keyboard handling: `BasiliskII-SSS-<version>-macOS.zip`,
  `BasiliskII-SSS-<version>-linux-x86_64.run` (installed the same way),
  `BasiliskII-SSS-<version>-windows-x64.zip`, and the same names ending in
  `linux-arm64.run` and `haiku-x86_64.hpkg`. Open it, drop your 68k ROM
  file and your disk image on its settings window, Start: its README.txt
  (in the Linux and Windows downloads) says the rest. Mac OS 8.1 starts
  only from a Mac OS Standard (HFS) disk.

## The settings window

One window, one way in, the same on every system and in Basilisk II:
**Ctrl + comma while Mac OS runs** (on a Mac, Control + comma, or the
program's menu, Settings…). After Save, Special > Restart in Mac OS takes the
new settings. It opens by itself at the first launch, and whenever something
Mac OS needs is missing (ROM, disk, shared folder): it says what. To see it at
each start: System tab, "Show this window when the program starts". On Windows
you can also hold Shift while the program starts.

The defaults are the best settings we found. What is yours to choose:

| Tab | Setting | Choose |
|---|---|---|
| Disks | the list | your disk image; Add, or drop it on the window |
| Disks | Shared folder | a folder of its own: Mac OS shows it as the disk "Unix" |
| Screen and Sound | Size | "Room available" (new installations have it): the largest window your screen has room for. Or a size of your own; "Full screen" takes the whole screen. The size you choose in Mac OS (Monitors) is kept for the next start |
| Keyboard and Mouse | Keyboard type | ANSI (United States) or ISO (Europe and others: one more key next to the left Shift), the kind this computer has. With the wrong one the key left of 1 types another character |
| Keyboard and Mouse | Modifier keys | "Mac keyboard…" or "PC keyboard…": Control, Option and Command are then where a Mac has them. An Apple keyboard on Windows, and on Linux since r92: leave the first choice, "Automatic", its keys give what is printed on them |
| System | Mac OS memory | 256 MB (the default). More only for a program whose memory size you raise in its Get Info |
| Emulation | 68k DR emulator | on (the default since r73). It makes 68k programs faster (QuarkXPress 3 printed in 48 s instead of 80) and the whole Mac livelier on slower computers. Rare crashes came with it before r77; two causes were found and put right. After a crash it turns itself off: tick it again once, leave it off if the crash comes back |
| Keyboard and Mouse | Keyboard map | empty (the default): the program's own map is used |

## Mac OS 9: six settings, once per disk image

1. **Chooser > AppleTalk: Inactive.** Mac OS starts 3 to 5 seconds sooner
   (about 4 seconds to the desktop in our tests). Keep it Active only on a
   Mac OS that shares its own files: File Sharing needs it.
2. **Energy Saver: sleep Never.** On a laptop, the battery is next to the
   clock by itself (r91); neither Energy Saver nor the Control Strip is
   needed for it.
3. **Memory: Disk Cache "Default setting"** (8,160K with 256 MB).
4. **Monitors: millions of colors, and the screen size you like.** It is
   kept for the next start.
5. **Date & Time: your time zone.** Once per computer: Mac OS keeps it in
   PRAM, and each computer has its own PRAM file.
6. **TCP/IP: Connect via Ethernet, Configure "Using DHCP Server".**

Extensions and control panels: leave them as they are, unless a game or a 3D
program does not start. **System Folder Cleaner**, one of the
[Classic Mac Tools](https://github.com/alollini/classic-mac-tools/releases)
(drop their `.sit` on the Mac's window, drag it from Unix to the startup disk,
open it, then the installer), then says what is missing or damaged, and repairs it from
another disk or CD with the same Mac OS. It can also set aside the drivers of
parts this Mac does not have, and put them back; they cost next to nothing. It
deletes nothing. For Mac OS 8.1 to 9.2.2, in Basilisk II and Classic too.

## Network

The built-in network works at once, on Wi-Fi too, with nothing to install.
It carries TCP/IP, not AppleTalk.

- **File servers**: Chooser > AppleShare > **Server IP Address** (the list of
  servers stays empty). Tick "Add to Keychain" when the password window
  offers it. An alias of a server volume then opens at once (macOS and
  Linux; not yet on Windows).
- **Printers**: LPR printers (a LaserWriter 8 desktop printer) work. A
  printer that sleeps is called for 30 seconds before Mac OS is told.
- **Plume and PlumeWeb** (Mac OS 9 programs for the web) let this computer do
  the encryption: their Preferences say so on the line "Encryption".
- **macOS 15 and later** asks once whether ShapeShiftShaver may reach your
  local network: allow it, or no printer and no file server answers. Later:
  System Settings > Privacy & Security > Local Network.
- **Before Mac OS starts**, ShapeShiftShaver tests the printers and servers
  Mac OS used in the last 30 days and the Internet. A window appears only
  when one is missing: Retry, or Continue (what comes back later works
  without restarting).
- **Mac OS 9 as a server for other computers**: Network tab, "Mac OS's
  servers for other computers". Tick File Sharing, Web Sharing or FTP, or add
  another port; the line under each gives the address to type on the other
  computer (File Sharing from Mac OS X: Go > Connect to Server,
  `afp://this-computer's-address:5480`). In Mac OS 9, for File Sharing:
  AppleTalk Active, then the File Sharing control panel: Start, and tick
  "Enable File Sharing clients to connect over TCP/IP". Only computers of
  your local network can connect. Checked from the computer itself; reports
  from other Macs are welcome.

## Disks, CDs and files

- **Disk images**: keep them in a normal folder, not in Dropbox or iCloud
  Drive. To carry one to another computer, quit first, then copy the file.
  One ShapeShiftShaver at a time per image: a second one refuses to start.
- **A new empty disk**: Disks tab, New Disk; Mac OS then offers to
  initialize it. Drive Setup lists no disk here; Disk First Aid works and
  calls the disks "Floppy Drive".
- **Dropped on the Mac window**: a disk or CD image (.dsk, .iso, .cdr,
  .toast, .cue) is mounted as a CD-ROM, read-only (drag it to the Trash before
  dropping the next one). Any other file or folder is copied into the
  shared folder, the disk "Unix" in Mac OS; nothing there is ever replaced.
  Archives (.sit, .hqx, .zip) can be expanded right there with StuffIt
  Expander.
- **From Unix to the startup disk**: drag the item onto the startup disk's
  icon or window. Dragged to the desktop, it stays on Unix.
- **CDs and DVDs**: a disc put in the computer's drive appears in Mac OS
  within a few seconds (HFS, HFS+, ISO 9660, UDF 1.02). Real drives were
  little tested: reports are welcome.
- **Audio CDs**: play them with AppleCD Audio Player, or let AutoPlay start
  them (Windows and Linux; not yet on the Mac). An image of a CD with songs
  (.cue, its .bin next to it) works everywhere: Disks tab, CD-ROM.
- **A USB disk used directly** (macOS and Linux): Disks tab, "USB disk",
  the volume's name. From the next start on it goes straight to Mac OS when
  plugged in, as on a real Mac; drag it to the Trash before unplugging.
  macOS asks for an administrator's password at each plug; Linux shows,
  once, a command to paste in a terminal (sudo). HFS or HFS+, up to 2 TB. A
  volume that was not cleanly unmounted is shown read-only.
- **The shared folder** has one format on Linux, macOS and Windows: it can
  be copied or synced between them. A Mac file's resource fork and type live
  in a hidden companion file `._name` next to it: keep the two together
  (rename and move Mac files in Mac OS, it does both). A companion left alone
  for a day is put aside in `.macos/Lost companions`; it comes back by itself
  with its file, and is deleted after 30 days.
- **Smaller backups**: with Mac OS shut down,
  `ShapeShiftShaver --compact-disk /path/to/MacOS9.dsk` writes
  `MacOS9-compact.dsk`, the same disk with its free space zeroed, whose zip
  is small. The original is not changed. (macOS: the program is
  `ShapeShiftShaver.app/Contents/MacOS/ShapeShiftShaver`.)

## Screen

- Monitors, in Mac OS, lists Apple's classic sizes that fit your screen,
  your screen's own size, its half and its third, and widescreen sizes.
- **Ctrl+Return**: full screen and back. A size that is your screen's
  divided by 1, 2 or 3 shows whole pixels, the sharpest picture; so does
  "Room available", with a thin black edge. Other sizes follow "Enlarged
  screen" (Screen and Sound tab): Sharp, the default, for text; Smooth for
  games and pictures.
- macOS on a 4K screen: choose "Default for display" in System Settings >
  Displays, or no size can show whole pixels.
- Linux without a compositing desktop (TDE) and with an AMD graphics card,
  if the picture tears (no password; lasts until you log out):
  `for o in $(xrandr | awk '/ connected/{print $1}'); do xrandr --output $o --set TearFree on; done`
- **3D games (RAVE) drawn by your graphics card** (on since r73; a first
  version). Mac OS's programs find one more 3D engine, "ShapeShiftShaver
  OpenGL"; choose it in the game where it lets you. Mac OS needs its own
  "QuickDraw 3D RAVE" extension; the screen in thousands or millions of
  colours. If a game misbehaves: Settings, Screen, untick "3D by this
  computer's graphics card (RAVE)". "3D brightness", just below: 145 % shows
  games as a Mac's own monitor did. Unreal: `LightModify=0.5`, in the part
  [RaveDrv.RaveRenderDevice] of its file Unreal.ini, gives the best shading.
- **OpenGL programs**: "OpenGL too (first trial)", in the same place, off:
  Mac OS's OpenGL drawn by your graphics card instead of Apple's software.
  Nothing to install in Mac OS. If a program draws wrong, untick it.

## Keyboard and mouse

- **Right button** (secondary click on a trackpad): a Control-click, Mac OS
  9's contextual menus. **Middle button**: the F13 key, a hot key for
  DragThing or QuicKeys. Both can be given back to Mac OS as buttons 2 and 3
  (Keyboard and Mouse tab).
- **Shift held while Mac OS starts**: extensions off, as on a real Mac.
- **Games that turn the view with the mouse** (Unreal) get the whole mouse
  by themselves: the pointer stays in the window until the game gives it
  back. By hand, at any time: **Ctrl+Alt+G** (on a Mac Control-Option-G)
  captures the mouse or lets it go. The game needs Apple's "InputSprocket
  Extension", part of Mac OS 9.0.4. Not on Haiku yet.
- **In full screen, the corners for Mac OS 9 alone**: Keyboard and Mouse tab,
  "In full screen, keep the mouse in the Mac's screen" (off by default).
- **All shortcuts go to Mac OS** while its window is in front (Command-W,
  Command-Q, Command-Tab...). Click another window and the keyboard is your
  computer's again; in full screen, press Ctrl+Return first. Keyboard and Mouse
  tab to change it. The Raspberry Pi's desktop does not know this request.
- **Ctrl+Alt+Esc** quits at once, without shutting Mac OS down: for
  emergencies.
- **The keyboard's sound keys** move Mac OS's volume (not on a Mac: macOS
  keeps them).
- **Copy and paste**: text passes both ways between Mac OS and your
  computer; pictures too on macOS.
- Sound: Mac OS's volume is remembered from one session to the next.
  A short sound is played at start; a `startup.wav` of yours next to the
  ROM file is played in its place ("Play startup chime", Screen and Sound
  tab, turns it off).

## Restart, quit, and when something goes wrong

- Special > Restart and Shut Down work as on a real Mac. Closing the window
  asks Mac OS to shut down.
- A clock cursor appears when Mac OS has left a click or a key waiting for
  2 seconds. If Mac OS no longer answers, close the window: Quit Now, or
  Wait. When Mac OS is frozen for 10 seconds, ShapeShiftShaver asks by
  itself: Wait, Quit or Restart Mac OS.
- After a forced quit Mac OS checks its disk at the next start: let it
  finish before opening documents.
- When a PowerPC program does something illegal, a message says so: save
  your work, then restart Mac OS.
- Every session writes a small text file, its profile, into the folder
  `debug` of the shared folder. Its name tells the version, the machine
  with its system, and the date: `SSSr68-mini18seq-2612191839.txt`. With a
  problem, open an issue on this page and attach it: it says what happened.
  Read it first: it names your disks, your servers and their network
  addresses. If ShapeShiftShaver does not start on Windows, attach
  `SSS-messages.txt` from the same folder. Settings, Emulation tab,
  "Profile: None" stops these files; nothing else changes.

## Credits

SheepShaver and Basilisk II are by Christian Bauer, Marc Hellwig, Gwenole
Beauchesne and contributors; maintained by kanjitalk755. GPL v2.

Thanks to everyone this work stands on: Christian Bauer and Marc Hellwig
(Basilisk II, SheepShaver), Gwenole Beauchesne (the PowerPC core and its
JIT), kanjitalk755 (who maintains the macemu tree this is built from),
Alexei Svitkine, Wells Riley, lucaji, Florian Piesche, ysh86 and every
macemu contributor, Carl Bjorkman (carbjo) and Sierra Burkhart (PocketShaver:
arm64 JIT, Metal acceleration, AltiVec fixes; and the RAVE engine, taken
from Alexei Svitkine's macemu branch), Cat_7 (macemu-cat7: file
dates in the shared folder), RandoOnSteam (his macemu fork: when an
interrupt may be handed to native code; and the RAVE engine's OpenGL
drawing), nerdistmonk (Basilisk68k: the
Finder's own items kept in a hidden folder), rakslice (CD-ROM drives on
Windows), PsychoSync and dadanobel (Ptolemy: the second translator for Intel
and AMD processors, on trial; the idea of dropping files on the window), Isaac
Braud (SheepRazor: how Mac OS's OpenGL passes its calls, its clocks), the
libslirp authors (network fixes), and the Emaculation community.
The settings window uses Dear ImGui by Omar Cornut and contributors (MIT
licence, BasiliskII/src/SDL/imgui/LICENSE.txt).

ShapeShiftShaver does not compete with them. It adds a hardware test
(ShapeShift Probe, checked against a real G4; to run it in Mac OS 9:
GaiaBench, in [classic-mac-tools](https://github.com/alollini/classic-mac-tools)) and the fixes it finds; those
fixes are offered back to macemu and PocketShaver, and ready-to-run builds
are shared here for anyone who does not want to build.

For developers: how it works and what was tried, docs/manual.txt; the
original macemu README with its build instructions, docs/README-macemu.md.
