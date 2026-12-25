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

## Threads mailbox (ORCHESTRE 001, 15 Dec) - every round
Alex's other threads: GaiaVoyage (screen saver + the Mac OS 9 probe and
bench: speed and smoothness measurement), "Coordination 3D" (the
conductor; Mac Pro 2013 GPU and fan), PP (Ptolemy-Ports), UX fixer, Plume
+ Iconizer. Each writes only in its own repo.
- START of a round: read the four boxes below (READ ONLY: add_repo access
  "read", then `git fetch --depth=1 origin <branch>`; clones in
  /home/claude/) and answer what is OPEN there for SSS. If access is
  refused: tell Alex in one sentence.
    alollini/espacelollini-gaia-voyage-dev  FILS.txt (private)
    alollini/Ptolemy-Ports                  docs/threads.txt
    alollini/classic-mac-tools   ux-fixer/FILS.txt, branch ux-fixer-d11
                                 plume/FILS.txt, branch plume-web-hote
- ONE HOME PER PIECE (ORCHESTRE 005, 25 Dec): its thread changes it, the
  other takes a copy, never edits it, asks through the box. At PP: the
  translator PowerPC -> x86-64 (epicycle, translator.c, fma.h), making the
  Windows program on Debian. Here: the probe and the G4 tables, the
  settings window, real USB disks, the folder format, the clipboard, the
  OpenGL loader. Same level = on each line of the common bench both at 90 %
  of the best or more, and the probe at 0 differences in both. The
  machines that judge: Mac Pro 2013, MacBook Air 2015, Mac mini 2012.
- Also at the START (Alex, 15 Dec: "surveillez les issues"): list the
  GitHub issues and their new comments (no gh needed: curl
  https://api.github.com/repos/alollini/ShapeShiftShaver/issues?state=all
  and .../issues/N/comments). Answers go in docs/issue-replies/vX.Y.Z/N.md
  of the next release (posted when it is published); fixes in the round.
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
  Mac OS 9 = Gaia (SSS gives Gestalt 'SSSi' and its profile); Mac Pro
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
- Many SheepShaver/src files are symlinks to BasiliskII/src: commit the
  target. Not CrossPlatform/sigsegv.cpp: one file per program, change
  both. Linux tree builds have no header dependencies: after a header
  change, make clean first.
- SheepShaver/src/rave/ (r72) is built as part of gfxaccel.cpp (it
  includes the five .cpp files): no build file names them. In an existing
  Linux tree, delete obj/gfxaccel.o after a change there. The four files
  from asvitkine's branch keep their authors' notices; mark every change
  "r72"-style and say it at the file's head. OpenGL is reached only
  through rave/rave_gl.h (no system header, nothing linked).
- The Mac is built only at a publication: before a push that touches code
  it builds, `bash tools/lab/macsyntax.sh <configured copy>/SheepShaver/src/Unix`
  (clang++, libc++, C++11 and C++14, SDL 2.26.5's headers), then
  `bash tools/lab/macstubs.sh` (r77: the parts under __APPLE__ too, Intel
  and Apple silicon, Apple's names declared by hand). C++11 only there,
  and no SDL routine newer than 2.26.5 (manual 10).
- Reuse before rebuilding (Alex, 30 Nov): read PocketShaver (carbjo),
  Ptolemy (dadanobel), libslirp, Cat_7's and others' code first, keep
  only what the probe and tests prove, keep their credits.

Version: r80 (2026.12.25), in main, to be published by Alex; r79 (23 Dec)
under test at his office; r69 kept: his production version on the mini 2018.
Names since r68 (Alex, 17 Dec), then r69...:
Info.plist.in CFBundleShortVersionString "68" (digits only), SSS_VERSION
"r68", tag r68, files ShapeShiftShaver-r68-*, docs/release-notes/r68.md,
docs/issue-replies/r68/. Bump Info.plist.in (also CFBundleVersion) and
sss_version.h for every release (CI checks both).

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
"ci" = gate + Linux + Probe app. Windows and macOS only for a tag or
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
(interpreter, JIT, arm64 vs the G4 file), builds the three and the Probe
app (Retro68 container), and publishes the prerelease with all of them, plus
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
job deletes every other release EXCEPT those named in docs/releases-keep.txt
(tags kept): only the release under test and those that proved stable for
work stay. Claude adds a version to that file when Alex reports it stable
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
A Mac OS app (1.4) that runs 21,684 single-instruction tests (integer, FPU, AltiVec,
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
defined results. Build of the probe: Retro68 (Linux), see tools/probe/README.txt.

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

## State (25 Dec 2026)
- Published: r69 (kept: Alex's production version on the mini 2018) and r79
  (23 Dec; good on the Mac Pro and the M4). r80 is what he tries at the
  office, in place of r79 (Alex, 25 Dec): labels from Omnis, XPress to the
  Canon, Distiller. Publishing r80 takes r79 off the page.
  ORCHESTRE 004 (20 Dec): no v1.0 any more, revisions.
- ORCHESTRE 005 (25 Dec), in this order: A. r80, safe and quick, nothing
  risky on; B. the common engine with PP on x86-64, a setting, off
  (manual 15); C. 68k direct, when Gaia's 68k probe exists, off; D.
  Basilisk II's 68k compiler tried, then on. ONE trial asked of Alex at a
  time.
- r80 (in main): games that read the mouse themselves (InputSprocket:
  Unreal; manual 7, "Games that read the mouse"), capture by itself
  (autograb) or by hand (Ctrl+Alt+G, on a Mac Control-Option-G); hot keys
  count from the press; 640x480 and 800x600 "safe" for DrawSprocket;
  addresses past 4 GB (Linux engine with address 0); the print jobs that
  never reached the printer: found, reproduced, cured (manual 7,
  "Printing"); 68k code that calls 'SSSw' lost its registers since r76
  (manual 6, "68k code run inside native code": UX fixer d11 crashed Mac
  OS), cured; 'SSSw' version 2 for UX fixer's Expose; 'SSSh', the web by
  the computer for Plume and PlumeWeb: SheepShaver/src/hote_web/ is
  Plume's module, TAKEN AS IT IS (corrections in classic-mac-tools,
  commun/hote_web/); a fault's author named in the profile; the ports in
  the releases: 64-bit ARM Linux (Raspberry Pi 5) and Haiku x86-64
  (docs/ports.txt; jobs arm64 and haiku, never required).
  First "Run workflow" WITHOUT publish (their first run on GitHub, and
  essai.sh mac's), read its logs, then the one with publish.
  NOT run: a Mac, a real Windows, a real Pi, a real Haiku computer, Unreal
  itself. Waiting for Alex: those; Speedometer's crash on the M4 (manual
  15, "After r80").
- r79: manual 7 (Screen, Time,
  Audio CDs, Free space), 6 (gfxstretch), 15 "After r79". Presses against
  the edges in full screen on macOS (SDL's window is resizable there),
  with a second net (macos_edge_press); the Time Manager's thread on macOS
  lost wake-ups (tasks seconds late): one thread for macOS and Linux,
  upstream's way; audio CDs heard on Windows and Linux (issue 14), .cue
  images in every build (BINCUE on by default); UNIX tells the real free
  space; stretched CopyBits partly hidden or over the whole screen;
  Basilisk II's screen below its RAM (a black window, Windows and Linux;
  manual 16); merged with upstream up to 98321066 (ea8daf51, one uae_cpu,
  set aside).
  NOT run: anything of it on a Mac; a real CD drive; a real Windows.
- r77, published 22 Dec: the old SheepShaver code read to its end
  (docs/review.txt; release notes; manual 5-8, 19). The two that matter
  most: the rare crashes with the DR on (execute_68k ran with cr1.eq off:
  the DR not told of code changes; provoked with a 500 us tick, 5 crashes
  and 9 dead starts in 32 before, none in 112 after); Apple silicon: the
  full code cache emptied under an outer run (our port of 0.1.9). The
  UNIX folder answers as an HFS disk (tools/lab/fscheck). Run on the M4
  (inside r78) and the Mac Pro; not on a real serial port or CD.
- r76: startup_default.wav (played only when the user has no startup.wav);
  the host's pointer shown over an inactive window; Gestalt 'SSSw' for UX
  fixer (manual 6). r69 and r76 share ~/.shapeshiftshaver_prefs: r76
  writes jit68k and raveaccel true there (manual 8).
- r75: ravebright; Basilisk II at SSS's standard (manual 16): settings
  window, Linux and Windows downloads, 4 KB in flight toward its 68k OT;
  keyboard type ANSI/ISO (issue 16); AutoPlay answered (issue 15); a disk
  held by another program is said so (issue 17).
  Alex's M4 copy profile decides on Mac OS's 30 ms TCP turn (manual 15).
  NOT shipped: Alex's startup.wav (almost surely Apple's chime).
- r74 (Alex tested on the M4, 21 Dec: "complete the DR and make
  it reliable; go on with the old-code review"): the profile counts the
  DR's drops of all its translations and why; lab, XPress: 3.5 a second,
  asked by CPUSHA (Mac OS's cache flush) from one PowerPC resource's 68k
  stub; upper bound of the gain 6 % of 68k time there. Setting jit68kmap
  (off): the DR's map of translated code. compile_chain_block fault put
  right. The 21 Dec Mac Pro DR crash: very likely r77's DR cause (75 %).
  NEXT (manual 15): Alex's profiles decide on "keep unchanged
  translations at a drop"; why the interpretive emulator keeps 30 % with
  the DR on.
- r73 and r72, PUBLISHED 21 Dec: raveaccel and jit68k ON by default, a
  settings file from before switched once (defaults73); the RAVE engine
  (manual 17a): Sierra Burkhart's engine and RandoOnSteam's OpenGL
  renderer from asvitkine's branch, in SheepShaver/src/rave/. A game's
  first try is read in the profile's "RAVE" lines. ONE TEST PROGRAM: Gaia
  r27 holds the probe, the bench, RaveCheck and the Teapot's timed part.
  Then: Ptolemy amd64.
- Open: kQABlend_PreMultiply (manual 17a). Issues 15 and 16: the reporter says
  r76 cured them; 17: cured in r77 (saving in a session on Windows).
- Probe 1.4: 0 differences vs the MDD started in Mac OS 9.2.2 (reference).
- Issue 14 (audio CDs, Windows): done in r79, the reporter to confirm.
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
