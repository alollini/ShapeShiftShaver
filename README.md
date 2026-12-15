# ShapeShiftShaver

Runs Mac OS 9.0.4 on today's Macs (Apple Silicon and Intel) and on Linux,
aiming at the accuracy of a real PowerPC G4. A SheepShaver fork; the name
joins the Amiga's ShapeShifter and SheepShaver.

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

## Download

Ready-to-run builds are under **Releases** (right side of this page).

- **macOS, Apple Silicon (macOS 11 or later) and Intel (built for macOS 10.13
  High Sierra or later):** `ShapeShiftShaver-<version>-macOS.zip`. Tested on
  macOS 10.14 Mojave (Mac Pro 2013), 10.15 Catalina (Mac mini 2012), 15
  (Intel) and 27 (Apple silicon); on 10.15, 15 and 27 ShapeShift Probe gives
  the real G4's results. Reports from 10.13 and from Macs running OpenCore
  Legacy Patcher are welcome.
  Unzip, then open it. Opened where it was unzipped, macOS runs it from a
  hidden copy that cannot see the ROM and disk next to it; since 0.1.28 such a
  copy uses the folder of the last copy you opened normally, or else the
  folder of your disk image (from the settings). Moving the app with the
  Finder next to your ROM and disk works as before. First launch:
  System Settings > Privacy & Security > Open Anyway (macOS 12 and older:
  System Preferences > Security & Privacy > Open Anyway; not notarized). If that
  does not stick (app in a Dropbox folder or on another disk), one Terminal
  line removes the "downloaded" mark (no sudo; your own file):
  `xattr -dr com.apple.quarantine /path/to/ShapeShiftShaver.app`
  On Apple silicon, open it normally (native): under Rosetta the JIT's
  generated code is translated a second time, which made boot and the
  user interface slower before 0.1.6 (measured by hand: 28.5 s boot vs
  13.5 s native, window dragging at 5-10 fps vs 60).
- **Linux x86_64 (Debian 13, Q4OS):** `ShapeShiftShaver-<version>-linux-x86_64.run`.
  One command installs it with menu entries (System: ShapeShiftShaver,
  ShapeShiftShaver Settings) and desktop icons for both (no sudo):
  `sh ShapeShiftShaver-<version>-linux-x86_64.run` (add `--uninstall` to remove it).
  Address 0: the fastest engine keeps Mac OS's low memory at address 0
  itself, which Linux refuses to programs by default (vm.mmap_min_addr).
  Since 0.1.31 the download also holds an engine that never uses address 0
  (low memory and kernel data kept apart and redirected, as on Intel Macs),
  and ShapeShiftShaver starts it by itself when the computer refuses address
  0: nothing to do, and a server keeps its protection. It is a little slower
  on memory-heavy work (about 1.2x on a pure memory-copy loop). The settings
  window (Memory/Misc) says in bold which one runs and, when address 0 is
  refused, shows the command that allows it until the next restart, to copy:
  `sudo sysctl -w vm.mmap_min_addr=0` (needs your password; never on a
  server: on a web server keep the engine without address 0). Once for good
  (from the next restart on):
  `echo vm.mmap_min_addr=0 | sudo tee /etc/sysctl.d/60-shapeshiftshaver.conf`
  (this lowers a kernel protection for all programs: fine on a personal
  computer, not on a server).
  Older Mac Pros and other machines whose processor slows down to save power
  (Linux "schedutil"): ShapeShiftShaver can run up to a third slower there.
  To keep the full speed, once for good (needs your password; from the next
  restart on; costs some power and heat):
  `echo 'w /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor - - - - performance' | sudo tee /etc/tmpfiles.d/shapeshiftshaver-performance.conf`
- **Windows 10/11, 64-bit:** `ShapeShiftShaver-<version>-windows-x64.zip`. Exact
  interpreter (no JIT; the 68k DR emulator works there since 0.1.49, see
  below), the same settings window as on Linux and macOS, files pass through
  the UNIX folder next to the .exe; see README.txt inside. Tested on Windows
  11: ShapeShift Probe gives the same results there as on Linux and macOS.
  Up to 0.1.48 Monitors (or the Control Strip) stopped it with "Assertion
  failed ... vm_alloc.cpp" when the colour depth or the size changed
  (upstream SheepShaver bug on 64-bit Windows): fixed in 0.1.49.

- **Basilisk II for macOS (68k Macs), since 0.1.30:**
  `BasiliskII-SSS-<version>-macOS.zip`. Basilisk II shares about half of its
  files with ShapeShiftShaver, so every build checks that it still builds,
  and each release carries it (Apple silicon: interpreter; Intel: JIT with
  `jit true`). It is Basilisk II as its authors made it: settings in
  `~/.basilisk_ii_prefs` (shared with any other Basilisk II on the Mac: keep a
  copy of yours), no settings window on macOS. Main lines: `rom`, `disk`,
  `modelid 14`, `cpu 4`, `fpu true`, `ramsize` (bytes).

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

## The settings window: the same on Linux, macOS and Windows

Since 0.1.45 ShapeShiftShaver has a settings window that looks and works
the same on every system (drawn by the program itself with Dear ImGui, a
small library: nothing to install). It changes the same settings as the
older windows and writes the same text file, through the same code, so the
file looks exactly as before; the System tab can open it in a text editor.

- Six tabs: Disks (the disk images, in start-up order; Add, New Disk,
  Remove, Move Up/Down; locked or CD-ROM; the shared folder), Screen and
  Sound, Keyboard and Mouse, Network, System (ROM, memory, start-up
  options, this computer's state, Reset PRAM), Emulation (JIT, the 68k DR
  emulator, a few more).
- Its own file chooser: folders first, double-click to open or choose;
  Hidden shows hidden files. Disk images, a ROM file or a folder can also be
  dropped on the window.
- Before Mac OS starts it checks the settings (see below): a problem is
  shown on top, in the right tab, and checked again as soon as the setting
  is changed. Start (or Return) starts Mac OS; Quit quits.
- It is the only settings window since 0.1.53 (the default since 0.1.47;
  the older GTK and Cocoa windows are no longer offered):
- Windows: the settings window (there was none before 0.1.45), at start
  unless "Show this window when the program starts" is off (System tab),
  and when a setting must be fixed.
- Linux: at start (`--settings` or the "ShapeShiftShaver Settings" icon
  also open it when `nogui true` skips it).
- macOS: menu ShapeShiftShaver > Settings… opens it while Mac OS runs (Mac
  OS waits until it closes, as with the older window). Save writes the
  settings for the next start and Mac OS goes on: in Mac OS, Special >
  Restart starts it again with them (ShapeShiftShaver opens itself again).
  Cancel changes nothing. Mac OS still starts at once when the app opens;
  the window comes first only when a setting must be fixed.
- For a very big screen: the environment variable SSS_UI_SCALE (1 to 3)
  enlarges it.

## Settings checked before Mac OS starts

Since 0.1.42 ShapeShiftShaver looks at its settings before Mac OS starts:
the ROM file (found, and a Mac OS ROM: 1.6 is the one to use), the disks
(found where the settings say: not moved or renamed; at least one with a
System Folder), the shared folder (found, and not the whole computer "/")
and the keyboard map file if one is set. When something is wrong it says
what, then opens the settings window first, before the grey screen with the
floppy or the "no ROM" message: on Linux even after a restart or with
`nogui true`; on macOS a message, then the settings window, and Mac OS
starts once it is saved; on Windows the settings window (since 0.1.45;
before, a message that could open the settings file in Notepad). If Mac OS
still cannot start with the new settings, the window comes back; closing it
quits.

## Setting up Mac OS 9 (once, inside the emulated Mac)

Five settings inside Mac OS 9 make it start faster and run better in
ShapeShiftShaver. They are kept on the disk image, so once per disk, except
the time zone, which Mac OS keeps in PRAM: once per computer (see "Same time
zone in Mac OS on every computer").

**1. Energy Saver: Never.** Control Panels > Energy Saver > "Put the system
to sleep whenever it's inactive for" > Never. In an emulator Mac OS 9's sleep
switches nothing off: the emulated Mac only waits, it needs a click to wake up
(with a beep), and network connections (AppleShare, printers) may drop as
they do on a real Mac. ShapeShiftShaver already lets your computer's
processor rest whenever Mac OS 9 waits for you, and your computer's own sleep
settings keep working.

**2. AppleTalk: Inactive, in every case but one** (Chooser, bottom right).
The one case: other computers must connect to the files this emulated Mac
shares itself (Mac OS 9's File Sharing control panel), which Mac OS 9.0.4 does
only with AppleTalk on. Such a file server stays on for days, so its slower
start does not matter there. Everywhere else AppleTalk only costs time: the
built-in network carries TCP/IP only, so AppleTalk reaches no other computer,
but at every start Mac OS waits for it. Lab, 13 Dec (0.1.56, a copy of Alex's
work disk): desktop ready after 9.6-9.8 s with AppleTalk active, 4.2-4.8 s
with it inactive. Choosing Ethernet instead of the printer port in the
AppleTalk control panel gains nothing (9.6-9.9 s).

Tried in the lab with AppleTalk inactive:

| What | Without AppleTalk |
|---|---|
| Printing to an LPR printer (LaserWriter 8 desktop printer) | works |
| Connecting to a server: Chooser > AppleShare > Server IP Address | works |
| Opening an alias of a server volume (made after connecting by IP address) | works, at once |
| Mac OS 9's own File Sharing (other computers connecting to Mac OS, also through "Other computers can connect to Mac OS's File Sharing" in the settings window) | does not work |

For File Sharing, Mac OS 9.0.4 itself says "AppleTalk must be turned on to
use file sharing" and offers to turn it on (one click); AppleTalk then stays
on, and the following starts are slow again.

**3. Memory control panel: Disk Cache "Default setting".** With 256 MB of
RAM Mac OS chooses 8,160K, which is also the largest custom size (steps of
32K). Measured in the lab (13 Dec, a 120 MB disk image, each size twice: 300
small files written and read twice, a 24 MB file written and read, 3,000
reads of 4 KB here and there in 3 MB and in 24 MB, 2,000 small appends each
followed by FlushFile, everything deleted):

| Disk cache | 0.1.55 | 0.1.56 |
|---|---|---|
| 8,160K (default) | 4.2 s | 3.2-3.5 s |
| 4,096K | 3.8 s | 3.0 s |
| 2,048K | 3.5 s | 3.2 s |
| 1,024K | 3.2 s | 3.2 s |
| 512K | 3.0 s | 3.0-3.5 s |

Up to 0.1.55 a small cache was faster: your computer already keeps the disk
image in its own memory, so Mac OS's cache saves little reading, while Mac OS
searched each open file's cached blocks one by one in 68k code (see "Disk
cache searches by your computer" below). Since 0.1.56 your computer does
those searches, and the sizes differ by less than the lab's run-to-run noise
(about 0.5 s here), except that files read again come fastest from the
default cache. Keep the default; it is not worth more trials. Apple's own
warning when you choose Custom says the same: a wrong size can slow Mac OS.

**4. Monitors: choose once the size set in ShapeShiftShaver's settings**, so
that Mac OS stops asking for another size at each start (see "Screen sizes
and full screen"), and **Date & Time: your time zone** (see "Same time zone
in Mac OS on every computer").

**5. Memory: keep 256 MB (ShapeShiftShaver's default).** Measured in the lab
(14 Dec, a copy of Alex's work disk):

- Your computer gives ShapeShiftShaver only the memory that is really used.
  After start-up the program held 196-200 MB whether the emulated Mac had
  128, 256 or 512 MB (most of it is the program itself; Mac OS 9.0.4 with
  its 8 MB disk cache takes 32.5 MB). Mac memory that no program touches
  costs your computer nothing, so a smaller size saves neither memory nor
  power. The profile shows what your computer gives: "this computer's
  memory used by ShapeShiftShaver: ... MB now, ... MB at most".
- How much you need: Mac OS 9 runs without virtual memory here, so each
  PowerPC program takes its memory size (Finder > Get Info > Memory) plus
  its code, as Get Info says ("Memory requirements will increase by ... K
  if virtual memory is turned off"). Add those of the programs you keep
  open together, plus about 35 MB for Mac OS, and keep a margin: programs
  also borrow free memory for a while (temporary memory). A page-layout
  program, an image editor at 32 MB, a PDF maker and two small programs
  came to about 95 MB on the lab disk: 128 MB would be tight, 256 MB is
  comfortable.
- More than 256 MB helps only if you give a program a bigger memory size in
  Get Info (an image editor with very large pictures); Mac OS itself does
  not use the rest.
- The disk cache follows by itself with "Default setting": at each start
  Mac OS gives it 32K per MB of memory, at most 8,160K (128 MB: 4,096K;
  256 MB and more: 8,160K). A custom size stays as it is when you change
  the memory.

## Starting faster

A start of Mac OS 9.0.4 (lab, a copy of Alex's work disk, JIT) took about
8.3 s to the desktop. Two waits made half of it, measured by the profile's
start-up lines (see "Start-up" at its top):

- **USB, 1.0 s, taken out by ShapeShiftShaver (0.1.55).** At every start
  Mac OS waits until no USB device has been busy for one second. There is
  no USB in ShapeShiftShaver, so that second was spent waiting for nothing.
  The setting "Quick start (no wait for USB devices)" (Emulation tab),
  `quickstart true` in the settings file, on by default, skips it. Shift at
  start (extensions off) works as before.
- **AppleTalk, 3 to 5 s: make it inactive in Mac OS** (except on a Mac
  that shares its own files: see "Setting up Mac OS 9"). With AppleTalk active,
  Mac OS starts it on the printer port's LocalTalk, a port that does not
  exist here, and waits for it. The built-in network carries no AppleTalk
  anyway: Chooser > AppleTalk: Inactive takes these seconds out of every
  start. Printing to LPR printers, AppleShare by IP address and aliases of
  server volumes work without AppleTalk; Mac OS 9's own File Sharing does
  not (see "Setting up Mac OS 9" above). The profile says how long AppleTalk
  took when it can tell ("AppleTalk took ... s").

Lab: 8.3 s before, 7.1 s with quick start, 4.0 s with AppleTalk inactive too.

## Less processor while Mac OS waits (0.1.57)

When Mac OS 9 has nothing to do, it asks again and again whether there is
work (SynchIdleTime), and ShapeShiftShaver lets your computer's processor
rest there ("Let the processor rest when Mac OS waits", `idlewait true`).
Up to 0.1.56 it stayed fully awake for 50 ms after every little piece of
work Mac OS did, and Mac OS does a little work several times a second even
at rest (menu bar clock, Finder): on Alex's M4 the emulator used 16 % of a
core while the desktop rested. Since 0.1.57:

- After each piece of work, 2 ms fully awake (a program that yields between
  its steps gets the processor back at once, as before), then short naps
  that any interrupt ends (a clock tick, a key, the mouse, a network packet,
  a timer, sound): 0.1, 0.2, 0.4, 0.8, then 1 ms each; after 50 ms of rest,
  sleep until the next interrupt.
- The screen is compared with the last picture at every Mac OS VBL only
  while it changes, and for half a second after any key or mouse input. Still
  for 1 s: every 3rd VBL; for 10 s: every 6th. Only a change that comes by
  itself, such as the menu bar clock, can show 33 to 100 ms later.
- Windows: two threads no longer spin. With no open connection, the network
  thread looped every 2 ms and kept half a core busy; the 60 Hz clock thread
  and the screen thread spun the last 1-2 ms of each wait. Alex's Windows 11
  profiles (0.1.48): whole program 100 % of a core, emulator 53 %.

Lab, desktop at rest, whole program: Linux 22 % of a core before, 5 % now;
Windows under Wine 71 % before (0.1.55: 91 %), 11 % now. Finder copies (a
100 MB file, a folder of 150 files) and an LPR print took the same time with
and without naps.

Setting "Short naps as soon as Mac OS settles" (System tab), `idlenaps true`
in the settings file, on by default; off = the 0.1.56 way (no naps, screen
compared at every VBL). The profile says how often each happened ("idle
calls ... slept, ... napped", "screen compared at ... % of Mac OS's VBLs").

## AppleShare servers with the built-in network

The built-in network ("slirp") carries TCP/IP only, not AppleTalk. So the
Chooser and the Network Browser list no servers, and an alias of a server
volume waits about two minutes and then says the volume was not found
(Mac OS first looks the server up by its name, through AppleTalk or SLP,
which the built-in network does not carry). Connect with
Chooser > AppleShare > Server IP Address, and tick "Add to Keychain" if the
password window offers it. Mac OS 9 speaks AFP itself, so it still reaches
AFP servers from macOS 27, whose own Finder no longer can.

On macOS 15 and later, the first time ShapeShiftShaver reaches your local
network, macOS asks whether it may ("Local Network"). Until you allow it,
every printer and file server of your local network is refused at once
("No route to host") while the Internet works: Mac OS cannot print nor
connect, and nothing says why. Since 0.1.59 a message says so after a few
seconds of such refusals. To allow it later: System Settings > Privacy &
Security > Local Network, turn ShapeShiftShaver on (it works at once). Each
new version may be asked again until the app is signed by a registered
developer (planned for 2027).

### The network tested before Mac OS starts (0.1.60)

Before Mac OS starts, ShapeShiftShaver tests what Mac OS will need from the
network, in a few milliseconds when all is well:

- on macOS 15 and later, the "Local Network" permission: if it was never
  asked, macOS asks it now, before Mac OS runs;
- the printers and file servers Mac OS reached in the last 30 days (they are
  remembered, next to the PRAM file). A file server must also answer the
  question the Chooser asks first: one that is on the network but whose file
  sharing is stuck is said so (restarting its File Sharing, or the machine,
  usually helps);
- the Internet, through the last sites Mac OS reached.

All good: Mac OS starts, no window. Otherwise a window lists each result,
with **Retry** (test again, for instance after allowing the permission or
switching a machine on) and **Continue**. Continue starts Mac OS with the
network on: whatever comes back later (a permission given, a printer
switched on) works at once, without restarting. On macOS, **Open Settings**
goes to Privacy & Security. Turn the test off in the settings window,
Network tab ("Test the network before Mac OS starts").

Since 0.1.38 a ping from Mac OS gets a real answer: the built-in network
sends it as a real ICMP echo, through the system's unprivileged ping
sockets (macOS; Linux when net.ipv4.ping_group_range allows your group,
Debian's default). Before, it imitated a ping in a way nothing answers
today. The AppleShare client checks a server's address with a ping before
mounting a volume from an alias or the Servers folder: such aliases now
work (Alex, 10 Dec: Intel Mac mini, alias of a volume of a G5 server). Where
the system allows no such socket, the old behaviour stays; the profile says
which way pings went. Windows: unchanged.

Windows, up to 0.1.48: a connection refused or unreachable (a printer's
address that nothing answers, a closed port) looked like silence to the
built-in network (Windows reports a failed connection in another place than
Linux and macOS), so Mac OS waited instead of saying so: LaserWriter 8 sat at
"Printing page 1". Since 0.1.49 Mac OS gets the refusal at once ("The LPR
printer could not be found", -8885), and the profile names the reason
(refused, host unreachable, timed out).

Until 0.1.38 the built-in network gave a server 0.75 s to answer a new
connection (its timers ran 100 times too fast): a printer waking from sleep
or a first packet lost on Wi-Fi made the connection fail, and Mac OS tried
again later (printing waited minutes). Since 0.1.40 it waits up to 75 s, as
a real Mac, and starts a fresh try every 10 s meanwhile: the connection is
made as soon as the printer answers (the computer's own retries grow to 16
or 32 s apart). 75 s is a limit, not a delay.

When the server stops answering (your computer lost its Wi-Fi, the server
was switched off), ShapeShiftShaver gives the connection up after about 2
minutes and tells Mac OS, which then shows its own message about the lost
server and lets you go on or shut down. Before 0.1.20 Mac OS could wait for
many minutes with nothing on screen; 0.1.20 and 0.1.21 gave up after 30
seconds, too soon for a Wi-Fi server that pauses. A copy that was running
is then incomplete: copy it again, and delete the incomplete file if the
Finder left one (it is shorter than the original).

### Your Mac OS 9 as a file server for other computers

The built-in network hides Mac OS behind your computer (Mac OS has the
address 10.0.2.15, which only your computer sees): nothing needs
administrator rights or a driver, nothing clashes with your computer's own
services, and it works on Wi-Fi. A port of your computer can be passed on
to Mac OS. Since 0.1.53: settings window, Network tab, tick "Other computers
can connect to Mac OS's File Sharing"; the line below it gives the address
to type on the other Mac. It writes this line in the settings file:

    redir tcp:5480::548

(port 5480 of your computer goes to port 548, AFP, of Mac OS). Then turn
File Sharing on in Mac OS 9: control panel File Sharing, owner name and
password, tick "Enable File Sharing clients to connect over TCP/IP", Start;
share folders as usual. Other computers reach it at your computer's
address and port 5480: on Tiger, Finder > Go > Connect to Server >
`afp://192.168.1.x:5480`. Checked in the lab (0.1.42) from the computer
itself: server name, AFP 2.1, owner log-in, volume list, reading files. Not
yet tried from a real Mac; whether Mac OS 9's own Chooser accepts a port
number after the address is not known. Port 548 itself needs no extra port
number on the other side, but on Linux ports below 1024 need administrator
rights.

Careful with the address: `afp://192.168.1.x` without `:5480` reaches your
computer's own file server, if it has one (Linux: netatalk, which answers
with the computer's Linux name and wants a Linux account). Mac OS 9's server
answers with the Computer Name set in its File Sharing control panel. Only
on a network you trust: Mac OS 9's File Sharing dates from 1999.

Since 0.1.54 the port answers only your local network: this computer,
private addresses (192.168.x.x, 10.x.x.x, 172.16-31.x.x) and link-local
ones (169.254.x.x). Other connections are refused before Mac OS hears of
them, and each refusal is listed in the profile's network events. The rule
covers every `redir` line. For a Mac OS server meant for the internet (your
router passing a port on to this computer), add this line to the settings
file:

    redirfromanywhere true

The port exists only while ShapeShiftShaver runs with the box ticked, and
if File Sharing is off in Mac OS the connection is refused.

## Disk images: one emulator at a time

A disk image can be used by one ShapeShiftShaver at a time. If you start a
second one with the same disk (by mistake, or from another settings file),
it says so and does not start: two Mac OS writing the same volume would
damage it. The lock lives in your computer's memory only, so it can never be
left behind on the disk: it ends when ShapeShiftShaver quits, crashes, or
the computer loses power. SheepShaver on macOS takes the same lock. Several
copies may share a read-only image (a CD image).

If another program replaces, moves or deletes the image while Mac OS uses it
(a sync service such as Dropbox putting another computer's version in its
place), ShapeShiftShaver says so at once, keeps working on the file it
opened, and when you quit saves it next to the original as
"Name (rescued date time).dsk". The file the other program put there is left
untouched: compare both. When you quit, ShapeShiftShaver also makes your
computer write the image to its drive before it ends.

## Files and folders dropped on the window

Since 0.1.52, drop a file or a folder from your Mac, Linux or Windows desktop
onto the ShapeShiftShaver window:

- A disk image (a CD image .iso, .cdr, .toast, a .dsk, a .cue with its .bin)
  is mounted as a CD-ROM, as before (next section). ShapeShiftShaver decides
  by looking inside the file (an HFS, HFS+ or ISO 9660 volume, an Apple
  partition map), not by its name.
- Anything else is copied into the shared folder, the Mac's "Unix" volume
  (it needs one: settings window, Disks tab, Shared folder). It appears in
  the Unix window within a few seconds, without closing and opening it. The
  copy runs beside Mac OS (big files do not freeze it); the window title says
  "Copying ..." meanwhile, then "... is in Unix" for 8 seconds, at the start
  of the title (0.1.60: before, Windows cut it and a small file's message was
  gone before it could be read).
- Mac files keep their type, creator and resource fork: from macOS itself,
  from a "._" companion next to the file (USB sticks and shares written by a
  Mac, Dropbox, another Unix folder), or from the Linux attributes Dropbox
  writes. An application dropped this way runs from the Unix volume.
- Nothing in the shared folder is ever replaced: a second copy of
  "Report.txt" is named "Report 2.txt". Mac OS 9 takes names of 31 characters
  at most: longer ones are shortened, the extension kept
  ("A very long file name comi….txt"). Letters Mac OS 9 lacks become "_".
- Not copied: files over 2 GB (more than Mac OS 9 takes in one file), links,
  hidden files (their names start with a period: Mac OS would not show them).
- A problem (no shared folder, not enough room, a file that cannot be read)
  is said in a message box; the profile lists every drop under "Disk and
  CD-ROM events".
- The Unix window now also shows, within a few seconds, files that other
  programs put into the shared folder (Dropbox, the Finder, the Windows
  Explorer): Mac OS used to see them only after the window was closed and
  opened again.
- Archives can be expanded right in the Unix volume: checked in the lab
  (0.1.53) with StuffIt Expander 5.5, a .zip from GitHub holding .sit
  archives, then those .sit, then the application inside them: the same
  bytes, resource fork and Finder information as the original, and the
  application runs from Unix. Also BinHex (.hqx).
- An item dragged from the Unix window to the desktop stays on the Unix
  volume (Mac OS gives every disk its own Desktop Folder: Unix's is a
  folder "Desktop Folder" in the shared folder). To copy it to the startup
  disk instead, drag it onto the startup disk's icon or window, or hold
  Option while dragging it to the desktop. File > Put Away (Command-Y) puts
  it back in the Unix window.
- The CD-ROM driver setting does not matter for files and folders dropped on
  the window: only disk images need it (with it off, a message says so).

## CDs, DVDs and disk images dropped on the window

- The CD-ROM driver is on by default since 0.1.51 (it was off before, and a
  settings file saved earlier keeps `nocdrom true`: settings window, Disks
  tab, tick "CD-ROM driver"). Physical CD and DVD drives are found at start
  (Windows: each CD/DVD drive letter; Linux: /dev/cdrom; macOS: the drive
  with a disc in it), and a disc inserted while Mac OS runs appears within a
  few seconds.
- A disk image dropped on the ShapeShiftShaver window (a CD image .iso,
  .cdr, .toast, or a disk image .dsk) is mounted as a CD-ROM, read-only, in a
  drive of its own. Drag it to the Trash (Put Away) before dropping the next
  one. For a disk image you want to write to, add it in the settings (Disks
  tab).
- Mac OS 9 reads HFS, HFS+ and ISO 9660 discs, and UDF 1.02 (DVD-ROM); not
  UDF 2.x: for such a disc it offers to initialize it, choose Eject.
- The profile lists what happened with each drive: "Disk and CD-ROM events"
  (drive opened, disc found, eject, and on Windows what Windows answered).
- Windows, since 0.1.56: no hold on an empty drive. Up to 0.1.55 the drive
  was opened at start and kept open; a disc inserted later was then mounted
  by Mac OS but not by Windows, which showed "An error occurred while
  ejecting" and "Insert disc" (GitHub issue 5; Microsoft describes the same
  with Media Player holding the drive). Now ShapeShiftShaver only looks at an
  empty drive, opens it once Windows has mounted the disc, and closes it again
  when Mac OS ejects the disc. Not yet checked on a real drive.

## A USB disk used directly (0.1.61; macOS and Linux)

A real disk can go to Mac OS directly, as on a real Mac: plug it in, even
while Mac OS runs, and its volume appears on the Mac desktop; drag it to the
Trash, then unplug it. Meanwhile the computer itself leaves it alone (it does
not mount it), so a disk shared with real G4 and G5 Macs never has two
systems writing to it at once.

- **Setting it up**: settings window, Disks tab, "USB disk": the volume's
  name (the list offers the volumes plugged in now) or its UUID. It takes
  effect at the next start.
- **macOS**: at each plug, macOS asks for an administrator's password (a box
  named "authopen", Apple's tool that opens a disk for a program): that is
  what lets Mac OS write to it without any part of ShapeShiftShaver running
  as root. While ShapeShiftShaver runs, macOS does not mount the disk; if it
  had mounted it before, ShapeShiftShaver unmounts it first. When Mac OS
  ejects it, macOS ejects the drive too: unplug it then.
- **Linux**: the first time, a message gives one terminal line (sudo) that
  gives the disk to your account and keeps the desktop from mounting it; its
  "Copy the command" button copies the line. Paste it in a terminal, type
  your password: Mac OS gets the disk a few seconds later, no restart, no
  unplugging (0.1.62). If the desktop had mounted the disk, ShapeShiftShaver
  unmounts it first (udisks, no password). Only disks on USB are taken by
  name or UUID, never an internal disk with the same name.
- **Safety**: writes reach the disk within 2 seconds. A volume that was not
  cleanly unmounted (a disk pulled out of a running Mac), or whose journal
  still holds changes, is shown read-only until repaired, with a message.
  HFS+ journaled is fine: Mac OS 9 ignores the journal, and Tiger or later
  start it again cleanly. A disk pulled out without ejecting goes offline in
  Mac OS, as an ejected floppy, and comes back when plugged in again; what
  Mac OS had not written yet may be lost.
- **The disk**: HFS or HFS+, 512-byte sectors, up to 2 TB (Mac OS 9's
  limit). For a disk that real G4 Macs also start from in Mac OS 9, use the
  Apple partition map with Mac OS 9 drivers; GPT works in ShapeShiftShaver.
- Windows: not offered.

## Drive Setup and Disk First Aid

Drive Setup talks to ATA and SCSI hardware. ShapeShiftShaver, like
SheepShaver, hands its disk images to Mac OS through a small disk driver of
its own, with no emulated ATA or SCSI bus, so Drive Setup lists nothing
(QEMU emulates an ATA controller, so Drive Setup sees its disks). Disk First
Aid labels such drives "Internal Floppy Drive" (CD-ROMs "External Floppy
Drive"): only the label is wrong, its Verify and Repair work. A new empty
disk without Drive Setup: settings window, Disks tab, New Disk, then start
Mac OS: it offers to initialize the disk (Mac OS Standard or Extended).

## Disk images: a normal folder, not Dropbox or iCloud

Keep the disk image ShapeShiftShaver runs (.dsk) in a normal folder of the
computer, not in a folder that Dropbox, iCloud Drive or a similar service
keeps in sync. While Mac OS 9 runs it writes to that file all the time: the
sync service then sends the changed parts again and again (processor and
network busy), and if two computers use the same image their versions can
replace each other, which loses work or damages the Mac volume. To carry an
image to another computer, quit ShapeShiftShaver first, then copy the file.
The same holds for any emulator or virtual machine.

## The shared folder (UNIX disk): one format on every computer

Since 0.1.44 ShapeShiftShaver and its Basilisk II store Mac files in the
shared folder the same way on Linux, macOS and Windows, so the folder can be
copied, put on a USB stick or kept in sync by Dropbox between them without
losing what makes a Mac file whole.

- A Mac file's resource fork (applications, fonts, custom icons, previews)
  and its Finder info (type, creator, flags) go into a companion file named
  `._` + the file's name, next to it: Apple's AppleDouble format, written
  byte for byte the way macOS itself writes it on FAT, exFAT and network
  disks. macOS, Mac OS X Tiger and Samba read these files; Dropbox syncs
  them like any other file.
- A companion file exists only when there is something to keep: a resource
  fork, a type or creator other than the one the name's extension gives
  (`.jpg`, `.sit`, `.pdf`...), or a Finder flag (alias, invisible, custom
  icon, label...). A plain picture or archive gets none.
- Names are UTF-8 (accents as on the host). Characters Windows or Dropbox
  refuse (`/ : * ? " < > | \`, control characters, a final space or
  period) are replaced by the private-use characters U+F001 to U+F029 that
  macOS's SMB client and Samba use for them; the Mac sees its own name.
- The shared folder itself keeps its custom icon and label in `._` +
  U+F029 inside it: macOS's `._.` at the top of a FAT disk, with the final
  period's stand-in (Windows drops a final period). macOS's `._.` is read
  too. (Versions before 0.1.44 kept it outside the shared folder, in its
  parent's .finf folder.)

Where this departs from what macOS does (for Dropbox and Windows):

- A folder's custom icon lives in a file Mac OS names `Icon` + return
  (Icon\r). Dropbox never syncs a file of that name, and Windows refuses the
  return: it is stored as `Icon` + U+F00D (macOS's SMB spelling). On the
  host it shows as a file named Icon followed by an odd sign: leave it.
- Icon positions and window sizes alone are not kept (they would add one
  companion file for every item the Finder shows): the Finder arranges
  such icons again.
- On a macOS host, the resource fork of a file Mac OS 9 writes goes into
  the companion file, not into macOS's own resource fork (Dropbox does not
  sync files carrying one to Linux). macOS's own resource forks and Finder
  info are read as before; when Mac OS 9 changes such a file, its fork moves
  into the companion file. macOS's own Finder info (labels) is left alone.

Older shared folders keep working: the helper folders `.finf` and `.rsrc`
(Linux, Windows; read on macOS too, for a folder synced from those) and
names written by older versions are read; what Mac OS
changes moves to the new format, file by file, and an item renamed in Mac OS
gets the new spelling of its name. Older Linux versions wrote accented names
as Mac bytes, which Dropbox cannot sync: to bring a whole old folder to the
new format at once, duplicate it in the Mac's Finder (Command-D) and keep the
copy. Versions before 0.1.44 do not read the new format.

On the host, keep a file and its `._` companion together: copying or syncing
the whole folder does; dragging one file alone in a host file manager may
leave the companion behind (it is hidden on Linux and macOS; on Windows it
gets the hidden attribute, which Dropbox does not carry to other PCs). To send
a single Mac file elsewhere, an archive (.sit, .hqx, .bin) is still the
safest. Windows: version 10 1903 or newer (the program uses Windows' UTF-8
mode for the names).

### A tidy shared folder (0.1.56)

The Finder keeps a few items of its own at the top of every volume: Desktop
Folder, Trash, TheVolumeSettingsFolder, TheFindByContentFolder, Temporary
Items, Network Trash Folder, Desktop DB and DF, DesktopPrinters DB,
OpenFolderListDF. Mac OS shows none of them, but on your computer they
cluttered the shared folder (GitHub issue 6). They now live in a hidden
folder `.macos` inside it (the idea, the folder's name and the list of names
come from Basilisk68k by nerdistmonk, GPL v2): Mac OS still finds them at the
volume's top, so its desktop and its Trash work as before. Items an older
version left at the top move into `.macos` at the next start, with their
`._` companions. When `.macos` already has one (an older version ran on the
same folder again, here or on another computer through Dropbox), the
contents of a folder at the top move into the one in `.macos`, a name
already there getting " 2", and the emptied folder goes (0.1.59): a file
left on the Mac desktop or in the Trash stays where Mac OS shows it. A Finder
file found in both places stays where it is. Windows gives `.macos` the
hidden attribute; macOS and Linux hide it by its leading dot. The `Desktop`
file (System 6's desktop file, which Mac OS 9 still makes, empty) goes there
too since 0.1.59; a `Desktop` folder (on Linux, the desktop folder of a home
folder shared whole) never moves, nor does the folder's own custom icon file.
Files named `._something` whose item is gone (deleted on the computer, which
does not know about the companion) are harmless and hidden; you may delete
them. Not done when the
whole disk "/" is shared, nor on Windows when the drive letters are listed
(`enableextfs true`). Dropbox syncs hidden folders like any other: the
Finder's items keep travelling with the folder, only out of the way.

Profiles and ShapeShift Probe results go into a `debug` folder inside the
shared folder. At each start ShapeShiftShaver also moves there the ones an
older version left at the top (`ShapeShiftShaver-...-profile-....txt`,
`Probe MMDD-HHMMSS.txt`, with their `._` companions); nothing in `debug` is
ever replaced.

## Same time zone in Mac OS on every computer

Mac OS 9 keeps its time zone in PRAM, and each computer has its own PRAM
file, which starts at GMT. Mac OS Extended (HFS+) disks store file dates in
GMT and Mac OS shows them with that time zone, so on a computer where it was
never set every date appears shifted (one hour in France in winter).
Programs that compare dates then see unchanged files as modified, for
example QuarkXPress's picture links. On each computer, set the time zone once
in Mac OS's Date & Time control panel; the profile shows Mac OS's time zone
beside the computer's. (0.1.25 to 0.1.39 read the wrong place of the PRAM and
reported "never set" everywhere: Alex's Macs were set to Paris all along.)

## Screen sizes and full screen

Control Panels > Monitors lists Apple's classic sizes (512x342, 640x480,
800x600, 832x624, 1024x768, 1152x870, 1280x1024, 1600x1200) that fit your
screen, plus your computer's own screen size, its half and its third when
they have 450 lines or more (on a 1920x1080 screen: 1920x1080 and 960x540).
"Recommended" (the menu above the list) shows the sizes that fill your
screen with whole pixels and your settings' size; "All" shows the rest
(under 480 lines some Mac OS dialogs may not fit). Mac OS starts in the size
of your settings: during start-up it asks for the size last chosen in
Monitors, and ShapeShiftShaver refuses until you click or type after
start-up (since 0.1.36 clicks during start-up do not count: one let
1024x768 through after a forced restart). To make Mac OS agree for good,
choose your settings' size once in Monitors. Since 0.1.60 a window is centred
in the part of the screen the taskbar (Dock, menu bar) leaves free, frame
included: a Mac screen as tall as your screen starts at the top, its title
bar within reach (before, it was above the screen). Pick a size, then Ctrl+Return for full screen: every Mac
pixel becomes exactly 1x1, 2x2 or 3x3 screen pixels, no blur. The same
happens whenever the screen's height (or width) is a whole multiple of the
Mac's and the other side fits, with black bars (720x540 on 1920x1080: 2x2),
and in a window on a Retina screen (2x2; it was slightly blurred). Other sizes are
enlarged as the setting "Scaling" says (macOS: Settings, on the Video Type
row; Linux: Audio/Video tab; settings file `scaling sharp` or `scaling
smooth`):
- Sharp (default): each screen pixel shows the Mac pixels under it, in
  proportion to the area each covers: every Mac pixel keeps its color and
  only the screen pixel where two Mac pixels meet mixes them: even pixels,
  crisp text, no moire.
- Smooth: one soft step (bilinear), for games and pictures.
Since 0.1.41 the mixing is done in light, not in pixel values: a screen
shows light that grows like the value to the power ~2.2, so mixing values
half and half (what a GPU does) gives much less than half the light, and
thin bright lines on black (Lunatic Fringe, star fields) looked darker than
at whole sizes: a 1-pixel line kept about 81 % of its light with Sharp, 62 %
with Smooth. Now it keeps 100 % with both (the processor does it, for the
part of the screen that changed only, nothing when the screen is still). A
full 1440x1080 picture took about 9 ms on one core of a Mac Pro 2013 (games
then got 30 pictures a second instead of 60); since 0.1.53 big updates are
split in bands over up to 4 threads (the profile's Screen line says how
many): about 2.5 ms there, the same pixels. Above about 4
million screen pixels (a 4K or 5K screen) the GPU does it as before. Settings
file only: `scalinglight false` gives the GPU's mixing back everywhere
(faster on a very slow computer, thin bright lines darker).
Exact multiples always use whole pixels, whatever the choice. Nearest
neighbour at other sizes (uneven pixel widths) is gone in 0.1.40; an old
`scale_nearest true` line is ignored. The profile's Screen line says which
way was used, in a window and in full screen, and whether the GPU really
smooths (checked at start).
Ctrl+Return again goes back to the window. macOS on a 4K screen or projector: choose
"Default for display" in System Settings > Displays. A scaled mode ("looks
like 2560x1440") makes macOS itself resize the whole picture, so no Mac size
can be exact there (letters of uneven widths); only sizes whose total scale
is whole stay even (1280x720 there: 3x3). Every size is labelled 60 Hz,
the rate of the emulated screen interrupt.
On a widescreen display (16:9, 16:10 and wider), Monitors also offers the
display's own shape at Apple's heights 624, 768, 870 and at 720 (on
1920x1080: 1112x624, 1280x720, 1368x768, 1544x870; on 1920x1200: 1000x624,
1152x720, 1232x768, 1392x870): full screen with no black bars.
To start at such a size, put it in the settings: on Linux pick it from the
Resolution list or type any size in its box (e.g. 1365 x 768); on macOS
type Width and Height, or pick one from "Common sizes" beside them. Or in
the settings file, e.g. `screen win/960/540`.

## Smooth moving windows

Since 0.1.26 ShapeShiftShaver looks for changes on the Mac screen right
after each of Mac OS's screen interrupts (60 per second), so the next one
always has them to show. Until 0.1.25 it looked on its own 60 Hz clock: the
two clocks drift apart, so some interrupts found nothing new (a frame
skipped) and others two, more often when Mac OS was busy, and dragged
windows moved unevenly. The profile shows how regular the screen updates
were ("updates in a run": how many came one, two, or three or more screen
interrupts apart). The old way: `framesync false` in the settings file.
Since 0.1.28 a profile also gives, for the time a mouse button was held
while the mouse moved (dragging), how many of those frames showed a change:
a window drag's real number of pictures per second.

Since 0.1.27 the order within each frame is: your mouse and keys go to Mac
OS right after its screen interrupt, Mac OS draws its answer (a menu item
lit, a window moved one step), and the screen is compared late in the frame,
a few milliseconds before the next interrupt shows it. 0.1.26 compared at
once and caught that drawing half done: a lit menu item appeared in pieces
over two or three frames, dragged windows looked torn and 15 % of the frames
came late.

Linux without a compositing desktop (TDE, for example): the picture can
also tear on the monitor itself, as in any program that does not wait for
the monitor's refresh. With an AMD graphics card (Mac Pro 2013), this test
needs no password and lasts until you log out:

    for o in $(xrandr | awk '/ connected/{print $1}'); do xrandr --output $o --set TearFree on; done

If xrandr answers "BadName", the X server uses another driver and this
does not apply.

## Restart works like Shut Down and open again

Choose Restart in Mac OS as on a real Mac: Mac OS shuts down as usual, then
ShapeShiftShaver quits cleanly (disks written, settings and PRAM saved) and
starts again by itself, straight into Mac OS, with your current settings.
SheepShaver restarted Mac OS inside the running emulator without resetting
its own devices, which is why "restart may freeze or crash" and why the
advice was always to shut down instead. (Setting `restartrelaunch false`
brings the old way back.) A Mac started from a .sheepvm package comes back
with that package's settings (since 0.1.35; before, a .sheepvm opened from
the Finder came back with the default settings).

## When Mac OS does not take your clicks

A real Mac shows a watch only when the program asks for one. When a click
or a key press has waited more than 2 seconds without Mac OS taking it (the
program in front is busy, or Mac OS waits for a server), ShapeShiftShaver
shows a clock cursor over its window until Mac OS takes it. Setting
`busycursor false` turns it off.

To get out when Mac OS no longer answers: close the window. While a click
or key has waited 2 seconds (the clock cursor), or when you close it a
second time within a minute, ShapeShiftShaver asks: "Quit Now" (changes
not saved in Mac OS programs are lost; Mac OS checks the disk at the next
start) or "Wait" (Mac OS goes on, and asks about shutting down when it
answers again). Since 0.1.27. Ctrl+Esc, SheepShaver's emergency quit, still
works where the desktop leaves it to the program; TDE opens its process
table with it, Windows its Start menu.

When Mac OS is frozen (no clock tick has reached it for 10 seconds while it
keeps running: a program, or Mac OS, waits in a loop with its interrupts
off, so the mouse, the keyboard and the screen are dead, as on a real Mac),
ShapeShiftShaver asks by itself since 0.1.32: "Wait" (asked again a minute
later), "Quit" or "Restart Mac OS". Quit and Restart close the disks
properly and write the profile: no need for a force quit.

After such a restart Mac OS was not shut down properly: it checks the disk,
and with ATM installed it rebuilds its font list ("Your computer did not
shut down properly..."). Give it a minute before opening documents: one
opened meanwhile can fail once ("file not found") and open fine just after.

## The right mouse button: Control-click

Since 0.1.23 the right mouse button (on a trackpad: the secondary click)
is a Control-click, which opens Mac OS's contextual menus, as a right
click does in other systems: right-click the Trash to empty it, an alias
to show its original, a file, a folder or the desktop for their menus.
Control with the left button still works as before.

SheepShaver sent the right button to Mac OS as a second mouse button,
which Mac OS itself ignores; a mouse driver or a program that reads a
second button can use it. To get that back, set "Right mouse button" to
"Button 2": in the settings window (Linux: Input tab; macOS: Mouse/Keyboard
box, beside "Lines to Scroll"), or on Windows with the line
`rightbutton button2` in the file ShapeShiftShaver_prefs (in the folder
you start ShapeShiftShaver from). `rightbutton ctrlclick` is the default.

## The middle mouse button: the F13 key

Since 0.1.25 the middle mouse button (on many mice: pressing the wheel)
sends the F13 key to Mac OS while it is held. Mac OS 9 programs can use F13
as a hot key: for example, a DragThing hot key on F13 opens a program with
one click of the middle button. F13 never stays down: it is released with
the button, and also when the window loses the keyboard or the mouse is
grabbed or released (Ctrl-F5) while the button is held.

SheepShaver sent the middle button as a third mouse button. To get that
back, set "Middle mouse button" to "Button 3": in the settings window
(Linux: Input tab; macOS: Mouse/Keyboard box, beside "Mouse Wheel
Function"), or on Windows with the line `middlebutton button3` in the file
ShapeShiftShaver_prefs. `middlebutton f13` is the default.

## Command, Option, Control; Shift at start-up

Since 0.1.60 the settings window (Keyboard and Mouse tab, "Modifier keys")
says which keys of your keyboard are Mac OS's Control, Option and Command,
by their place next to the space bar as on a Mac:

- **Mac keyboard**: Ctrl, Alt (Option) and the ⌘ key (Linux calls it Super,
  Windows the Windows key) are Control, Option and Command.
- **PC keyboard**: Ctrl, the Windows key and Alt are Control, Option and
  Command (Alt sits where a Mac has Command).
- **Mac keyboard, Ctrl and Windows key swapped in this computer's
  settings**: for a Windows (or Linux) set up so that the key next to the
  space bar works as Ctrl there, to have Mac shortcuts in its own programs.
  Mac OS gets every key back in its Mac place.
- **As the keyboard map gives them** (the default, as before): the keyboard
  map file decides, then "Swap Option and Command". Its Windows part gives
  Ctrl as Option and Alt as Command; its Linux part gives Super as Option
  and Alt as Command; on macOS each key is itself.

A change works at once. On Windows, "Keep the Windows key from opening the
Start menu" (on by default since 0.1.60, issue 8) sends the Windows key to
Mac OS only while its window has the keyboard: no Start menu, no Windows
shortcuts; it takes effect at the next start.

To start Mac OS with its extensions off, hold Shift while ShapeShiftShaver
starts (or while you click Restart in Mac OS), until the Finder appears, as
on a real Mac. Since 0.1.34 the key may already be down before the window
appears: until the Finder is up, ShapeShiftShaver reads the keyboard itself
(Linux with X11, macOS, Windows). A key held from the start counts even if
the window does not have the keyboard yet; a key pressed later counts once
the window has it, so typing in another program meanwhile changes nothing.
Before, only a key pressed after the window had the keyboard reached Mac
OS, and the right moment was short. The profile says which keys were held
("Keys held while Mac OS started").

## Copy and paste with your computer

Text passes both ways between Mac OS's clipboard and the computer's on
macOS, Windows and Linux (Linux since 0.1.58: before, nothing passed);
pictures too on macOS. Since 0.1.40 (macOS) and 0.1.58 (Windows, Linux),
text copied on the computer goes into Mac OS's clipboard within half a
second, before any Mac program asks; before, it came in only when a program
read the clipboard, and some programs do not read an empty or unchanged
one: the first paste into Omnis after a copy on the computer gave nothing
(Alex, 10 Dec). Pictures and texts longer than 64 KB still come in when a
program asks. A program that keeps its own clipboard and reads Mac OS's
only when it comes to the front (some older ones) may still need a click on
the desktop and back, as on a real Mac when switching programs.

All three now convert text the same way (0.1.58): every character the Mac
has passes (accents, the euro sign, oe, curly quotes, the ellipsis), line
ends are turned round, and a character the Mac lacks becomes "?". Windows
went through ISO Latin-1 before, which has no euro sign, oe, curly quotes
or ellipsis. Text that came from Mac OS is not taken back in when a
program reads the clipboard, so a Mac clipboard with styles or a picture
stays whole.

Windows, up to 0.1.47: with text on the Windows clipboard, any Mac program
that read the clipboard (SimpleText when it opens, the Chooser...) crashed
with "an error of type 3", and Mac OS could freeze after. The small 68k
routine that hands the text to Mac OS ran from the program's own memory,
which 64-bit Windows puts out of the Mac's reach (an upstream SheepShaver
bug; Linux and macOS copied it into Mac memory). Fixed in 0.1.48.

## Keys after a host shortcut; the settings window on macOS

A shortcut that another program takes, such as the macOS screenshot
(Shift-Cmd-4), can keep its key releases from ShapeShiftShaver: Shift and
Command then stayed down in Mac OS until pressed again. Since 0.1.24, on
macOS, the next click or key press finds them released on the keyboard and
releases them in Mac OS first.

On macOS the settings window opens from the menu (Settings…), or before
Mac OS starts when a setting is wrong (see "Settings checked before Mac OS
starts"). From the menu, Mac OS is already starting or running: it pauses
until the window is closed (as in SheepShaver); a menu held open and moving
the window do the same. A long pause can make a server connection drop.
Since 0.1.47 Settings… is the window that is the same everywhere: Save
writes the settings for the next start and Mac OS goes on (Special >
Restart applies them), Cancel changes nothing. The older window (Classic
Settings…) still asks Mac OS to shut down on Save (confirm it as usual).
Since 0.1.25 the profile says how long Mac OS was paused, and that the
session ended because settings were saved: earlier profiles of such a
session looked like a start that froze. 0.1.27 to 0.1.38 then asked "Mac OS
does not answer: Wait / Quit", taking the pause for a freeze ("Wait" was
right); since 0.1.39 they do not.

## When a program crashes

A real Mac stops a program at an illegal instruction, a failed check (a trap
instruction) or an access where no memory is, with "The application ... has
unexpectedly quit". ShapeShiftShaver cannot do that yet: it skips the
instruction and the program goes on (settings `ignoreillegal`,
`ignoresegv`), so it may misbehave and damage what it saves. Since 0.1.22 it
says so the first time in a session: save your work, then restart Mac OS
(Special menu). The profile lists every place, with the routine's name.
Since 0.1.48, when the bad access happens inside one of ShapeShiftShaver's
own routines (its clipboard, disk, shared folder... code), the message says
so: then it is a ShapeShiftShaver bug, not the program's, and the profile is
wanted.

Since 0.1.47 this message, and every other one of ShapeShiftShaver's
messages, first leaves full screen: macOS showed it behind the full-screen
picture, so Mac OS waited for its OK and the session looked frozen (Alex's
Lunatic Fringe session, 12 Dec). Full screen comes back after OK. The
profile lists the messages shown and how long Mac OS waited for them.

68k programs are stopped by Mac OS itself, as on a real Mac ("an error of
type 3": an illegal instruction; "type 10": an F-line one). Since 0.1.32 the
profile names that 68k instruction, its place, the program and the 68k
registers: this tells a program's own fault from an emulation fault.

ShapeShiftShaver also has a few instructions of its own (for its disk,
network and screen drivers). Since 0.1.22 they only count where
ShapeShiftShaver put them: a crashed program running data as code could hit
one and make ShapeShiftShaver quit by itself, restart, or start a disk
routine with wrong values. Now it is an illegal instruction, as on a G4.

Closing the window (or "Save and Quit" in the settings window) asks Mac OS
to shut down, as the Power key does. With no disk mounted yet (the
question-mark disk screen) it quits at once, since there is nothing to save.
When Mac OS does not answer, see "When Mac OS does not take your clicks".

## When Mac OS itself crashes

Mac OS's kernel stops Mac OS for good when one of its checks fails (its
"SystemCrash"): a real Mac freezes there and must be restarted. Until 0.1.28
ShapeShiftShaver froze with it: picture and pointer still, the window dead
(on macOS the spinning wait cursor) until a force quit. Since 0.1.29 it says
so, offers "Quit" or "Restart Mac OS", closes the disks properly and writes
the profile. If Mac OS jumps into one of ShapeShiftShaver's own instructions
(it then used to vanish without a word), it now says where.

One cause of these crashes is fixed in 0.1.29: an interrupt (the clock, the
mouse, sound) handed to the kernel while it still kept the previous one
waiting. A real G4's interrupt controller waits until Mac OS takes the
first one; ShapeShiftShaver now waits too. When the window stops answering
anyway, the profile (if on) is written within about 10 seconds: send it
even after a force quit.

Another freeze is fixed in 0.1.38 (made as 0.1.37; seen on Apple silicon,
with or without the DR emulator): the kernel believed native PowerPC code
was running while its 68k emulator ran, and then "switched" from that
context to itself, over and over. ShapeShiftShaver now checks each such
switch before the kernel makes it, and keeps the kernel's record right when
it runs small 68k routines of its own (moving the pointer, looking up a
system function) while native code runs. If Mac OS ever leaves
ShapeShiftShaver's main loop without a quit asked, it now says so instead
of vanishing.

## Faster 68k code: Mac OS's own DR emulator (experimental)

Much of Mac OS 9 and many programs (QuarkXPress 3, printer drivers, the
AppleShare client, Omnis 7) are still 68k code, which Mac OS runs through
its built-in 68k emulator. The Mac OS ROM holds two: the original one, which
runs 68k instructions one by one (Gary Davidian), the one SheepShaver has
always used; and the "DR" one (dynamic recompilation, Eric Traut), which
real PCI and later Power Macs use: it translates hot 68k code into PowerPC
code once and reuses the translation.

The setting "Enable built-in 68k DR emulator (experimental)" (Linux) or
"68k DR Emulator (experimental)" (macOS), `jit68k true` in the settings
file, makes Mac OS use the DR from the next start. Off by default. In
tests 68k loops ran 3.5 to 5 times faster. 9,000 random 68k code blocks
gave the same results with both emulators, except one case where the DR
itself is wrong (flags of ADDX.B/W right after a CLR to memory): Apple's
code, the same on a real Mac with the DR (to be checked on the G4).

- Like a 68040 Mac with its caches on, and like a real PCI or later Power
  Mac, the DR keeps running a program's old code if the program changes its
  own code without telling Mac OS (no cache flush). Programs that ran on
  those Macs are fine.
- Try it on a copy of your disk image first.
- Intel processors (Intel Macs, Linux PCs): for tests only. 0.1.27 to
  0.1.37 kept the DR off there after Mac OS broke at start; two causes are
  found and fixed since: 0.1.28 (Intel Macs only: the JIT sent the DR's
  addresses to Mac OS's kernel data page) and 0.1.33 (all computers: after
  the DR rewrote one of its translations, the JIT could still run old code
  of a neighbouring one; Mac OS then crashed at start with "Mac OS jumped to
  address ffffffff", seen on a Mac mini M4 with 0.1.29 and in 13 of 17 test
  starts on Intel). In tests on Intel since, 4 starts of 66 still failed
  (a crash during startup, in translated code or "an error of type 3";
  starting again is enough). 0.1.38 lets you switch
  it on there again, for tests on a copy of your disk; leave it off for
  real work. The window title ends with "68k DR on" while it runs. If the
  DR crashes in its own code, the setting turns itself off for the next
  start. A setting left on by a test before 0.1.27 is turned off once, with
  a message, at the first start of 0.1.38 on an Intel processor; tick it
  again for tests (it then stays on).
- Windows (since 0.1.49; for tests, as on Intel): the DR runs on the exact
  interpreter there (Windows has no JIT). In tests 68k loops ran 2.3 to 5
  times faster with it, and Mac OS started as fast as without it. That
  needed a fix of 0.1.49 for every computer: the interpreter recorded each
  block of PowerPC code as starting where the emulator was last entered, so
  each cache flush threw away nearly all its decoded code. The DR flushes
  thousands of times a second: Mac OS took 8 times longer to start with the
  DR on the interpreter before (also on Linux and macOS with the JIT off).
- Linux: until 0.1.24 the boxes of the settings window's JIT tab did
  nothing (they were not connected, in SheepShaver's GTK3 window too):
  ticking the DR box did not switch it on. Fixed in 0.1.24.
- The first lines of a profile say which 68k emulator ran, and how much of
  the 68k time went to translated code. First measure (Mac mini M4):
  Distiller 74 s with the usual emulator, 60 s with the DR.
- 0.1.55, Intel: 20 starts in a row with the DR on, all clean (Linux engine,
  JIT; the 4 failures of 66 were seen before the fixes of 0.1.41 to 0.1.50).
  Alex runs it for real work on a Mac Pro 2013 (QuarkXPress print 48 s with
  it, 80 to 86 s without) and a Mac mini 2018.

## Memory copies by your computer (BlockMove)

Mac OS and its programs copy blocks of memory all the time with
BlockMove and BlockMoveData (in tests, about 3,700 calls a second while Mac
OS starts and runs the Finder; 1 to 4 % of the PowerPC time in profiles of
Photoshop and Distiller). Since 0.1.46 the copies asked by PowerPC programs
are made by your computer's own memory copy instead of Mac OS's PowerPC
routine: in a test with 64 KB blocks, 41 GB/s instead of 4 GB/s.

- Anything unusual still goes to Mac OS's own routine, unchanged: a block
  outside the Mac's memory (low memory kept apart on Intel Macs, the ROM, the
  screen), another ROM than 1.6, or an extension that replaced the routine.
- BlockMove (not BlockMoveData) may move program code: it still ends with
  Mac OS's own cache flush, as on a real Mac, so the JIT and the 68k DR
  emulator forget the old code there.
- Setting "Copy memory blocks by this computer (BlockMove)" (Emulation tab of
  the settings window), `nativeblockmove true` in the settings file. On by
  default; `nativeblockmove false` gives back Mac OS's routine.
- The profile says how many copies were made this way and how many went to
  Mac OS's routine.
- 68k programs (their BlockMove trap) still use Mac OS's routine.

## Disk cache searches by your computer

Mac OS 9.0.4's File Manager keeps its disk cache (8 MB by default: 16,000
blocks of 512 bytes) in one list, and each open file's cached blocks in a
list of its own, sorted by block number. Its 68k code walks these lists
block by block: to write one file's changed blocks (FlushFile, Close) or to
drop some of them (shortening a file), it walks the whole cache; to find a
block of a file, or the place for a new one, it walks that file's list from
its start. A program that writes a big file and flushes it often, or reads a
big file here and there (Acrobat, databases, page layout), spends much of its
time there: QuarkXPress printing to a file spent about 60 of its 86 s in this
part of the File Manager (Mac Pro 2013, DR off, profile of 7 Dec); in the lab
a 4 KB read at a random place of a 24 MB file took about 0.5 ms, most of it
walking that file's list.

Your computer does these searches: since 0.1.55 the three walks of the whole
cache, since 0.1.56 the two walks of a file's own list. The head of each loop
is one ShapeShiftShaver instruction that finds the block the loop would have
stopped at, with the same tests; what Mac OS then does with that block is its
own code, unchanged. In tests a FlushFile took 0.52 ms instead of 0.81,
shortening a file 0.20 ms instead of 0.55 (0.1.55), and 4 KB reads at random
places were 2 to 3 times faster (0.1.56: 3,000 reads in a 24 MB file 0.45 s
instead of 1.46 s, in 3 MB 0.19 s instead of 0.41 s; writes and deletes
unchanged). Files written, flushed, overwritten, shortened and read back were
byte for byte the same, with and without the DR emulator, and with small and
large disk caches; the disk checks (fsck) found nothing.

- Setting "Disk cache searches by this computer" (Emulation tab),
  `fastcachescan true` in the settings file, on by default.
- Only where these loops are found exactly (Mac OS 9.0.4's System file);
  anything else is left as it is. The profile says how many loops were found
  and how many searches were made this way ("File Manager disk-cache
  searches").
- Mac OS's disk cache size: keep the default (see "Setting up Mac OS 9").

## What is different from SheepShaver

Checked against a real Mac mini G4 (PowerPC 7447A) with ShapeShift Probe,
19,668 processor tests (`tools/probe`): wrong results went from 516
(SheepShaver 2.5) to 0, and wrong status flags (FPSCR, CR, XER) to 0, on
Apple silicon, Intel (interpreter and JIT), Linux and Windows alike. Where
the PowerPC books leave a result free, ShapeShiftShaver gives the G4's own
bits too (all six estimate instructions, XER bits 16-23, stores of tiny
doubles): 13 cases differ, all computed on the G4 by Mac OS X's software
(Java-mode AltiVec denormals), not by the chip (0.1.7).

Basilisk II (68k Macs) lives in the same repository and shares about half of
SheepShaver's source files (network, disks, screen, mouse and keyboard,
settings window): fixes there serve both. Since 0.1.28 every change also
builds Basilisk II on Linux, so that a ShapeShiftShaver change cannot break
it unnoticed.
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
  fadd, fsub, fmul, fdiv run as host code, still exact (0.1.5); fadds,
  fsubs, fmuls, fdivs too (0.1.54, ~3.6 times faster each), and on
  processors with FMA3 the fused multiply-add family (fmadd, fmsub,
  fnmadd, fnmsub and single forms, 0.1.54). The rare cases (half-way,
  tiny or huge results, the first inexact result) still take the exact
  code: same bits and same FPSCR flags.
- Fused multiply-add (fmadd, fmadds, AltiVec vmaddfp, 0.1.53): on Intel
  processors without FMA3 (Mac Pro 2013, Mac mini 2012) the system's
  maths library did it in software, ~260 ns each: float code ran ~100
  times slower than on a G4. Now FMA3 when the processor has it, else an
  exact integer method: 7 to 20 times faster, the same bits (140 million
  cases checked against the maths library, in every rounding mode).
- Mac OS's clock (TickCount) keeps real time (0.1.56): a 60 Hz tick that
  came while Mac OS was still busy with the previous one was lost (1.5 to
  2.5 % of them on a busy Mac Pro 2013, measured by GaiaVoyage's probe;
  0 % on a G4). Lost ticks are now added at the next one; the profile counts
  them.
- Tiered JIT (0.1.6): code is interpreted until it has run 50 times, then
  compiled. Compiling costs about 30 runs, and most of boot and of the
  user interface runs only a few times: the old JIT compiled it anyway.
- Profiler: `profile true` in the settings file writes where the time goes
  (68k code, FPU, AltiVec, disk/network...) to ShapeShiftShaver-profile-*.txt.
- Idle (0.1.8, 0.1.10): the host processor rests only after 50 ms of Mac
  OS idling, so programs that yield often run at full speed; time spent
  inside Mac OS's own idle routine is not taken for work. Mac OS time
  follows the host clock either way. Keep "Allow CPU to idle" ticked (the
  default; setting `idlewait true`): unticked, ShapeShiftShaver uses the
  processor all the time even when Mac OS waits for you, and profiles
  cannot tell waiting from work.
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
- JIT and rewritten code (0.1.12): a conditional branch in the last word of
  a page is no longer linked straight to the next page's code; when only
  that page was rewritten, the old code kept running (a SheepShaver bug,
  test_smc case 5 fails on SheepShaver too).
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
- Screen (0.1.12): your screen's size, 1/2 and 1/3 in Monitors; whole
  pixels in full screen when the size divides the screen, sharp otherwise
  (0.1.39: also below x1.41), or the "Scaling" setting's choice (see
  "Screen sizes and full screen").
- Profiles (0.1.12): a "hang watch" notes long stretches with no idle call
  (the pointer moves, clicks do nothing) and where the processor was.
  0.1.13: "Profile the next session (once)" (on after each install, then
  off by itself) and "Profile every session" in the settings. Since 0.1.48
  every session writes one by default (switched on once in older settings
  files; "No profile" chosen after that stays): a freeze or crash is then
  never missed. The file goes
  into the shared folder (the UNIX disk in Mac OS) when it is a folder of
  its own, named with the version, the computer and the system, e.g.
  ShapeShiftShaver-0.1.13-profile-macpro2013-Linux-x86_64-20261205-101500.txt;
  network traffic counted. Cost: about 1 % of one core while Mac OS works.
- Profiles (0.1.22): "Session end" says why the session ended (Mac OS shut
  down, Ctrl+Esc, window closed, restart); "not yet" in a file left behind
  means a crash or a force quit. A list of network events with their times:
  connections made, failed or lost (and why), Open Transport opening or
  closing the network driver, packets nobody takes, packets that wait.
  Packets per second in the timeline (a connection being tried shows there).
- Profiles (0.1.21): which 68k emulator ran and its shares; the hottest
  16 bytes of each hot 68k block and the ROM trap they belong to (a wait
  loop, a string loop...); how many Mac OS clock ticks (60 a second) were
  lost; network: how long until Mac OS's network interrupt ran, and the
  shape of TCP traffic (bursts each way, who waited, windows).
- Network (0.1.21): arrived packets are handed to Mac OS before the 60 Hz
  work (screen drawing), not after it.
- Version in the window titles and in the macOS app's name.
- Own identity (name, settings, bundle id; on Windows too), version 0.1.13.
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
The settings window uses Dear ImGui by Omar Cornut and contributors (MIT
licence, BasiliskII/src/SDL/imgui/LICENSE.txt).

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
