Basilisk II (SSS @VERSION@) - a 68k Macintosh, System 7 to Mac OS 8.1
Built from ShapeShiftShaver's code: the same settings window, disks, shared
folder, network and keyboard handling as ShapeShiftShaver.

You need the ROM file of a 68k Mac (1 MB: Quadra, Centris, Performa, LC;
or 512 KB: Mac II family) and a Mac OS disk image. Mac OS 8.1 starts only
from a Mac OS Standard (HFS) disk, not from a Mac OS Extended (HFS+) one.

1. Start Basilisk II: the first time, its settings window opens. Drop your
   ROM file and your disk image on it (or Disks tab: Add..., System tab:
   ROM file), then Start.
2. Nothing else to set: a Quadra with a 68040, 64 MB, a window that fills
   the room available on your screen, sound, network on. That suits Mac OS
   8.1, and System 7 accepts it. Other screen sizes: Monitors & Sound, in
   Mac OS (the size is kept at Shut Down), or the Screen tab.
3. Files to and from the Mac: Disks tab, Shared folder. It shows on the Mac
   desktop as a disk named Unix. Only that folder is shared.
4. Network: TCP/IP works at once (in Mac OS, the TCP/IP control panel on
   DHCP). Printers by LPR (Desktop Printer Utility, the printer's IP
   address); AppleShare servers by their IP address (Chooser, AppleShare,
   Server IP Address; AppleShare 3.7 or later). AppleTalk does not leave
   the program: no AppleTalk printers or servers.
5. Keyboard and Mouse tab: Keyboard type, ANSI (United States) or ISO
   (Europe and others); Command, Option and Control where a Mac has them
   (Modifier keys). The right mouse button is a Control-click.
6. From then on Mac OS starts at once. The settings window again: Ctrl with
   the comma key while Mac OS runs (on a Mac also the menu
   BasiliskII > Settings...). At every start: System tab, tick "Show this
   window when the program starts".
7. A sound at start: ours (startup_default.wav, next to the program)
   unless a WAV file of yours named startup.wav sits next to the ROM
   file: yours is then played. Off: Screen and Sound tab.
8. Emulation tab: "Compile 68k code (JIT)" is faster on Intel and AMD
   processors; off by default. If Mac OS misbehaves with it, turn it off.
9. A disk image or a file dropped on the Mac window: an image is mounted as
   a CD-ROM, any other file is copied into the shared folder.

Source, releases, reports: https://github.com/alollini/ShapeShiftShaver
Basilisk II (C) 1997-2008 Christian Bauer and the Basilisk II team,
kanjitalk755 and contributors; GNU General Public License v2.
