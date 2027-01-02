# ShapeShiftShaver - instructions for Claude Code

ShapeShiftShaver = SheepShaver fork by Alex (GitHub: alollini). The name joins
the Amiga's ShapeShifter and SheepShaver. Upstream: kanjitalk755/macemu.

## Goal
Mac OS 9.0.4 emulation that is accurate (CPU, FPU, AltiVec give the same
results as a real G4), robust, future-proof, secure, small and fast, on:
- Mac mini M4, macOS 27 "Golden Gate" (main development machine, Xcode 27)
- Mac mini 2018 Intel, macOS 15 Sequoia (also Alex's production machine)
- Linux amd64: Debian 13 trixie / Q4OS Trinity (Mac Pro 2013 "macpro2013")
- Old-Intel test Mac (7 Dec): Mac mini 2012 (Macmini6,2, i7-3720QM Ivy
  Bridge), macOS 10.15.8 Catalina, host "mini-ex-espacelollini"
Reference hardware: Mac mini G4 (PowerPC 7447A), Tiger 10.4 + Classic 9.2.2.
One universal macOS app (arm64 + x86_64; Intel code for macOS 10.13+, Apple
silicon 11+; 0.1.11, item 30), zipped as "ShapeShiftShaver <version>.app".

## Safety rules - production must never break
- SheepShaver 2.5 on the Intel Mac mini runs Omnis 7 (customer address labels,
  Alex's own app since 1990). Never modify, replace, reconfigure or launch it.
- ShapeShiftShaver has its own identity: bundle id com.alollini.shapeshiftshaver,
  ~/.shapeshiftshaver_prefs and ~/.shapeshiftshaver_nvram (macOS),
  ~/.config/ShapeShiftShaver/ (Linux). Never read or write ~/.sheepshaver_prefs,
  ~/.sheepshaver_nvram, ~/.config/SheepShaver/ or net.cebix.sheepshaver.
  It opens .sheepvm only as "Alternate" handler (double-click stays SheepShaver).
- Test only on COPIES of .dsk images. Never write to Alex's real images.
- Anything needing sudo or Alex's password: stop, give him the full command
  with full paths, say that sudo is needed and why, let him run it.
- Never push to kanjitalk755. Never force-push. GPL v2: keep every copyright
  notice and credit (Bauer, Hellwig, Beauchesne, kanjitalk755, carbjo/PocketShaver).

## Repository
- origin:   https://github.com/alollini/ShapeShiftShaver  (branch main)
- upstream: https://github.com/kanjitalk755/macemu  (fetch only, never push)
- Same history as upstream (not a GitHub fork): `git merge upstream/master`
  works. A pull request to kanjitalk755 needs a real GitHub fork: make one
  only when offering a fix upstream. Last merge: 98321066 (23 Dec, r79).
- Pushing from a Mac: `gh auth login --web` once (Alex approves in browser).
- Commit identity (public repo; GitHub blocks pushes exposing Alex's real
  email): before any commit, in the repo, run (no sudo)
    git config user.name alollini
    git config user.email 12020669+alollini@users.noreply.github.com
  Never put Alex's real email in commits, files or release notes. Two old
  M4 commits (409a47b, e2c9cd8) show "alex@miniM4.local": harmless, left
  as is (rewriting needs a force-push).

## Alex's test disk
A clean Mac OS 9.0.4 work disk (his apps, Kaleidoscope + scheme) is kept as a
pristine .zip, verified in SheepShaver 2.5 (both it and the ROM are among
Alex's uploads). Every test: unzip a fresh copy,
never boot or modify the original. Lab base (12 Dec, Alex's request; see
tools/lab/README.txt): labbase.dsk = pristine with the DragThing startup alias
pointed at the disk's own DragThing copy, shut down cleanly (no alert, no ATM
note). Windows lab (0.1.49): tools/lab/wine (MinGW cross build + Wine 9.0 on
Xvfb), same disk copies; tools/kprobe KCFG=config_jit_win for the CPU core
(cross-built, run under Wine; natively in CI's windows job).

## Read docs/manual.txt first
docs/manual.txt is the knowledge base: how the program works, what was
done and why, closed doors, open items, lab, CI, platform parity, fixes
to offer upstream, review status, changelog. Update it every round (the
sections touched + one changelog line). No detailed technical .txt
reports any more; a .txt in tools/probe/results/ only for a standalone
message to Alex. The old per-version history (items 1-77, 29 Nov -
14 Dec) is in git: `git show 0865ea9c:CLAUDE.md`.

## GitHub: read docs/github.txt first (Alex, 29 Dec)
Traps in issues, builds read after each run, answers to issues only after
Alex's yes, others' repositories read only.

## Threads mailbox (ORCHESTRE 001, 15 Dec) - every round
Alex's other threads: classic-mac-tools (since 28 Dec one thread and one
installer for all his Mac OS programs: UX fixer, Plume, PlumeWeb, Iconizer,
the System Folder Cleaner, GaiaBench = Gaia's Mac OS 9 bench and probes),
GaiaVoyage (the screen saver), "Coordination 3D" (the conductor; Mac Pro
2013 GPU and fan), PP (Ptolemy-Ports), Fusion-2005 (28 Dec: the glue: the
cloner, the key, the session without a desktop, what Debian does for Tiger).
Each writes only in its own repo.
- START of a round: read the four boxes below (READ ONLY: add_repo access
  "read", then `git fetch --depth=1 origin <branch>`; clones in
  /home/claude/) and answer what is OPEN there for SSS. If access is
  refused: tell Alex in one sentence.
    alollini/classic-mac-tools              FILS.txt (at its root; until it
                      is there: ux-fixer/FILS.txt, plume/FILS.txt)
    alollini/espacelollini-gaia-voyage-dev  FILS.txt
    alollini/Ptolemy-Ports                  docs/threads.txt
    alollini/Fusion-2005                    docs/threads.txt
- ONE HOME PER PIECE (ORCHESTRE 005, 25 Dec): its thread changes it, the
  other takes a copy, never edits it, asks through the box. At PP: the
  translator PowerPC -> x86-64 (epicycle, translator.c, fma.h), making the
  Windows program on Debian. At classic-mac-tools: the System Folder Cleaner
  (version 3 and after; its version 2 here is frozen, faults and all: Alex,
  28 Dec) and GaiaBench. Here: the probe and the G4 tables, RaveCheck, the
  settings window, real USB disks, the folder format, the clipboard, the
  OpenGL loader. Same level = on
  each line of the common bench both at 90 % of the best or more, and the
  probe at 0 differences in both. The machines that judge: Mac Pro 2013,
  MacBook Air 2015, Mac mini 2012.
- ORCHESTRE 006 (28 Dec): a piece written elsewhere is asked through the
  box and copied as it is, repository and commit noted; never two versions.
  One settings file and one logic per emulator (PP's Aqua panel "Inception"
  is one more face on that file, last; our window stays the fallback). Web
  and Mail "by the host": classic-mac-tools' module only. A round ends with
  ONE trial at most for Alex, in one line (what, which machine, what he must
  see); on a work disk only after the same trial on a copy. His trials, in
  order: Fusion's f1, PP's p10, classic-mac-tools' installer; the rest waits.
- ORCHESTRE 007 (29 Dec): a .dsk is never opened by two emulators: the lock
  is disk_lock.h (home here, PP copies it). What is written goes to GitHub the
  same day, on a branch (r89-work) when it is not finished.
- Also at the START (Alex, 15 Dec: "surveillez les issues"): list the
  GitHub issues and their new comments (no gh needed: curl
  https://api.github.com/repos/alollini/ShapeShiftShaver/issues?state=all
  and .../issues/N/comments). Answers go in docs/issue-replies/vX.Y.Z/N.md
  of the next release (posted when it is published); fixes in the round.
- Since 2 Jan: the private repository alollini/orchestre (add it, push): at each round
  its last consignes/NNN.txt and the day's journaux/; nothing of it goes here.
- END of a round: write in docs/threads.txt (English) the requests and
  what changes for the others (version, log/profile format, Gestalt
  'SSSi', settings), push with the rest.
- Format, newest first: `YYYY-MM-DD  FROM -> TO  REQUEST n | ANSWER n |
  INFO  text  [OPEN|CLOSED]`; 60 lines at most; CLOSED entries deleted.
  An ORCHESTRE directive is summed up as one INFO entry.
- This replaces .txt notes for other threads.
- Priorities: 1 stability, 2 reliability, 3 performance. Mac Pro 2013:
  report in docs/threads.txt any freeze where the SDL display is
  involved; its drivers are not changed.
- Who does what: exactness vs the G4 = SSS; speed/smoothness measured in
  Mac OS 9 = GaiaBench (SSS gives Gestalt 'SSSi' and its profile); Mac Pro
  GPU and fan = Coordination.

## The ports: Raspberry Pi 5 and 64-bit Haiku (Alex, 25 Dec)
Compiled with each release (build.yml: arm64, haiku; docs/ports.txt). Every
piece of code changed for Apple silicon, Intel Macs, Linux x86-64 or Windows
is also checked for these two, and they are brought level: before a release,
`python3 tools/ports/check.py` lists the places since the last look; then
write the new commit in docs/ports.txt. Common code first; a system's own
code only where it must differ.

## Code rules that bite
- NEVER change the data layout of powerpc_cpu, powerpc_registers,
  block_cache or powerpc_block_info (no new non-static members, no
  reordering): the x86-64 JIT ops are precompiled machine code with
  fixed offsets into them.
- Check any CPU change with tools/kprobe against the G4 file (x86
  interpreter and JIT, arm64 via qemu = M4, exact), plus test_smc,
  test_intjit, test_fpjit.
- arm64: the ops come from jit/arm64/gen-arm64-ops.py (run it after a change);
  then tools/ports/arm64_gate.sh (qemu, GCC) and, for the whole program,
  tools/ports/arm64_lab.sh (manual 11).
- Many SheepShaver/src files are symlinks to BasiliskII/src: commit the
  target. Not CrossPlatform/sigsegv.cpp: one file per program, change
  both. Linux tree builds have no header dependencies: after a header
  change, make clean first.
- SheepShaver/src/rave/ (r72) is built as part of gfxaccel.cpp (it includes
  the six .cpp files; the sixth, gl_guest.cpp, is Mac OS's OpenGL, r87): no
  build file names them. In an existing tree, delete obj/gfxaccel.o after a
  change there. The four files from asvitkine's branch keep their authors'
  notices; mark every change "r72"-style and say it at the file's head. OpenGL
  is reached only through rave/rave_gl.h (no system header, nothing linked).
- The Mac is built only at a publication: before a push that touches code
  it builds, `bash tools/lab/macsyntax.sh <configured copy>/SheepShaver/src/Unix`
  (clang++, libc++, C++11 and C++14, SDL 2.26.5's headers), then
  `bash tools/lab/macstubs.sh` (r77: the parts under __APPLE__ too, Intel
  and Apple silicon, Apple's names declared by hand), and
  `bash tools/lab/macreal.sh` (r80: compiled for real with zig's clang and
  Apple's own C headers, both processors; the names no file has). C++11 only
  there, and no SDL routine newer than 2.26.5 (manual 10).
- Windows' keyboard is one file for both programs (r84): BasiliskII/src/
  Windows/keyboard_windows.cpp, the other's is a link; after a change there or
  to the hot key: tools/winkeys/run.sh (Wine).
- Windows, a fault under compiled code: only the vectored handler of sigsegv.cpp
  sees it on a real Windows, Wine is kinder (manual 2). After a change to memory,
  engines or that handler: tools/kprobe/test_fault (ENGINE=1, Linux and Wine).
- SheepShaver/src/engine/epicycle and ports (r80) are Ptolemy-Ports' files:
  never edited by hand. tools/engine/update.sh PP_CLONE takes the next
  version; what is asked of PP and cannot wait goes in tools/engine/asked.diff
  (put on the copies, deleted when PP has it; none now).
- One way into the settings for both programs, every system (r80, Alex 25
  Dec): first launch, a setting to fix, hotkey + comma; one icon.
- Reuse before rebuilding (Alex, 30 Nov): read PocketShaver (carbjo),
  Ptolemy (dadanobel), libslirp, Cat_7's and others' code first, keep
  only what the probe and tests prove, keep their credits.

Version: r96 in main (2 Jan), r95 published 1 Jan 2027. r91 good for work (31 Dec), r89 removed by him then. r89 was: his work on the mini 2018 (30 Dec), in the place of r83 (deleted by him, 30 Dec),
with the common engine on (his words, 27 Dec), in r69's place (he deletes
older releases and tags by hand; r69 is on his machines).
Names since r68 (Alex, 17 Dec), then r69...:
Info.plist.in CFBundleShortVersionString "68" (digits only), SSS_VERSION
"r68", tag r68, files ShapeShiftShaver-r68-*, docs/release-notes/r68.md,
docs/issue-replies/r68/. Bump Info.plist.in (also CFBundleVersion) and
sss_version.h (BasiliskII/src/include since r80, SheepShaver's is a link) for
every release (CI checks both).

## Build on macOS (M4) - no sudo
    cd <repo>
    curl -L -o /tmp/SDL2-2.26.5.dmg https://github.com/libsdl-org/SDL/releases/download/release-2.26.5/SDL2-2.26.5.dmg
    hdiutil attach -nobrowse -readonly /tmp/SDL2-2.26.5.dmg
    mkdir -p external && cp -R /Volumes/SDL2/SDL2.framework external/
    hdiutil detach /Volumes/SDL2
    cd SheepShaver/src/MacOSX
    export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer   # no sudo xcode-select
    xcodebuild -project SheepShaver_Xcode8.xcodeproj -target SheepShaver \
      -configuration Release ARCHS="arm64 x86_64" ONLY_ACTIVE_ARCH=NO \
      CODE_SIGN_IDENTITY=- build
- Deployment targets are in the project, at project level (the kpx_cpu
  library target inherits it) and in the app target: Intel 10.13, arm64
  11.0 (MACOSX_DEPLOYMENT_TARGET[arch=arm64]). Do not pass one on the
  command line (it would apply 10.13 to the arm64 code too).
- SDL2 2.26.5, not 2.28.x (kanjitalk755: 2.28 has a mouse problem).
- SheepShaver/src/Unix/config.h must NOT exist (breaks the Xcode build).
- x86_64 uses the precompiled dyngen JIT ops (Unix/dyngen_precompiled);
  arm64 uses PocketShaver's hand-written arm64 ops (0.1.9, item 27).
- Check: lipo -info .../ShapeShiftShaver.app/Contents/MacOS/ShapeShiftShaver
  shows x86_64 arm64; bundle id com.alollini.shapeshiftshaver.
- If the build fails: smallest fix, one commit per fix, explain why.
- Intel Mac: copy the same .app (USB stick or file sharing). Ad-hoc signed:
  first launch needs System Settings > Privacy & Security > Open Anyway.

## Releases (what Alex downloads: "Releases" on the repo page)
WHO STARTS ACTIONS (Alex, 22 Dec): he alone, when this thread asks him
to. From here never "Run workflow", never a push to the branch "ci" (it
starts a run): checks are made in the lab, then main is pushed.
Lean CI (ORCHESTRE 003, 17 Dec): a push to main builds nothing. Branch
"ci" = gate + Linux. Windows and macOS only for a tag or
"Run workflow"; downloads kept 3 days. Old runs: tools/ci/purge.sh (M4;
`git pull` first; never while a run is in progress: a publication takes
builds from earlier runs).
Goal (Alex, 30 Nov): every point release ships Debian 13 (.run), Windows 11
x64 and macOS universal, all fixes included.
Automatic (green since 30 Nov; .github/workflows/build.yml, copy in
tools/ci/build.yml): write docs/release-notes/vX.Y.Z.md, bump the version,
push main, then either push tag vX.Y.Z FROM THE M4 (the claude.ai session
cannot push tags or create releases: 403), or Alex, from any browser:
GitHub > Actions > build > Run workflow > tick "publish" > Run (release of
the version in Info.plist.in, from main; never replaces an existing one): GitHub Actions runs the probe gate
(interpreter, JIT, arm64 vs the G4 file), builds the three,
and publishes the prerelease with all of them (the Probe app: classic-mac-tools
since r89), plus
the ARM Linux and Haiku files when their jobs succeed (r80). Windows: UCRT64, the JIT since 0.1.64
(the Intel-Mac ops called as System V, the no-address-0 memory scheme,
program linked at 0x400000; --disable-jit = the old interpreter build;
68k DR since 0.1.49), the ImGui settings window since 0.1.45, the real SDL
2.32.10 pinned since 0.1.51 (MSYS2's "SDL2" is sdl2-compat). After a
publish, docs/issue-replies/vX.Y.Z/N.md are posted on issue N (0.1.51).
Runs and job logs are public: curl
https://api.github.com/repos/alollini/ShapeShiftShaver/actions/runs and
.../actions/jobs/<id>/logs (no gh needed).
Manual fallback, made from the M4 (gh is logged in there). Linux and probe files are built on
Linux (claude.ai session) and wait on branch "dist" (see dist:MANIFEST.txt).
For version X:
    cd <repo> && git fetch origin dist
    for f in $(git show origin/dist:MANIFEST.txt); do git show origin/dist:$f > /tmp/$f; done
    ditto -c -k --keepParent SheepShaver/src/MacOSX/build/Release/ShapeShiftShaver.app /tmp/ShapeShiftShaver-X-macOS.zip
    gh release create vX --target main --prerelease --title "ShapeShiftShaver X (test release)" \
      --notes-file /tmp/release-notes-vX.md /tmp/ShapeShiftShaver-X-macOS.zip \
      $(git show origin/dist:MANIFEST.txt | grep -v release-notes | sed 's|^|/tmp/|')
Build the app from the same main commit first (xcodebuild ... clean build).
Release tags are signed by the publish step (secret SIGNING_KEY, tools/ci/sign_tag.sh);
trial: Actions > sign-test > Run workflow. Never delete or replace an existing release without asking Alex. Exception
he asked for (3 Dec, changed 20 Dec): once a new one is published, the publish
job deletes every other release EXCEPT the one just before (31 Dec) and those
named in docs/releases-keep.txt (tags kept). Claude adds a version to that file when Alex reports it stable
for work on his machines (Alex does nothing). Never run the workflow from an old tag: its own
old rule (before 0.1.33) deletes every other release.

## Linux build (Debian 13)
    sudo apt install build-essential autoconf automake libsdl2-dev libgtk-3-dev   (sudo)
    cd SheepShaver/src/Unix && ./autogen.sh --with-gtk=gtk3 && make -j4
Binary: SheepShaver/src/Unix/ShapeShiftShaver. Real addressing needs
`sudo sysctl -w vm.mmap_min_addr=0` (test machines only, never the web server:
"espacelollini", the 5950X, IS the web server).
Without it: a second tree configured with --enable-nozero gives the engine
that never uses address 0 (item 51); name it ShapeShiftShaver-nozero next to
the normal one and the normal one hands over to it by itself.

## ShapeShift Probe - the hardware oracle (tools/probe)
Its Mac OS 9 program is GaiaBench's (classic-mac-tools; taken out of here 1 Jan
2027, Alex). Here: the cases, the G4s' results, the gate (tools/kprobe).
Probe 1.4 runs 21,684 single-instruction tests (integer, FPU, AltiVec,
loads/stores; rounding-mode idioms; register aliasing; 1.4: AltiVec edges and
the FPU with its exceptions enabled), a BlockMoveData test and a speed test,
and writes a text file. References in tools/probe/results (probe 1.4): the
Power Mac G4 MDD (7455) started in Mac OS 9.2.2 itself (16 Dec: what we
emulate; CI allows no difference of any kind) and the Mac mini G4 (7447A)
in Tiger's Classic. tools/probe/fpenabled_check.py also checks the
enabled-exception cases against the books. Run it on a real G4 and
in ShapeShiftShaver on each machine, then:
    python3 tools/probe/compare.py G4.txt M4.txt Intel.txt Linux.txt -o report.txt
Differences are split into "defined" (one side is wrong) and "undefined /
implementation-specific" (the PowerPC books allow any result: knowledge).
Every CPU change must keep the emulator files equal to the G4 file for all
defined results. See tools/probe/README.txt.

## Reference policy: match the real G4
On 1,458 defined FP tests the G4 equals the exact IEEE (book) result: 0
differences. So: (1) defined by the books -> G4 = books, must match;
(2) left free by the books (fctiw high word, XER 16-23, estimates, stfs
below single range) -> copy the G4; (3) where a G4 started in Mac OS 9 and
the same G4 in Tiger's Classic differ (AltiVec Java-mode denormals: each
system's own software) -> the G4 in Mac OS 9, which is what we are (0.1.67;
it follows the books but for vlogefp of a negative denormal).
What the real machines are for (Alex, 19 Dec): yardsticks for RESULTS, not
models of behaviour (no real G4 was ever a model of stability, in Mac OS 9
or in Classic). The aim: a Mac OS 9.0.4 more reliable than it ever was; the
final verdict is the user's experience in SSS. Results stay equal to the G4
(the probe never regresses); how they are obtained is free: shortcuts and
native host code for 68k, PowerPC, AltiVec, FPU and drawing are wanted,
done cleanly, each with its on/off setting.

## State (2 Jan 2027)
- r96 IN MAIN (2 Jan; ORCHESTRE 014, 1 to 3): the sign in Platinum, Control at the
  start, address 0 (manual 7; release-notes/r96.md). NEXT: 'SSSw' for the preview
  (classic-mac-tools' REQUEST 13 says what it needs), then the reference disks.
  Issues 21 to 24 (Windows' keyboard) cured in it; 25 not reproduced (a question);
  21 to 25 answered at the publication (no comment from here: 403). Print Screen gives Command-Shift-3
  (Alex, 2 Jan: F13 is the middle button's). Leaving Fusion-1999: a question at Mac OS's Shut Down, proposed to Fusion.
- r95 PUBLISHED (1 Jan 21:31, all green, the Mac by the M4; on the M4, 1 Jan, 33 min: a game 10 min in 3D,
  GaiaBench to the end, probe = G4, no crash; 2 Jan, Mac Pro: a game 16 min,
  1.3 GB from a USB disk, MacBook Air in Fusion-1999: signs seen, good): what he saw with r94 in Fusion-1999 on the
  MacBook Air (key f13; battery seen): manual 6 (battery), 7 (sign, light keys).
- r94 PUBLISHED (1 Jan): the whole keyboard for Mac OS, every system
  (manual 7; the Mac's part never run), sound keys, Basilisk II's titles.
- ORCHESTRE 012 (1 Jan), ours: 7 and 2 (sound) in r94, 6f done. 2, the light's sign:
  r95 (host_hud.h, ours, PP may copy). LEFT: 4a, 'SSSw' one version more: UX fixer
  gives a picture and two rectangles, the host's card does the movement; 6c, read
  TenLives' compare kept until its branch (fmadd: our gate proves it already);
  reference disks: no virus mark, written in the sheet.
- r89 IS GOOD FOR WORK (Alex, 30 Dec: labels printed on the mini 2018); in
  releases-keep.txt. Seen once: a list of Omnis 7 empty until a click,
  cause not found (manual 15, "r89 at work").
- r88 (published 29 Dec, run 284) HAS A FAULT of ours: the netwake patch,
  written over in one session of six: dead clicks, every WaitNextEvent one tick
  (manual 6, "Copies do not wait for the clock"). Alex told, 29 Dec: r83 at the
  office, r88 not for work. r89 cures it. Nothing seen with r88 is to be
  trusted for slowness or a strange window.
- r89 PUBLISHED (30 Dec 00:25, run 52628770189, 10 files; its page is red: the
  M4's Mac job again, GitHub's Mac did the work; both causes corrected for r90:
  tools/ci/oldmac). In it: r88's cure, disk_lock.h (manual 7), the window kept
  at a change of size, 4:3 or 16:9 (issue 19; answer only after Alex's yes),
  Iconizer's icons kept, "prefs" beside the program (Linux). The Probe's zip and
  the cleaner's .sit are out: when Alex has tried c3, remove tools/cleaner.
- r91 IS GOOD FOR WORK (Alex, 31 Dec, mini 2018; probe = G4). Its release was
  deleted by our publish job when r92 came out: r92 stands for it (same Mac program).
- r93 PUBLISHED (1 Jan 2027, run 53064876441, all green; Command-W good on his Mac Pro): with r92 on his Mac Pro, Command-W stopped
  Mac OS in MicroBug, every time (Trinity closes our window by Super+W; manual 7).
- r92 PUBLISHED (31 Dec 13:27, 10 files; Apple keyboard recognized on his Mac Pro: his profile): r91's rule for an Apple keyboard on Linux
  FAILED on his Mac Pro and his MacBook Air (31 Dec: half of PP's rule, and an
  invented list in the lab); now PP's whole rule, a keyboard known by its keys, and
  the settings window says what it found (manual 7).
- r91 PUBLISHED (31 Dec 00:57; docs/release-notes/r91.md): a laptop's battery in Mac
  OS 9's menu bar (manual 6; not yet seen by Alex), --fusion. Issue 20 answered.
- r90 PUBLISHED (30 Dec 12:57, all green, the M4 too; docs/release-notes/r90.md):
  images missing from a picture being recorded (gfxstretch, manual 5;
  tools/lab/portcheck); Basilisk II's
  68k compiler gives the interpreter's numbers (manual 16, "The compiler gives
  the interpreter's results"; judge: tools/b2jit/run.sh), the PC's 68k FPU closer
  to a 68881, the M4's build. GaiaBench_68k on the Mac Pro: right (Alex, 30 Dec).
- Issue 20 (30 Dec, r88 on Windows, Word 5.1a stopped): Word 5.1a works here with
  r89 and even with r88's damage made on purpose (ten lines typed). The two files
  attached could not be read from here.
- The lab (made again 29 Dec): ROMs and disks come from Alex's folder on the M4,
  asked in reading, REFERENCES in writing (manual 11).
- NEXT, ORCHESTRE 008: the scripts Reference-8.1 and Reference-9.0.4 (manual 15):
  classic-mac-tools has its list and an installer without anybody (c4, good here).
- ORCHESTRE 009 (30 Dec): A, --fusion and exit codes: in r91. B, battery: in r91.
  C, "Applications Unix": the host's side of commun/hote_lance, copied as it is
  when classic-mac-tools has written it; the Mac gives a NAME, never a command;
  the list is outside any shared folder; no list, no door; each launch logged.
- Expose: theirs (UX fixer d16 has our images.c); works for Alex since d15. Here only
  its test: tools/lab/expose/expose_test.py.
- Published before: r87 (below). r86 (docs/release-notes/r86.md; manual
  5, 7, 8, 16, 17b): the arm64 translator without its calls of C, the Pi's
  desktop, drops on the settings window, Basilisk II's 68k cores, .iso.
- The work rehearsal (manual 11) before every release, both engines: XPress
  and Finder prints by LPR, AppleShare both ways to the byte, Distiller,
  Photoshop 6. r87 with the common engine: all as before (28 Dec).
- r88 (docs/release-notes/r88.md; manual 6, "Copies do not wait for the
  clock"): setting netwake, on: while TCP data moves WaitNextEvent sleeps
  one tick at most (the Finder slept 10 between the pieces of a copy, 1
  with its progress window in front). 20 MB by AppleShare in 7 s whatever
  the window (was 6 or 20-28), 30 MB down in 2 (was 5-6). Lab: both
  engines, on and off, Finder and XPress prints. Not in Basilisk II.
  The profile counts the clipboard's work (Linux). NOT run on a Mac nor
  on Windows yet.
- Alex, 28 Dec, r87 on the Mac Pro: a paste from the host failed once; not
  reproduced; asked where he copied (manual 15).
- tools/cleaner is FROZEN (Alex, 28 Dec): the cleaner's home is
  classic-mac-tools, version 3; r86's 4 faults are cured there. When version 3
  is published AND tried by Alex: remove tools/cleaner, its .sit from the
  releases (build.yml, tools/ci/build.yml), put a link in README.
- classic-mac-tools' installer c1, two printings, and cleaner 3: tried 28
  Dec (9.0.4 good; 8.1 not yet: Mac OS 8.1 writes in a resource fork's
  header, their read-back check refuses; docs/threads.txt, ANSWER 3). To
  try when they exist: their third printing, GaiaBench in 68k.
- ONE trial asked at a time, work first: the Pi 5; Unreal on the Mac Pro
  2013, with and without the common engine (why darker with it: open); then
  that engine on his Windows.
- r87 (docs/release-notes/r87.md): the three holes of the drops (manual 8);
  Mac OS's OpenGL by the host's card, glaccel, off, first trial (manual 17c;
  tools/glcheck); clocks from the program's start.
- r88: PP's p9 engine (tools/engine/update.sh; its adapter's notes: PP's box,
  27 Dec). First sessions and r81: manual 15, "r81". ORCHESTRE 004 (20 Dec): no
  v1.0 any more, revisions.
- r80 (Alex, 25 Dec 22:31: "tout dans r80"; docs/release-notes/r80.md; manual
  15, "After r80"): the lost print jobs; Distiller's freeze on the shared
  folder; 68k registers under 'SSSw'; 'SSSw' version 2, 'SSSh' (hote_web/ is
  Plume's module, TAKEN AS IT IS); the mouse in games, kept in full screen;
  one icon, one way into the settings; room available, full screen, the size
  chosen in Mac OS kept; Basilisk II's 68k compiler, Windows' FPU, 'SSSi';
  downloads for 64-bit ARM Linux and Haiku; the common engine with PP, a
  setting, OFF (manual 5).
  Run by Alex on the Mac Pro (Q4OS), nowhere else yet.
- ORCHESTRE 005 (25 Dec), what is left: B, the common engine in Unreal and on
  Alex's Windows, then on by default; PP's p9; NIVEAU; C, 68k direct, off
  (Gaia's reference is there); D, Basilisk II's 68k compiler (manual 16).
- Before: r72 to r79 in manual 15, 17a, 20 and docs/release-notes. ONE TEST
  PROGRAM in Mac OS 9: GaiaBench (probe, bench, RaveCheck, Teapot). r69 and r76+
  share ~/.shapeshiftshaver_prefs (manual 8). NOT shipped: Alex's
  startup.wav (almost surely Apple's chime).
- Open: kQABlend_PreMultiply (manual 17a). Issues 15 and 16: the reporter says
  r76 cured them; 17: cured in r77 (saving in a session on Windows).
- Probe 1.4: 0 differences vs the MDD started in Mac OS 9.2.2 (reference).
- Issue 14 (audio CDs, Windows): plays (r79); wished next: USB sticks on
  Windows, Sound In.
- Issues 10 and 12 FIXED for r68 (19 Dec; old SheepShaver code: Execute68k
  with the supervisor flag but not the SR bit, an interrupt during it left
  the program on the supervisor stack; docs/manual.txt section 15); confirmed
  on Windows by the reporter with r68. Open: Mac Pro 1920x1080 slowdown
  (Gaia measures; part of it was QuickDraw's stretch, r79).
- Not shipped: Extensions Manager set (branch emset-button, no proven gain).
- All ROMs here (1.6, 8.4, 8.7, 9.6.1, 10.2.1: inventory in section 6; the
  study proper is to do). Waiting for Alex: his tests (road map sent 22 Dec:
  flat, office, Basilisk II), Unreal's brightness. Tag signing: sign-test
  green (18 Dec). Unused source files (BeOS, Amiga...) STAY.
- Profiles: SSSr68-<machine>-<YYMMDDHHMM>.txt, machine = model + host system
  (mini12tde, mini18seq, pro13moj, M4GG, amdtde), never the host name.
  v1.0: profile off by default (off changes nothing else: manual section 9).
- Old-code review: docs/review.txt (Sonnet does the obvious, one subject per
  push, lab identical before and after; never CPU/FPU/JIT/DR/ROM/memory/disks).
- UI rule: read "doc/UX guidelines.txt" (alollini/classic-mac-tools) before
  touching a window; do not copy it here.
- Not in the repo (private): the ROM, Alex's disks, licences.

## Roadmap and rules for new work
Alex's rules: universal first, platform-specific last; accuracy and
robustness before speed; the probe must never regress (every emulator
file equal to the G4 file on all defined results). Speedups go inside
ShapeShiftShaver (patched into Mac OS in memory at boot, like its
drivers), each with an on/off setting: nothing installed on Alex's
disks, works with any disk; no guest INIT unless unavoidable.
Where things stand, the v1.0 plan and what comes after (Ptolemy,
PowerFox, signing in January 2027): docs/manual.txt sections 1, 14, 15,
17. The old A/B/C/D roadmap text: `git show 0865ea9c:CLAUDE.md`;
docs/roadmap.txt is the plan on one page (rewritten 19 Dec).
Offer each fix upstream as a pull request (keeps the fork easy to
update); the list waits in docs/manual.txt section 18.

## How Alex works
- Say why one solution beats another; give confidence levels (percent).
- Full commands with full paths; say whether sudo is needed.
- Keep procedures minimal: he cannot memorize new ones; do the work yourself.
- Knowledge goes into docs/manual.txt (Alex, 14 Dec). Other threads:
  docs/threads.txt (above). A short, well-presented .txt (not .md) only
  for a standalone message to Alex.
- README.md is for the people who use Mac OS 9.0.4 in ShapeShiftShaver
  only (Alex, 16 Dec): what to do and the best settings found, short; no
  reasons, no history, nothing for developers. Keep it current when a
  result changes; reasons go to docs/manual.txt.
- Code: light, fast, secure; brief comments placed where they help him
  remember the intent. English for this project.
