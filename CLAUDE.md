# ShapeShiftShaver - instructions for Claude Code

ShapeShiftShaver = SheepShaver fork by Alex (GitHub: alollini). The name joins
the Amiga's ShapeShifter and SheepShaver. Upstream: kanjitalk755/macemu.

## Goal
Mac OS 9.0.4 emulation that is accurate (CPU, FPU, AltiVec give the same
results as a real G4), robust, future-proof, secure, small and fast, on:
- Mac mini M4, macOS 27 "Golden Gate" (main development machine, Xcode 27)
- Mac mini 2018 Intel, macOS 15 Sequoia (also Alex's production machine)
- Linux amd64: Debian 13 trixie / Q4OS Trinity (Mac Pro 2013 "macpro2013")
Reference hardware: Mac mini G4 (PowerPC 7447A), Tiger 10.4 + Classic 9.2.2.
One universal macOS app (arm64 + x86_64, deployment target macOS 12).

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
  only when offering a fix upstream.
- Pushing from a Mac: `gh auth login --web` once (Alex approves in browser).

## Alex's test disk
A clean Mac OS 9.0.4 work disk (his apps, Kaleidoscope + scheme) is kept as a
pristine .zip, verified in SheepShaver 2.5. Every test: unzip a fresh copy,
never boot or modify the original.

## State of branch main (upstream 0407cbd + our commits)
1. AltiVec: wrong results when vD is also a source (vperm, vsldoi, vslo/vsro,
   merge, pack, unpack, pixel). Reported upstream as #333/#335.
2. FPU: mtfsb1 never set bits (rounding-mode changes ignored), mtfsfi only
   field 7, fres/frsqrte single precision, fmadd family not fused, lfs/stfs
   SNaN and denormal conversions. Found by differential testing (Unicorn/QEMU
   + exact rational referee), 108 instruction kinds x 3000 cases.
3. Identity (names, settings files, bundle id).
4. Empty XDG_CONFIG_HOME/HOME treated as unset (was writing to /App/prefs).
5. macOS project uses external/SDL2.framework (no sudo). Built OK on Xcode
   27.2 (M4, 2026-11-29), universal arm64 + x86_64.
6. Release Info.plist: bundle id was the literal "$(PRODUCT_BUNDLE_IDENTIFIER)"
   (upstream bug: Release had INFOPLIST_EXPAND_BUILD_SETTINGS = NO). Fixed.
7. Stale code: a patch inside an already-run block kept running the old
   code (block-cache overlap test). Found by the probe, fixed, smc ok on M4.
8. fnmadd/fnmsub 1 ulp off on arm64 (clang fused the negation); vctsxs/
   vctuxs wrong saturation on x86 hosts. Fixed.
Probe vs real G4 (wrong values, vec-java excluded): SheepShaver 2.5 core
516; this branch 137 on arm64, 157 on x86. Left: AltiVec float NaN/denormal
(NJ) handling, NaN priority, FPSCR exception flags (not emulated).
Check any CPU change with tools/kprobe (arm64 via qemu = M4, exact).
Linux x86_64 build of this branch: built and started (settings created in
~/.config/ShapeShiftShaver/prefs, nothing else touched).

Version: 0.1 (2026.11.30). Bump in SheepShaver/src/MacOSX/Info.plist.in
(CFBundleShortVersionString, CFBundleVersion) and STR_ABOUT_TEXT1 in
SheepShaver/src/user_strings.cpp for every release.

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
      MACOSX_DEPLOYMENT_TARGET=12.0 CODE_SIGN_IDENTITY=- build
- SDL2 2.26.5, not 2.28.x (kanjitalk755: 2.28 has a mouse problem).
- SheepShaver/src/Unix/config.h must NOT exist (breaks the Xcode build).
- x86_64 uses the precompiled dyngen JIT ops (Unix/dyngen_precompiled);
  arm64 runs the interpreter (no JIT yet).
- Check: lipo -info .../ShapeShiftShaver.app/Contents/MacOS/ShapeShiftShaver
  shows x86_64 arm64; bundle id com.alollini.shapeshiftshaver.
- If the build fails: smallest fix, one commit per fix, explain why.
- Intel Mac: copy the same .app (USB stick or file sharing). Ad-hoc signed:
  first launch needs System Settings > Privacy & Security > Open Anyway.

## Releases (what Alex downloads: "Releases" on the repo page)
Made from the M4 (gh is logged in there). Linux and probe files are built on
Linux (claude.ai session) and wait on branch "dist" (see dist:MANIFEST.txt).
For version X:
    cd <repo> && git fetch origin dist
    for f in $(git show origin/dist:MANIFEST.txt); do git show origin/dist:$f > /tmp/$f; done
    ditto -c -k --keepParent SheepShaver/src/MacOSX/build/Release/ShapeShiftShaver.app /tmp/ShapeShiftShaver-X-macOS.zip
    gh release create vX --target main --prerelease --title "ShapeShiftShaver X (test release)" \
      --notes-file /tmp/release-notes-vX.md /tmp/ShapeShiftShaver-X-macOS.zip \
      /tmp/ShapeShiftShaver-X-linux-x86_64.run /tmp/ShapeShiftProbe-*.zip
Build the app from the same main commit first. Never delete or replace an
existing release without asking Alex.

## Linux build (Debian 13)
    sudo apt install build-essential autoconf automake libsdl2-dev libgtk-3-dev   (sudo)
    cd SheepShaver/src/Unix && ./autogen.sh --with-gtk=gtk3 && make -j4
Binary: SheepShaver/src/Unix/ShapeShiftShaver. Real addressing needs
`sudo sysctl -w vm.mmap_min_addr=0` (test machines only, never the web server).

## ShapeShift Probe - the hardware oracle (tools/probe)
A Mac OS app that runs 16,200 single-instruction tests (integer, FPU, AltiVec,
loads/stores; rounding-mode idioms; register aliasing), a BlockMoveData test
and a speed test, and writes a text file. Run it on the real G4 (Classic) and
in ShapeShiftShaver on each machine, then:
    python3 tools/probe/compare.py G4.txt M4.txt Intel.txt Linux.txt -o report.txt
Differences are split into "defined" (one side is wrong) and "undefined /
implementation-specific" (the PowerPC books allow any result: knowledge).
Every CPU change must keep the emulator files equal to the G4 file for all
defined results. Build of the probe: Retro68 (Linux), see tools/probe/README.txt.

## Roadmap, in order
1. Builds on M4, Intel, Linux; probe results from G4 + each platform; fix what
   differs, worst real-world impact first (Photoshop 5.0 fine-pattern
   distortion after transforms: likely the mtfsb1 rounding bug, verify).
2. x86_64 JIT: precompiled dyngen ops keep old FP code (fmadd not fused):
   regenerate or route those ops to the interpreter; probe proves it.
3. Port PocketShaver's arm64 JIT (Apple Silicon speed); probe must stay equal.
4. Measure, then speed up disk image, shared folder ("Unix") and network I/O.
5. GPU/Metal only where measured useful (display scaling/blit), not the CPU.
6. Linux without vm.mmap_min_addr=0.
7. Networking: TLS through the host (local gateway; the host OS does modern TLS
   and future post-quantum crypto). Never implement crypto inside the guest.
8. Printing "method 7" (LPR to a network PostScript printer over slirp).
Offer each fix upstream as a pull request (keeps the fork easy to update).

## How Alex works
- Say why one solution beats another; give confidence levels (percent).
- Full commands with full paths; say whether sudo is needed.
- Keep procedures minimal: he cannot memorize new ones; do the work yourself.
- Reports: short, well-presented .txt files (not .md).
- Code: light, fast, secure; brief comments placed where they help him
  remember the intent. English for this project.
