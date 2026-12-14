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
  only when offering a fix upstream.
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
pristine .zip, verified in SheepShaver 2.5. Every test: unzip a fresh copy,
never boot or modify the original. Lab base (12 Dec, Alex's request; see
tools/lab/README.txt): labbase.dsk = pristine with the DragThing startup alias
pointed at the disk's own DragThing copy, shut down cleanly (no alert, no ATM
note). Windows lab (0.1.49): tools/lab/wine (MinGW cross build + Wine 9.0 on
Xvfb), same disk copies.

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
9. A2/A3 (v0.1.1): NaN results rebuilt by the PowerPC rule (first NaN of
   A, B, C, quieted; else default +QNaN) for scalar and AltiVec; AltiVec
   NJ mode (denormals flushed), always round-to-nearest (even if FPSCR[RN]
   is not), vrfin ties-to-even, vmaxfp/vminfp NaN and +-0; mtvscr keeps
   NJ+SAT only; FPSCR VX/FEX summaries; fctiw one rounding path on all hosts
   (arm64 gave -1 for -0.5); copied from the G4 where the books leave it
   free: fctiw/mffs high word fff8000x, lve*x zero the other elements,
   divw/divwu undefined -> 0.
Probe vs real G4 (wrong values, vec-java excluded): SheepShaver 2.5 core
516; this branch 0 on arm64 and on x86-64, and both probe files are
byte-identical (no host habits left in the interpreter). FPSCR flags (A5)
and estimates (A6) done 1 Dec (items 16, 17); XER bits 16-23 in 0.1.7 (item
24, kept outside the register). x86-64 JIT: exact since 0.1.2 (item 14).
10. Disks (0.1.1): GPT drives show their HFS+ partition (Mac OS 9 reads
   only Apple partition maps); a real drive (/dev/...) is written only if
   its volume is clean HFS/HFS+ with an empty journal, else read-only with
   a message (BasiliskII/src/disk.cpp, shared; test: tools/disktest/run.sh).
   No further drive work (Alex, 1 Dec: users work on copies).
11. ShapeShift Probe 1.2: 17,464 cases (vec-round, estimates appended).
   Dual G5 (970, Tiger Classic) run, results/G5-...: same as the G4 on every
   defined result except XER implementation bits (mfxer/mtxer); differs in
   implementation-specific ones (estimates, fctiw high word, lve*x, stfs
   below single range): we copy the G4. Our vec-round = G5 (AltiVec ignores
   FPSCR[RN]). Intel pre-0.1 build with JIT: 272 wrong values, all in
   JIT-native ops (fmadd family, fnm*, vmaxfp/vminfp, vmaddfp, vrfi*, lfs,
   vcmp*fp): exactly A4.
12. Defaults for a fresh install (Alex's working setup): 256 MB, window
   1024x768, refresh dynamic, ether slirp, nocdrom, raw keycodes (keycodes
   file shipped in the app's Resources / next to the Linux binary, found
   via SDL_GetBasePath), wheel 1 line. BasiliskII/src/SDL/keycodes is now
   Alex's file: its SDL2 sections (cocoa, x11) use SDL2 scancodes (the old
   one had SDL 1 codes: A typed H); ISO keyboards (` key -> 10). Network: EtherIRQ skips Open
   Transport if it closed the driver meanwhile (crash seen on Intel,
   compile_block at a stale TVector address).
13. M4 real run of 0.1.1 (probe 1.2): 0 wrong values; identical to the
   kprobe arm64 prediction on all 17,464 lines. Release v0.1.1 published
   30 Nov (downloads need Gatekeeper "Open Anyway": not notarized, C4).
14. A4 (0.1.2): the x86-64 JIT sends FP arithmetic, lfs*, divw*, mtvscr,
   lve*x and every AltiVec float instruction to the exact interpreter
   handlers (ppc-translate.cpp, jit_needs_exact); "jitfastfpu" (prefs, off)
   keeps the old precompiled ops. tools/kprobe JIT=1 (Linux ops): JIT =
   interpreter on all 17,464 lines. bench_kpx (x86-64): int loop 31 ms JIT
   vs 313 interpreter; FP loop 100 ms exact vs 49 fast (2x, pure FP only).
   Intel JIT on the M4: Finder > Get Info > "Open using Rosetta" runs the
   x86_64 slice. Windows: own exe/prefs/nvram names; x86_64 build is
   interpreter only (configure: no JIT on x86_64 Windows); tested by Alex
   on Windows 11 (2 Dec: probe 1.3 = Linux interpreter; "UNTESTED" dropped).
   Linux installer: tools/package/linux/make-run.sh VERSION BINARY OUTDIR.
15. M4 real runs of 0.1.2 (30 Nov): native (JIT on/off: same engine, no
   arm64 JIT) and Rosetta + Intel JIT: 0 wrong values, the three files
   identical and equal to the kprobe predictions line for line. Rosetta
   JIT: int 2.7x, BlockMoveData 3.6x faster than native arm64 interpreter.
   CI probe gate also builds arm64 (clang, qemu): arm64 = x86 interp = JIT.
   PocketShaver 5db683e core in our harness (KCFG=config_a64/_a64jit,
   MEM_BULK, VMBaseDiff 4 GB): interp 300 wrong, JIT 282; its JIT = its
   interpreter except 48 AltiVec lines (closer to the G4); its native
   int/branch/memory = ours. C1 plan: their native int/branch/memory ops,
   our exact handlers for FP and AltiVec float (like A4). Report:
   tools/probe/results/2026-11-30-M4-engines-and-PocketShaver.txt.
   Study copy: git clone https://github.com/carbjo/PocketShaver (outside repo).
16. A6 (1 Dec): G4 probe 1.2 run (results/G4-...-probe1.2.txt, new CI
   reference; G4 repeatable: 16,199/16,200 lines same as its 1.0 run, the
   other an XER implementation bit). Estimates bit-exact with the G4
   (ppc-operations.hpp g4_*): fres = 1/x truncated to 12 bits then single
   rounding by FPSCR[RN] (FP=float in ppc-decode; regenerated
   Unix/dyngen_precompiled/ppc-execute-impl.cpp with genexec.pl);
   frsqrte = 32-entry table (parity, top 4 bits) /256; vrefp = B - S*t
   (top 5 bits, t 9 bits), powers of 2 exact; vrsqrtefp = ((B<<10) - S*t)>>2
   (parity + top 4, t 10 bits). Validated on every G4 sample; vs G4: impl
   differences 1580 -> 327, values 0, flags 1920 (A5). Left: vexptefp /
   vlogefp (no sweep yet: probe 1.3), 5 Java-mode denormal vrsqrtefp
   elements (Tiger software, unknown method; we use the table).
   CI gate ratchet: 0 values, flags <= MAX_FLAGS, impl <= MAX_IMPL (lower
   them in build.yml whenever a change improves the counts).
17. A5 (1 Dec): FPSCR bits like the G4, same on every host (ppc-execute.cpp,
   "A5" block). Sticky OX UX ZX XX VX* per instruction, slow path only when
   XX is clear or the result is not a plain normal number; FR/FI lazily
   (record of the last op, settled by mffs/mcrfs/mtfs*). Host flags read
   directly (MXCSR + x87 status for fma on x86, FPSR on arm64; fenv calls
   cost 30x); UX ours (tiny before rounding). G4 rules found: fres flags =
   those of the final single rounding (estimate counts exact); frsqrte no
   XX/FI/FR; FR on overflow to inf = significand rounded up (operands
   rescaled by powers of 2); fctiw checks the ROUNDED value (fixes
   2147483647.5); bit 20 never set by mtfs*. Probe vs G4: values 0, flags
   1920 -> 0, impl 327 -> 127; x86 interp = JIT = arm64. Cost: normal FP
   ~10%, exact-only FP loop (XX never set) ~1.8x. Left (impl) after 0.1.7
   (item 24): only Java-mode vctsxs/vctuxs/vrsqrtefp (13 cases).
18. 0.1.3 (1 Dec): A5 + A6, plus "ShapeShiftShaver --compact-disk IN [OUT]"
   (SheepShaver/src/include/dsk_compact.h, hooked at the top of main() in
   Unix/main_unix.cpp and Windows/main_windows.cpp, CRLF kept there): copy
   with free allocation blocks zeroed (HFS, HFS+, HFS wrapper, Apple
   partition map); IN only read; refuses volumes not cleanly unmounted,
   journals not empty, existing OUT; independent check pass (re-reads the
   copy's own bitmaps). Tests: tools/dskcompact/run.sh (hfsutils, hfsprogs:
   files copied back, fsck, driver partition intact, refusals), in CI.
   Probe 1.3: 19,668 cases (first 17,464 unchanged): estimates2 (vexptefp,
   vlogefp sweeps), fpscr-seq, cr-logic, branch (loops CTR 1..40 only),
   string. Built by CI (job probe-app, container ghcr.io/autc04/retro68);
   readme in tools/probe/readme-mac.txt. Branch "dist" no longer needed.
19. Network (0.1.3, untested on a real AppleShare server): Unix/ether_unix.cpp
   slirp thread drains every queued packet from the Mac per turn and puts
   the input pipe in its select (Mac packets waited up to 5 ms unwatched,
   one per turn); with no host socket and nothing queued it sleeps 1 s, not
   2 ms (power). slirp/tcp.h window 8 KB -> 65535. Windows loop unchanged
   (its packets enter slirp directly). Alex's slow spots (1 Dec): AppleShare
   open/copy/print, Omnis 7 building label pages, Distiller 3.02: measure
   with B0 before optimizing (likely CPU in PPC/68k code + disk, not AltiVec).
   Alex's Intel run (1 Dec): AppleShare connects, labels print (one hang
   with 35 KB left while the printer served someone else; reprint OK).
20. 0.1.4 (1 Dec). Probe 1.3 runs: dual G5 (results/G5-...-probe1.3.txt)
   and Intel 0.1.3 (= kprobe prediction except 12 vlogefp/vexptefp
   last bits from host libm: fixed once the G4 1.3 run gives tables). New
   groups cr-logic/branch/string: G5 = us on all 1,180. mcrfs now recomputes
   VX/FEX (G5 cases 18038, 18181). sheepshaver_cpu::interrupt keeps FPRs,
   VRs, FPSCR (settled first, host rounding restored: ppc_fp_settle_fpscr /
   ppc_fp_restore_fpscr in ppc-execute.cpp) and VSCR, as the nanokernel's
   lazy FP/vector save does on a real Mac. Windows shared folder:
   "extfs UNIX" (default; relative = next to the .exe) shares that folder
   only, volume named after it (user_strings_windows.cpp); extfs.cpp uses ""
   as root on _WIN32 (posix_emu maps it); "enableextfs true" adds drive
   letters as upstream; root listing with no drives fixed (was an empty-name
   entry). Windows not compiled locally (no MinGW): CI checks it.
   One boot alert on Intel 0.1.3, "Not enough memory ... Sound Manager",
   second boot fine: known Mac OS message (damaged "Sound Preferences" file
   on real Macs); watch whether it recurs.
21. M4, 1 Dec: 0.1.4 "icon in the Dock, then quits", native and Rosetta.
   Console: app run from /private/var/folders/.../AppTranslocation/...
   (opened where unzipped: quarantine runs a hidden read-only copy), quit
   0.7 s after launch, no crash report. macOS chdirs to the .app's parent
   (utils_macosx.mm set_current_directory), so relative ROM/disk paths are
   not found, and ErrorAlert only printed to stdout on macOS (no GTK).
   Fix on main (next release): ErrorAlert/WarningAlert also show an SDL
   message box on macOS (main thread only), plus a hint when translocated
   (app_is_translocated). Not circumvented on purpose (translocation is a
   security measure). Release notes: tell macOS users to move the app with
   the Finder (where the previous version was) before opening it.
   Alex's M4 runs of 0.1.4 (1-2 Dec, after `xattr -dr com.apple.quarantine`
   on the Dropbox folder: Gatekeeper's "Open Anyway" did not stick there):
   native, Rosetta interpreter, Rosetta JIT: 0 values / 0 flags vs G4; =
   predictions except vlogefp/vexptefp last bits from host libm (17 arm64,
   12 x86). Speed vs real G4 1.5 GHz (time ratio, lower is faster): native
   arm64 interp int 1.33 fp 0.68 BlockMoveData 3.70; Rosetta interp int
   2.22 BMD 5.37; Rosetta JIT int 0.58 fp 0.74 mem 1.00 BMD 1.03 (best on
   the M4 until C1); Intel mini 2018 JIT (0.1.3) int 0.72 fp 1.05 BMD 1.45.
22. 0.1.5 (2 Dec): fpu-to-fpu, B0, macOS alert fix (item 21).
   x86-64 JIT: fadd/fsub/fmul/fdiv double, Rc=0 -> SSE2 code
   (ppc-jit.cpp gen_fp_exact, hooked in ppc-translate.cpp before
   jit_needs_exact): fast path inline when the result is plain (DBL_MIN <
   |d| < DBL_MAX, test on bits<<1) and FPSCR has XX set, VE clear: stores
   d, FPRF (FG << sign), the lazy FR/FI record (ppc_fp_last, now exported
   in ppc-fp-jit.hpp, written like execute_fp_arith) and pc = dpc+4; else
   pc = dpc and the exact handler (pc -> dpc+4); translator: sync_pc = dpc,
   offset 4. Named x86 registers (X86_RAX...): in flat mode a plain 0 is
   "no register" in an address. bench_kpx JIT fp4M 140 -> 58 ms (old fast
   inexact 53). Interpreter: XX clear + plain result -> inexact by integer
   tests on the significands (fp_exact_add/mul/div), ~15% on exact loops.
   tools/kprobe/test_fpjit (JIT builds, in CI): 50,000 random blocks JIT
   vs interpreter incl. mffs (FR/FI), all RN; mutations of FPRF and of the
   record are caught. Not native yet: single-precision ops, fmadd family
   (needs FMA3: Mac Pro 2013 has none), Rc=1, fsel/fctiw/frsp.
   B0 profiler (sheepshaver_glue.cpp, "profile" pref, default false):
   thread samples every 2 ms prof_where (guest / host EMUL_OP-NATIVE_OP /
   idle, set in glue + emul_op.cpp prof_idle_wait), XLM_RUN_MODE (68k vs
   native), r24 = 68k pc, pc and instruction mix (FPU, AltiVec; JIT: rest
   of the block, weight 1/len). Boot end = first 5 s window >= 70% idle
   after 10 s. Report ShapeShiftShaver-profile-YYYYMMDD-HHMMSS.txt (macOS,
   Windows: cwd = app folder; Linux: $HOME). Not run on a real ROM here
   (no ROM in this session): first real use = Alex's.
   altivec-to-mmx assessed: lvx/stvx, vperm, add/sub/logic, compares,
   splats, vsel, vsldoi already SSE2/SSSE3 in the Intel JIT; merges, packs,
   saturating, multiply-sums and float ops wait for profile data.
23. 0.1.6 (2 Dec): tiered JIT, after Alex's stopwatch (M4, 0.1.4): Rosetta
   + JIT boot 28.5 s vs 13.5 s native, window drag (Power Windows) 5-10 fps
   vs 60, whole probe 6-8x longer; probe benchmarks (hot loops) had said
   the opposite. LESSON: measure whole tasks (wall clock, frames/s), not
   only hot loops. Cause: compile_block on first run of every block
   (callgrind, kprobe JIT probe run: 90% in compile_block, ~1400 host
   instr. per PPC instr. compiled vs ~50 interpreted), and under Rosetta
   generated x86 code is translated again at run time (+ code-page writes
   for chaining). Fix (ppc-cpu.cpp): JIT loop interprets a block
   (jit_interpret_block: decode + exact handler per instruction, stops at
   CFLOW_END_BLOCK or spcflags) while jit_still_cold(pc) (uint16 heat per
   (pc>>2)&0xffff, reset by invalidate_cache_range); compile_chain_block
   returns codegen.exec_return_address() with pc = target while the target
   is cold (jump left unpatched). ppc_jit_threshold: 0 = compile at once
   (kprobe default; KP_JIT_THRESHOLD env in glue.inc), app: pref
   "jitthreshold" 0 = auto 50, 500 under Rosetta (sysctl.proc_translated).
   Probe run 0.35 -> 0.08 s (interpreter 0.19); hot loops unchanged;
   thresholds 1,2,3,5,50: = interpreter on all lines (CI: threshold 3).
   Profiler now: P_JIT (ppc_jit_busy during compile/invalidate), blocks
   compiled/s, invalidations/s, screen updates/s per 10 s slice
   (prof_frames++ after SDL_RenderPresent in video_sdl2.cpp).
   0.1.5's notes wrongly advised Rosetta on Apple silicon (corrected in
   README and 0.1.6 notes; the published 0.1.5 page still says it).
Reuse before rebuilding (Alex, 30 Nov): PocketShaver (carbjo, Sierra Burkhart;
1.0b19, 21 Nov) has a Mac Catalyst PowerPC->arm64 JIT (whitelist of
lockstep-tested instructions, rest incl. AltiVec interpreted; tool:
kpx_cpu/src/test/test-jit-lockstep.cpp) and Metal engines for QuickDraw,
RAVE, OpenGL 1.1 and DrawSprocket. Candidates: lockstep harness for A4/C1,
their arm64 JIT for C1 (keep only what the probe proves exact), their
Metal engines for D. Offer our fixes back to macemu and PocketShaver.
Check any CPU change with tools/kprobe (arm64 via qemu = M4, exact).
Many SheepShaver/src files are symlinks to BasiliskII/src: commit the target.
Linux tree builds have no header dependencies: after a header change,
make clean first.
NEVER change the data layout of powerpc_cpu, powerpc_registers, block_cache
or powerpc_block_info (no new non-static members, no reordering): the
x86-64 JIT ops are precompiled machine code with fixed offsets into them.
(v0.1 added a member to block_cache: shifted codegen; fixed in 0.1.1.)
Linux x86_64 build of this branch: built and started (settings created in
~/.config/ShapeShiftShaver/prefs, nothing else touched).

24. 0.1.7 (2 Dec), from Alex's probe 1.3 runs (G4, Intel JIT, M4, Windows:
   all three emulators = kprobe predictions) and Intel profiles.
   - Single-precision ops with double operands (fpscr-seq 18002/18061/18063/
     18195): the G4 rounds the exact result of the FULL double operands once
     to single. ppc-operations.hpp: fmadds..fnmsubs = fma() in double;
     ppc-execute.cpp fp_finish: single rounding (+ negation for fnm*), NaN
     payload cut to single; when the double result is a single half-way
     point (RN double-rounding hazard) or tiny, fp_single_exact rebuilds the
     exact value with 128-bit integers (round to odd), also for fadds/fsubs/
     fmuls/fdivs. tools/kprobe/test_fpsingle | fpsingle_check.py (exact
     fractions; in CI): old code 11,970/30,000 wrong, new 0.
   - vlogefp/vexptefp bit-exact (ppc-operations.hpp g4_vlogefp/g4_vexptefp):
     32 segments, slopes 1 or 1/2, 12-bit fraction; vexptefp: x cut toward
     zero to 15 fraction bits, segment 31 steps +64 at its middle. All 2,368
     G4 samples match; no host libm in any result now.
   - XER bits 16-23 (G4 keeps e000ff7f): global ppc_xer_impl_bits (ppc-
     registers.hpp; layout untouched), JIT sends mtxer/mfxer to do_generic.
   - stfs* of a double denormal: G4 sets exponent field 1
     (fp_store_single_convert); x86-64 JIT: gen_stfs_guard/gen_stfs_slow
     (ppc-jit.cpp) send those values to the handler, pc = dpc + 4 both ways.
   - compare.py: XER 16-23 changes on non-XER instructions = "G4 run noise"
     (the G4's own runs differ: 1.2 vs 1.3 = 0/0/0 + 3 noise). CI reference
     now G4-7447A-...-probe1.3.txt, MAX_IMPL 13 (all vec-java).
   - Intel labels profile (0.1.6): 79,014 blocks compiled/s, 306
     invalidations/s, JIT 19-24 % during the job. NATIVE_OP 2 = VIDEO_VBL,
     EMUL_OP 15 = DISK_PRIME (routines only 1.5 % in all). Suspect: hot code
     > 8 MB translation cache (full cache drops everything) + page-rounded
     invalidations. JIT cache 32 MB (jit-cache.cpp); heat reset only on the
     rewritten range; profiler: whole-cache drops/s, bytes per invalidation,
     source (Mac OS FlushCodeCache vs icbi), top pages, per-slice columns.
     Not verified on a real ROM (none here): Alex's next profile decides.
   - Boot alert "not enough memory ... Sound Manager" again on the first
     launch of a new version (Intel, profile: 68k loop at ROM+005900 = the
     alert). Unexplained; next time: launched from Terminal, stderr says
     "WARNING: Cannot open audio" if SDL audio failed.
   - Printing: macOS's Local Network question for a new build blocked slirp
     until answered (ad-hoc signature = new identity each build). Plan
     C4-lite: stable self-signed certificate as a GitHub secret.
   - docs/roadmap.txt: Alex's roadmap with status (send it as a file).
   Speed vs G4 (time ratio): Intel 0.1.6 JIT int 0.54 fp 0.49 mem 1.79 BMD
   1.45; M4 native 0.1.6 int 1.42 fp 0.64 mem 1.31 BMD 3.59; Windows int
   2.46 fp 1.68 mem 4.21 BMD 7.07.

25. 0.1.8 (2 Dec). Alex's 0.1.7 Intel runs: probe 1.3 JIT and interpreter =
   kprobe predictions on every line (no libm lines left); vs G4 0/0/13/2.
   Speed vs G4: JIT int 0.54 fp 0.49 mem 1.05 BMD 1.42; interp 2.30 1.41
   3.84 5.61. Labels job "much faster, almost no wait" (JIT, idlewait
   false): blocks compiled/s <= 2,547 (was 79,014), whole-cache drops 0,
   JIT <= 8 % (63 % only while shutting down). Interpreter run: decode
   cache emptied up to 58/s -> DECODE_CACHE_MAX_ENTRIES 32768 -> 1<<20
   (static const: no layout change). Invalidations: 1-2 RAM pages hit
   ~60/s by icbi (once per tick: some program or extension rewrites code
   each tick; harmless now). Omnis 7 = 68k code (52-61 % of the time in
   the 68k emulator): B3. jit68k ("Enable built-in 68k DR Emulator") is a
   dead switch: emul_op.cpp OP_RESET "if (PrefsFindBool("jit68k") && 0)"
   (upstream 08e30a89, "not stable enough yet"): first B3 lead.
   idlewait (rom_patches.cpp patches SynchIdleTime -> EMUL_OP IDLE_TIME):
   slept until the next interrupt at every idle call (0.1.6 labels job: a
   third asleep). Now emul_op.cpp idle_time(): sleep only after 50 ms of
   idle calls less than 2 ms apart (IDLE_SETTLE_US / IDLE_BUSY_US); default
   stays true. Mac OS time = host time (tick thread 60.15 Hz, Microseconds,
   mftb from GetTicks_usec): idle never changes game speed.
   Profile header now prints idlewait, jitthreshold, ramsize.
   Boot alert (Sound Manager, 68k loop ROM+005900) 3 more times today
   (11:29 0.1.6; 14:34, 14:35 0.1.7, idlewait false), not only the first
   launch of a version; cause unknown; asked for its exact text.
   Recommended settings (all defaults): jit true, idlewait true, jit68k
   false, ignoreillegal true, ignoresegv true.
26. ROM (2 Dec): Alex's "Mac OS ROM" = 1.6 (toolbox checksum C7CB0323,
   version 077D.44B5, nanokernel "NewWorld v1.0", COMPATIBLE iMac,1
   PowerMac1,1 PowerBook1,1). Apple copyright: never commit, upload or
   publish it or pieces of it (offsets and facts are fine). PatchROM now
   prints "ROM: ..." (ROMDescription(), rom_patches.cpp) and the profile
   header shows it. Map (ROM offsets, 4 MB toolbox image; SheepShaver
   copies 0x300000-0x400000 to ROMBase+0x400000): ROM+0x1a -> resource
   map 0x0c63f0, ROM+0x22 -> trap tables 0x0c4ff0; 68k emulator (Gary
   Davidian) 0x360000, dispatch table 0x380000 (8 bytes per opcode: one
   instruction + b handler; every handler ends mtlr/bgelr cr2); DR emulator
   (Eric Traut) 0x370000-0x3782d0, entry stub 0x36e8ac; nanokernel 0x310000.
   Traps: 005900 SysError (the boot "bomb" box), 010d00 PostEvent/
   OSEventAvail, 011900 SynchIdleTime, 012b00 PowerDispatch, 039ee0
   BlockMove. Our JIT already chains computed branches inside generated
   code (op_jump_next_A0 + fast_find): no-disk boot, 86 % 68k: ~0.5 M
   returns/s to execute() (profile "JIT loop trips"), negligible. Lab 68k
   benchmark (Execute68k from a task-level EMUL_OP, code in a NewPtrSys
   block): ~80-155 M 68k instr/s JIT on the 2.1 GHz session VM (noisy).
   DR facts: emulator control = 68k opcodes FE04 (get) / FE05 (set), D0 =
   selector, A0 = value; ED (EmulatorData = KernelData+0x1000) +0x700+
   table[D0]: $13 -> ED+0x7a0 (DR state: bit 0 present, bit 1 cache ready),
   $15 -> 0x7c0 cache base, $16 -> 0x7c4 size, $12 = DR on/off (needs
   0x7a0&3 == 3; A0 bit 0 = on; get returns 7 when active). ROM 68k boot
   code at 0x0c4aa0 sets $16/$15 (0x69000000)/FE0A $19/$13|=2 itself
   (did not run in the no-disk lab boot: ED+0x7a0 stayed 80000001).
   Old jit68k code: memcpy used Mac addresses as host pointers (crash)
   and the DR areas are #if 0 in main_unix.cpp;
   with both fixed (lab only) + FE05 $12 A0=1 at task level (in an
   interrupt cr1gt stays 0) the DR switches on (ED+a00 -> DR hook), results
   identical, but it translated only one 4-byte stub: BNE handlers
   (0x367f40) never call the hook (BEQ, BRA, DBcc do). Not committed.
   Lab hooks kept out of the repo (/tmp/emul_op_drtest.cpp). Profile test
   hook: env SSS_PROFILE_SECONDS=N writes the profile and quits at N s
   (headless runs: SDL_VIDEODRIVER=dummy, prefs nogui true).
27. 3 Dec. Alex's M4 0.1.8 runs: probe 1.3 = G4 (0/0/13/2) and = arm64
   prediction; M4 interp vs G4 int 1.42 fp 0.69 mem 1.77 BMD 3.71.
   Profiles (M4, interpreter; boot / Photoshop 6 / Quark+Distiller): idle
   64/32/59 %, 68k 27/33/26 %, PPC 8/34/14 %, routines ~1 % (disk < 0.5
   %). 68k time is mostly Mac OS: ROM+06db00 = Menu Manager's menu-ID
   search loop (15.6 % of Photoshop's 68k time), system-heap 68k code
   (RAM+0x44e00, +0xe0500, +0x1af600: System file patches), event queue
   (010d00/010f00), Memory Manager checks (03a300), Desk Manager
   SystemTask (033c00), Resource Manager (079e00). EMUL_OP 52 = IDLE_TIME_2,
   50 = EXTFS_HFS, 33 = ZERO_SCRAP. XLM_RUN_MODE (profiler's 68k vs PPC)
   is set by SheepShaver's nanokernel patches (exception-table switch:
   rom_patches.cpp), so the split is right. Report sent:
   tools/probe/results/2026-12-03-M4-0.1.8-profiles-and-answers.txt.
   Done on main (ae1bc967): x86 JIT cache 128 MB with fallback (64/32/16/
   8 MB; enable_jit -> interpreter if none), heat table 1M entries;
   profiler: disk and extfs MB read/written (disk.cpp disk_bytes_*,
   extfs.cpp extfs_bytes_*), busiest 10 s MB/s, timeline columns.
   C1 started (fdd347c6): PocketShaver arm64 JIT (b2482f2f) ported:
   jit/arm64/*, jit-wx.hpp (ours: MAP_JIT + plain RW copy, publish =
   pthread_jit_write_protect_np(0) memcpy (1) + sys_icache_invalidate;
   Linux: RWX + __builtin___clear_cache), dyngen_precompiled/*-arm64.hpp
   (generated; "#if MEM_BULK || KPX_A64_FLAT_VMBASE" = inline memory for
   NATMEM_OFFSET; fast path below 0x5ff80000, helpers above), whitelist
   (PPC_JIT_MNEMO_WHITELIST, ppc_jit_native_mnemo in ppc-translate.cpp,
   after jit_needs_exact), NEON table + splats (ppc-jit.cpp, which
   #includes arm64-helpers.cpp), CPU offset accessors (ppc-cpu.hpp,
   methods only), kpx_jit_jump_next (C call per computed branch),
   compile1 -> COMPILE_FAILURE on arm64 (gen_op_spcflags_set is a stub
   there; 13 stub ops, none reachable). All arm64 code under __aarch64__,
   x86 layout untouched. CONST_JUMP_FOLLOW_LIMIT 128 for all hosts
   ("b ." hung compile_block). macOS arm64 config: ENABLE_DYNGEN 1,
   USE_JIT 1; entitlement allow-jit. kprobe: config_a64jit_sss (qemu),
   config_mac_a64 / config_mac_a64jit (native, CI macOS job = Apple
   silicon). qemu bench_kpx: int20M interp 2296 ms, JIT 169 ms.
   CI macos-15-arm64 (real Apple silicon, 5bcc13d7): interp and JIT both
   0/0/13/2 vs G4, JIT = interp on every line, smc ok, fpjit identical.
   bench_kpx there: int20M interp 245 ms / JIT 76 (3.2x faster); fp4M 75
   / 116 and fpexact4M 117 / 151: the JIT is SLOWER on pure FP (every FP
   op is a generic call to the exact handler, ~3 ns more per call than
   the interpreter's dispatch on real hardware; qemu showed the opposite).
   Next C1 step: native exact fadd/fsub/fmul/fdiv on arm64 (as x86
   gen_fp_exact), then inline fast_find for computed branches (68k).
   0.1.9 prepared (README, notes); Alex publishes.

28. 0.1.10 (3 Dec), from Alex's 0.1.9 runs: probe 1.3 on the M4 (arm64
   JIT) and the Linux Mac Pro = G4 (0/0/13/2) and = predictions; vs G4 M4
   int 0.64 fp 0.48 mem 0.56 BMD 0.77, Mac Pro 1.07 0.87 1.40 1.92. M4
   boot 5-6 s. Profiles (M4 JIT): double_click and distiller_photoshop_xpress.
   - Idle spin: 70-310 s at 100 % 68k, 0 screen updates, 68k pc in
     ROM+0119xx (SynchIdleTime). 0.1.8's gap rule counted the time inside
     SynchIdleTime (_A0DD wait, interrupt after wake) as work: sticky.
     Fix: rom_patches.cpp puts a copy of SynchIdleTime's head in free ROM
     at IDLE_PATCH_SPACE 0x2fd280 (jsr sub; EMUL_OP IDLE_TIME_2; _A0DD;
     EMUL_OP IDLE_TIME_END (new op 53, FE78); jmp trap+8), trap ABF7
     points there (pattern checked; in-place patch kept for direct calls);
     emul_op.cpp idle_time() counts the 2 ms gap from the END mark; an
     event first in the queue for 100 ms no longer blocks sleeping.
     Lab: patch bytes verified; not run under Mac OS here (Alex's run).
     Profiler: idle calls/s, % slept, PowerPC code run in 68k mode.
   - Double-click: ROM 1.6 ADB mouse handler (ROM+00d8c2, button routine
     0x00da4e) ignores a press < 2 ticks after the release (debounce) and
     then its release. Batched input (release + press in one ADB
     interrupt) lost the 2nd click. adb.cpp: ordered, paced delivery (press
     >= 2 ticks after the release, release >= 1 tick after the press, rest
     stays queued, INTFLAG_ADB set again), each change at its own position,
     rings with release/acquire atomics (arm64). Lab (real ROM handler):
     old = 2nd press refused, new = both clicks.
   - Flush storms (icbi; JIT up to 65 % per 10 s): clear_range walked the
     whole active list because max_span >= 640 KB (68k emulator dispatch
     entries follow b to handlers). Now RAM blocks stay in their start
     page (ppc-translate.cpp jit_follow_ok + stop at the page end), ROM
     blocks follow only inside ROM; block_cache::clear_pages() scans the
     page's buckets; static page_used[1M] (pages with compiled code)
     skips empty pages; ROM range: full flush only if code there. bench_kpx
     inval: no-code page 967 us -> 0.01, code page 513 -> 34 (x86 VM).
     test_smc case 2 (chained block running into a rewritten page) fails
     on 0.1.9 (stale code), passes now. Loop speed unchanged.
   - Chime: prefs "chime" (default true; also off with nosound) and
     "chimefile"; SDL/startup_sound.h looks in cwd, ROM folder, program
     folder, settings folder. GTK3 window: row under "Enable sound output",
     OSS dsp/mixer hidden; macOS window (VMSettingsController.mm, in code:
     the nib is compiled): checkbox beside "Disable Audio Output", the
     Output Device row = startup sound + Browse, Mixer row hidden (not
     visually checked).
   - GTK3: GtkFileChooserDialog (not native), show hidden, starts in the
     file's folder (chimefile: the ROM's), GIO_USE_VFS=local and
     GIO_USE_VOLUME_MONITOR=unix unless set; dropped file:// and file:/
     URIs become paths (path_from_uri). Xvfb: dialog in ~110 ms.
   - Publish job deletes older releases after a successful publish (tags
     kept), Alex's request; the 10 old ones go with 0.1.10.
29. 3 Dec, answers only, no code change (tools/probe/results/2026-12-03-
   refresh-sleep-older-macOS.txt). Refresh: SDL2 frameskip 0 ("Dynamic")
   = 1 (`++tick_counter >= frame_skip`); VOSF is off in every build, so
   update_display_static_bbox compares the whole screen at each check
   (0.25 ms at 1024x768 on the 2.1 GHz VM = 1.5 % of a core at 60/s);
   the GTK3 combo (upstream, 2024) has no Dynamic item. Idle, M4 0.1.9:
   emulator busy 11-21 %. Sleep: no power code anywhere; the beep is
   Energy Saver's wake-up sound (TN1086); main_unix.cpp allows the host
   screensaver; Mac OS Time (0x20c) = host time every second; SDL audio is
   never paused (coreaudiod likely blocks host idle sleep, unverified).
   Old macOS: the 0.1.10 x86_64 slice imports ___chkstk_darwin,
   objc_alloc_init, objc_opt_class, objc_opt_isKindOfClass (10.14.4/10.15;
   objc_alloc too, but it exists since 10.10), nothing from 11/12: Catalina
   may run it. 10.13 = drop the CI 12.0
   override (arm64 clamps to 11) + LSMinimumSystemVersion (now 10.7.0).
   clang defaults to penryn (SSE4.1) for targets >= 10.12; no AVX/FMA in
   the app; precompiled JIT ops are MMX/SSE2 only, SSSE3 checked at run
   time; x86 JIT cache = vm_acquire 32-bit + RWX (not MAP_JIT); Metal only
   if MTLCreateSystemDefaultDevice works, else OpenGL; pref "sdlrender".
   Offered (Alex decides): GTK Dynamic item, adaptive Dynamic, close the
   silent audio stream, 10.13 target.
30. 0.1.11 (3 Dec evening), from Alex's 0.1.10 runs: probe 1.3 Intel and
   M4 = G4 (0/0/13/2), identical case for case to each other, to 0.1.9 and
   to kprobe. Speed vs G4: M4 int 0.61 fp 0.47 mem 0.51 BMD 0.76; Intel int
   0.67 (0.1.7: 0.54) fp 0.52 mem 1.56 BMD 1.39.
   - 0.1.10 regression: a RAM block cut at its page end, plus no direct
     chaining across pages = 2 lookups per turn of a loop crossing a page
     border (bench_kpx int20M 30 -> 61-68 ms; 0.1.9 31-35 either way). Fix:
     RAM blocks may run on into the NEXT page (jit_follow_ok: target page -
     entry page <= 1; stop 2 pages on); static page_runs_on[1M] set by
     compile_block; clear_pages(range) drops blocks starting in the range,
     then drop_runover(page before): its blocks intersecting the range and,
     repeatedly, those that jumps_to() a dropped one (li[].jmp_pc; chaining
     stays same start page, so no other page holds such a jump). test_smc
     case 4 (no-closure mutation -> STALE). bench_kpx straddle (fails if
     > 1.5x; all three CI JIT jobs): 28-30 vs 32-33 ms; arm64 qemu ok.
   - macOS: Intel code for 10.13+, arm64 11.0, both in the project (a
     command-line 10.13 also reached the arm64 compile: pthread_jit_write_
     protect_np warnings); LSMinimumSystemVersion = $(MACOSX_DEPLOYMENT_TARGET).
     block_cache PAGE_MASK -> GUEST_PAGE_MASK (a macro in the SDK's
     mach/i386/vm_param.h for 10.13 targets).
     CI fails on "only available on macOS" warnings, a wrong vtool stamp
     (10.13 = LC_VERSION_MIN_MACOSX "version"; arm64 "minos 11.0"),
     chkstk_darwin/objc_opt_*/objc_alloc_init imports. First green 10.13
     build needed 4 fixes (PAGE_MASK macro, per-slice minimum at project
     level for kpx_cpu too, vtool wording, objc_alloc is 10.10). Tested only on 15
     (Intel) and 27; Alex tests Catalina (Mac mini FW800), asks OCLP users.
   - Sound Manager boot alert, exact text (Alex's 1 Dec picture): "Not
     enough memory is available while using "Sound Manager". To temporarily
     turn off extensions, restart and hold down the shift key." audio.cpp's
     component data (68k routines the Sound Manager calls) came from the
     CURRENT zone (NewPtrClear A31E); now system heap (ResrvMemSys A440,
     NewPtrSysClear A71E). Possible cause, unproven. Profile header "Sound:"
     line (audio_host_status set by audio_sdl.cpp, component opens and
     failures, InitOutputDevice noHardwareErr count).
   - Profiler: per 10 s slice the hottest 68k and PowerPC 256-byte block
     at the end of each timeline line (prof_slice_hot/prof_slice_top).
   - README: "In Mac OS 9: Energy Saver set to Never" (Alex's top tip).
   0.1.10 profiles (M4 JIT): quiet 88-90 % idle (0.1.9: 79-89); Omnis label
   preview, no input: 44-54 % idle, PPC 38-48 %, 7 screen updates/s (a
   redraw loop, likely Omnis); 58,752 stale-event skips in 37 min.
   Headless app runs: prefs like /tmp/sshome (nogui, nonet, keycodes false)
   under xvfb-run, SDL_VIDEODRIVER=dummy (else a keycode warning dialog
   waits). Alex (3 Dec): goal now the vintage community; universal first;
   slowest machines matter most (MBA 2013-2017, Mac Pro 2013, minis);
   SSS quiet when idle in the background (his work use); disk and network
   latency; 68k speed. Asked: no JIT on Windows x64 (none upstream).
31. 0.1.12 (4 Dec), from Alex's 0.1.11 runs: probe 1.3 Mac Pro (Linux) and
   M4 = G4 (0/0/13/2). Speed vs G4 M4 int 0.61 fp 0.52 mem 0.53 BMD 0.78
   (xmrig loading all cores); Mac Pro 1.39 1.53 3.20 3.41 (0.1.9 there:
   1.07 0.87 1.40 1.92; memory tests slowed most = another program, e.g.
   xmrig's RandomX, likely; bench_kpx shows no regression; re-run asked).
   Windows JIT dropped for good (Alex, 4 Dec).
   - JIT stale code (SheepShaver bug, also upstream 0407cbd): a conditional
     branch in a page's last word chained its fall-through (li[1] = npc,
     never checked) into the next page; rewriting only that page kept the
     chained jump into the dropped block's old code (and its trampolines
     then used a freed block_info). Fix: ppc-translate.cpp
     fallthrough_chaining_possible (npc in the branch's own page, or ROM),
     else the branch is not chained. Invariant now: every chained target is
     in a page its referrer covers (li[0]: start page; li[1]: branch page),
     so clear_pages + drop_runover drop all referrers. test_smc case 5
     (entered from another block: SheepShaver recompiles the block where it
     notices a flush, which hid it): STALE on upstream and 0.1.9/0.1.11, OK
     now on x86 JIT and arm64 (qemu). Suspected cause (~50 %) of Alex's M4
     hang (profile 20261204-115403: from 750 s 100 % PPC at RAM+0x913100 /
     +0x944000, 0 idle calls, 0 compiles, clicks dead; just after 20 s of
     6,000-7,000 icbi flushes/s; pages 10f1e000 and 114a8000 flushed 261k
     and 172k times in the session).
   - Profiler hang watch (sheepshaver_glue.cpp prof_hang_t): stretches of
     >= 20 s with no SynchIdleTime call while busy (after boot); keeps the
     longest: snapshot 20 s in (pc lr ctr r1 r3 r4, 64 bytes at pc and lr,
     traceback-table name; 68k mode: 68k pc r24, MacsBug name, a7 = r23
     stack words) and pc/lr every 10 s. Code bytes in it are Apple's or the
     program's: never commit them in reports.
   - Screen (video_sdl2.cpp): Monitors offers the desktop size, 1/2, 1/3
     (height exact, width & ~7, w >= 640, h >= 360; also above the screen
     setting); APPLE_CUSTOM .. APPLE_CUSTOM_LAST (4 IDs, video.h; video.cpp
     GetNextResolution default case) given in order by find_apple_resolution;
     VideoModes cut to 63 (VModes[64]). render_mac_screen: fit = min(out/
     mac) (= SDL's logical scale); whole fit -> nearest; else k = floor or
     ceil(fit), whichever gives an edge fit/k closest to 1 px; k >= 2 and
     GPU renderer (not SDL_RENDERER_SOFTWARE, targets, max texture size) ->
     nearest x k into an ARGB8888 target (cleared opaque black, blend none)
     then linear; else linear. Xvfb 1920x1080 (opengl/llvmpipe): 960x540
     and 640x360 exact 2x2/3x3 on every pixel; 800x600 one-pixel edges;
     1024x768 (1.41x) linear. Retina windows now exact 2x2. No WM here:
     test fullscreen with "screen dga/W/H" (Ctrl+Return needs a WM).
   - Chime: 0.25 s of silence queued first (audio_sdl.cpp play_startup).
   - Linux: STR_LOW_MEM_MMAP_ERR explains vm.mmap_min_addr (per restart, or
     /etc/sysctl.d/60-shapeshiftshaver.conf for good; security trade-off),
     own 1 KB buffer (str is 256); installer prints the same. No-sudo Linux
     = offset addressing for the x86-64 JIT ops (days, uncertain).
   - Answers: 9.1-9.2.2 need MMU/supervisor emulation and an unpatched
     newer ROM (QEMU does it, slowly); Tiger = full hardware emulation (not
     SheepShaver's design). RAM: Mac OS 9 takes 1.5 GB (999 MB per
     program, VM off above 1 GB); SSS max 1 GB: Apple silicon RAM at
     0x10000000 below ROM_BASE 0x50000000; Intel/Linux RAM+ROM must end
     below kernel data 0x5fffe000 (and 0x68ffe000, DR 0x68070000/0x69000000);
     settings windows stop at 1024 MB; ramsize <= 1000 = MB, else bytes.
   Report: tools/probe/results/2026-12-04-0.1.11-runs-and-0.1.12.txt.

32. 0.1.13 (4 Dec evening), Alex's PROMPT.txt + 0.1.12 runs: probe 1.3 Mac
   Pro (Linux) and M4 = G4 (0/0/13/2). Mac Pro still slow: int20M 334 ms,
   fp4M 219, mem6MB 4.3, BMD 172 (0.1.9: 233/112/1.9/92); Alex: nothing else
   running, 64 GB, SSS "feels slower": real, cause unknown (x86 JIT +
   Linux; M4 arm64 unchanged; bench_kpx unchanged): his next profile
   (profilenext) decides. M4 profile 19:30: icbi storms (page 10e7c000
   388k hits; 68k apps' _BlockMove flushes its destination), JIT loop trips
   388k/s, StuffIt 30 s at 97 % PPC; no hang.
   - Version: SheepShaver/src/include/sss_version.h (SSS_VERSION): window
     title (video_sdl2.cpp set_window_name; "title" pref becomes "x (SSS v)"),
     settings window titles (STR_PREFS_TITLE; macOS VMSettingsController),
     About, profile names. CI: Info.plist version must equal it; the macOS
     zip holds "ShapeShiftShaver <v>.app".
   - Screen: sizes = settings' size, Apple's 512x342 640x480 800x600 832x624
     1024x768 1152x870 1280x1024 1600x1200, host /1 /2 /3 (h >= 450, w >=
     640), none above the host (has_mode). IDs: APPLE_CUSTOM (settings),
     APPLE_HOST_1..3 by role, APPLE_832x624 / 1152x870 / 512x342 (timing
     Apple 832x624/1152x870 75 Hz). "Recommended" = kModeSafe (video.cpp
     video_mode_recommended; list from video_sdl2.cpp): h >= 480 and either
     the settings' size or whole pixels on the host (k*w == W or k*h == H).
     VModes[128]. Boot switch: Mac OS restores the size last chosen in
     Monitors (its Display Preferences) at the end of startup (Alex's
     0.1.12 jump to 1920x1080: a saved ID now meaning host /1); cscSwitchMode
     to another size is refused until a click or key press
     (video_user_acted), colors may change. Not verified under Mac OS here.
   - Profiles: "profilenext" (default true: one profile after each install;
     prof_start turns it off and SavePrefs) and "profile" (every session),
     GTK3 checkboxes (system pane rows 7-8), macOS in code
     (setupProfileControls, right of idle/JIT rows or below the 68k one).
     File: extfs folder if a writable dir other than "/", else Linux $HOME,
     else cwd; name ShapeShiftShaver-<v>-profile-<host>-<OS-arch>-<stamp>;
     header "Computer:" (hostname, OS, model, CPU; macOS hw.model, Rosetta).
     Network: ether.cpp ether_bytes/packets in/out, summary + timeline KB/s.
     Sampler 2 ms, 20 ms after an idle sample (weight 10): ~1.2 % of a
     2.1 GHz core while busy (measured), ~50 wakeups/s when idle.
   - Not done (asked, see report): probe "next start" (plan: built-in probe
     run before Mac OS boots, same engine, file in the shared folder), mouse
     wheel per app / real scrolling, background brake, BlockMove native,
     68k plan (data first).
   Report: tools/probe/results/2026-12-04-0.1.12-runs-and-0.1.13.txt.

33. 0.1.14 (4 Dec night), from Alex's 0.1.13 runs: probe 1.3 M4 = G4 (0/0/13/2);
   Mac Pro (Linux) 0/1/13/2: case 6167 fnmadd (negative denormal) without FI
   once (values right; 0.1.12 there: 0 flags; kprobe with glibc soft fma
   (GLIBC_TUNABLES=glibc.cpu.hwcaps=-FMA,-FMA4,-AVX2): 0 flags). Cause
   unknown; guard: ppc-execute.cpp ppc_fp_host_env_check() (MXCSR masks/FTZ/
   DAZ, x87 CW masks/precision; arm64 FPCR except RMode; rounding left
   alone) after SDL_PumpEvents (HandleInterrupt), at interrupt() entry and
   after VIDEO_VBL (video_vbl_checked, also for the JIT's gen_invoke);
   repairs counted in the profile header.
   - Drawing runs on the EMULATOR thread: VideoVBL (NATIVE_OP 2, in the Mac's
     VBL interrupt) calls present_sdl_video (SDL renderer made there); the
     redraw thread only diffs the frame buffer. Mac Pro profile: NATIVE_OP 2
     = 1.9 % of all time (24.8 updates/s, ~0.75 ms each): not the slowdown.
     Mac Pro probe speeds (int20M/fp4M/mem6MB/BMD ms): 0.1.9 233/112/1.9/92,
     0.1.11 302/198/4.3/164, 0.1.12 334/219/4.3/172, 0.1.13 255/148/2.3/123
     (varies ~1.4x run to run: clock/heat/load suspected, ~65 %). Profile
     now: "Screen:" renderer + GL_RENDERER (llvmpipe = no GPU) + scaling way,
     "Processor clock:" (Linux governor, turbo, max MHz), host FPU repairs,
     AFTER BOOT "processor:" (emulator thread % of a core via
     pthread_getcpuclockid / mach thread_info / GetThreadTimes, whole program
     via getrusage, drawing ms per update = prof_present_us around
     present_sdl_video), "while Mac OS was busy": thread %, fastest core MHz
     (/sys/.../cpufreq/scaling_cur_freq max), hottest coretemp/k10temp C;
     timeline columns cpu all %, emu %, draw ms/s, MHz, C. Sharp bilinear
     off when GL_RENDERER is llvmpipe/softpipe/Software/SWR.
   - video.cpp: palette gets no gamma (do_gamma never; gamma only via the
     window ramp, "gammaramp", all depths): 256 colors were brighter.
     cscGetConnection: kAllModesSafe dropped (it made every mode
     "Recommended"); refresh labels and timings 60 Hz (VESA 60 Hz where one
     exists, else timingUnknown). Not verified under Mac OS (no system disk).
   - Network: ether.cpp ether_count_sent() on NATIVE_ETHER_AO_SEND_PACKET
     (0.1.13 counted only ether_wput's path: 0 out). slirp.c
     slirp_is_quiet() (no TCP/UDP socket, no fragment, nothing queued):
     only then the 1 s sleep (it slept whenever no host fd was watched, e.g.
     a download's end, delaying the tail and retransmissions). Plume (Alex's
     app) got 1.6 of 2.5 MB once on the Mac Pro: maybe this, maybe Plume.
   - 4K projector on the M4 in "looks like 2560x1440": host sizes come in
     points (2560x1440, 1280x720, 848x480); macOS renders 5120x2880 and
     resizes to 3840x2160 (x0.75): 2560x1440 = x1.5 net (uneven letters),
     1280x720 = x3 net (even). Advice: "Default for display".
   - Linux installer: Settings desktop icon too (K menu: System).
   - Answers (report): USB Overdrive needs USB HID (SheepShaver has no USB:
     ADB only), so it cannot see our wheel; wheel step 2 plan = scroll-arrow
     clicks found from Mac memory (window list, controls), no extension.
   Report: tools/probe/results/2026-12-04-0.1.13-runs-and-0.1.14.txt.
   BlockMove lab facts (ROM 1.6, for B1 next): trap A02E/A22E -> ROM+039ee0
   = 68k "btst #9,d1; bne; FC12; rts; FC14; rts": two 68k-emulator escape
   opcodes, FC12 = BlockMove (flush), FC14 = BlockMoveData. Dispatch entries
   0x3fe090 / 0x3fe0a0 ("cmplwi cr7,r8,20; b handler") -> handlers 0x36a9b4 /
   0x36a9ac (PPC). Emulator registers: r8 = D0 (count), r16 = A0 (source),
   r17 = A1 (dest), r24 = 68k pc, r27 = next opcode, r29 = dispatch entry,
   r31 = EmulatorData; <= 20 bytes: lswx/stswx; FC12 > 20 bytes calls the
   flush routine at [r31+0xa08] (r3 = dest, r4 = count) before copying
   (unless cr1.eq), larger moves advance r16/r17; common exit 0x36a9c4
   (next opcode, D0 = 0 with flags, bgelr cr2, else b 0x36d0d4). Plan: native
   op for FC12/FC14 (memmove, JIT invalidation only where code exists, same
   exit), then InterfaceLib's BlockMove* for PPC callers; probe 1.4 checks
   A0/A1/D0 after trap and direct jsr calls first (G4 reference).

34. 0.1.15 (5 Dec, just after midnight), from Alex's M4 0.1.14 runs:
   probe 1.3 = G4 (0/0/13/2) and = his 0.1.13 M4 run on all 19,668 lines;
   speeds unchanged (136/60/0.69/35.5 ms). Profile 0.1.14: metal GPU,
   drawing 0.2 ms per update (0.5 %), emulator thread 99 % of a core while
   busy, network counted both ways (5.7 MB in, 0.1 MB out: Plume download
   fine on the M4), host FPU never changed. Mac 1365x768 in 1920x1080
   (x1.41: linear, below the 2x sharp threshold). Photoshop 6.0.1 crash
   (filter live preview): 108-129 s busy in system-heap PPC (10690d00
   area) + Menu Manager ROM+06db00 + 34k icbi flushes/s on one page;
   130-170 s filter code 1b9f2000; ~170 s 68k samples at pc 00000000 (a
   nil jump, probably the crash); cause unknown (emulation or Photoshop).
   Profile "Crash evidence" (sheepshaver_glue.cpp prof_crash_watch/
   prof_crash_report): DSErrCode (0x0AF0) new values 1..0x7fff with time
   (0xFFFF at boot ignored), 68k pc < 0x3000 (even, only while the 68k
   emulator runs: nat 0) or PPC pc < 0x3000 (aligned), shown when >= 3
   samples; ppc_illegal_count/_last_pc/_last_op (ppc-execute.cpp
   execute_illegal) and prof_fault_count/_pc/_addr (sigsegv_handler,
   ignoresegv branch). Lab no-disk boot: "none seen".
   Plume (github.com/alollini/classic-mac-tools, other conversation):
   plume/src/requete.c accepts a body shorter than Content-Length when the
   connection ends ("ferme"): the Mac Pro's 1.6 of 2.5 MB picture was saved
   as complete. Fix suggested to Alex (not pushed: other project): when
   annonce >= 0 and con < annonce, return ferme ? -1 : 0.
   Report: tools/probe/results/2026-12-05-0.1.14-M4-runs-and-0.1.15.txt.

35. 0.1.16 (5 Dec morning), from Alex's Mac Pro 0.1.14 run (56 min real
   work: AppleShare to the G4 by IP, Distiller on a heavy document; stable):
   probe 1.3 = G4 (0/0/13/2) and = M4 0.1.14 on every line (the 0.1.13 FI
   flag did not come back; host FPU never changed). Speeds int20M 315 ms,
   fp4M 111, mem6MB 1.9, BMD 93: fp/mem/BMD = 0.1.9, int still +35 %.
   Profile: radeonsi GPU (TAHITI), drawing 0.6 ms/update (0.9 %); 42-48 C
   (no heat); schedutil, turbo on, 3500 max, but while busy (emulator thread
   96 % of a core) the fastest core read 2276 MHz on average (1200-3500):
   clock often low (suspect: thread moving between cores, each new core
   starting slow; ~70 %). 690-1360 s: Mac OS idle-polling (8,500-9,000 idle
   calls/s, ~10 slept/s, idle 10-20 %, emulator 80-90 %, no disk/net/screen):
   idle_time()'s 50 ms settle keeps being reset by gaps > 2 ms (cause of the
   gaps unknown). AppleShare: from the G4 up to 1.2 MB/s, to it 0.1-0.4 MB/s,
   Mac 15-25 % idle meanwhile (latency-bound). Chooser/Network Browser empty
   = slirp (no AppleTalk, no SLP multicast); connect by IP; alias tip.
   Measurements added (no emulation change): sheepshaver_glue.cpp
   prof_clock_sample (100,000 dependent adds, best of 3, every 30
   HandleInterrupt calls while profiling: ~MHz of the emulator's core),
   Linux /proc/self/task/<tid>/sched se.nr_migrations and status
   voluntary_ctxt_switches (prof_emu_tid = gettid in prof_start);
   emul_op.cpp idle_gaps/idle_gap_us (gap > IDLE_BUSY_US, capped 1 s);
   ether.cpp ether_note_sent/arrival/taken (Mac send -> next arrival =
   network answer; arrival -> int_ack = Mac OS's take latency; take -> next
   send = Mac OS's answer), hooked in BasiliskII/src/Unix/ether_unix.cpp
   receive_func around sem_wait(&int_ack). New columns: measured MHz, work
   gaps/s, moves/s. VM check: ~3,200 "MHz", 0.0-0.3 moves/s.
   Offered: SLP answer from host Bonjour (Network Browser lists AFP servers,
   1-2 days); optional sudo test: performance governor.
   Report: tools/probe/results/2026-12-05-macpro-0.1.14-and-0.1.16.txt.

36. 0.1.17 (5 Dec afternoon), from Alex's 0.1.16 runs. M4 interpreter:
   probe 1.3 = G4 (0/0/13/2), speeds = 0.1.8 (int 1.41 fp 0.68 mem 1.79
   BMD 3.68 vs G4). Two hangs opening a QuarkXPress document from the
   AppleShare server: (1) hard freeze, Ctrl+Esc dead (= emulator thread not
   taking interrupts: SDL events are pumped in HandleInterrupt), force quit,
   no profile (written only at exit); (2) profile 13:08: from 199 s 100 %
   68k in a system-heap loop "move.w 16(a0),d0; bgt.s" = sync File Manager
   call waiting for ioResult; network 143 KB/s in at 200 s, then 0 both
   ways; Ctrl+Esc worked. Cause of (2) unknown.
   - Found (upstream code, Unix slirp glue, ether_unix.cpp): slirp ->
     Mac OS packets went raw into a byte-stream pipe read 1514 bytes at a
     time (ether_do_interrupt): queued short packets were merged (Mac OS
     keeps the first by its IP length, loses the rest: ACK bursts in
     uploads); Mac OS -> slirp wrote [len][packet] with blocking writes
     (macOS PIPE_BUF 512: a 1516-byte write can be split when the pipe is
     nearly full -> partial reads -> garbage lengths in the slirp thread);
     both write ends blocking -> slirp thread waiting on a full output pipe
     while the emulator waits on a full input pipe = deadlock (freeze (1)?
     ~50 %). Fix: BasiliskII/src/Unix/pkt_ring.h (SPSC ring, 128 x 1516,
     acquire/release atomics; symlink in SheepShaver/src/Unix), queues
     slirp_to_mac / mac_to_slirp, pipes = wake-up bytes only (all ends
     O_NONBLOCK; drain bytes first, then the queue: no lost wake-up);
     slirp_can_output() = queue not full (slirp keeps packets in its own
     queues; slirp_out_waits flag -> Mac OS pokes the slirp thread after
     draining); full queue toward slirp drops (TCP resends). Counters
     ether_ring_drops/waits (ether.cpp) in the profile. Windows unchanged
     (ether_windows.cpp already queues whole packets). Test:
     tools/ethertest/run.sh (200,000 packets, 2 threads: old pipe 10 %
     whole flat out, 50 % paced; new 100 % in order; TSan clean). Not run
     under Mac OS here (no system disk): Alex's copies decide.
   - Hang watch: snapshot adds A0's 32 bytes (68k mode: parameter block,
     ioTrap +6, ioResult +16), whether the reception thread waits for Mac
     OS to take packets (ether_ack_wait_since) and slirp's TCP state
     (slirp_tcp_summary in slirp.c: connections, so_snd bytes for Mac OS,
     smallest snd_wnd = window Mac OS offered, so_rcv bytes for the host).
     Profile written every 120 s and at once when a stuck stretch starts,
     same file per session (path fixed at the first write; mid-slice
     writes keep the slice's hot-block counts).
   - Clock measurement: 4 dependent one-cycle ops per loop turn (Ivy Bridge
     ran the 1-add loop at 2 cycles per turn: Mac Pro read 1818 with the
     fastest core at 3500 and turbo). Network timing pairs > 1 s ignored.
   - macOS settings: one NSPopUpButton profileMode (No profile / next
     session / every session) right of the 68k checkbox at the x of the
     Ignore checkboxes (0.1.13's two checkboxes overlapped them); 68k
     checkbox titled "68k DR Emulator (experimental)". Not seen on a Mac.
   - Mac Pro 0.1.16 (governor performance, set by Alex until restart): fastest
     core 3500 all the time, emulator thread 99 % of a core while busy;
     Quark print to file 74-96 % 68k, 1.8 MB/s read + 1.8 written, ~40 % of
     68k time in system-heap code 0x0e3100-0x0e3500 (File Manager from the
     System file? ~60 %): B3/B1 target; Distiller ~half 68k, half PPC.
     Probe file sent was empty: rerun asked. Profile numbers there use
     decimal commas (French locale via GTK's setlocale).
   Report: tools/probe/results/2026-12-05-0.1.16-runs-and-0.1.17.txt.

37. 0.1.18 (5 Dec evening), from Alex's runs at 16:24: M4 0.1.17
   interpreter, 3 sessions: A (15:52) stuck from ~25 s (68k 10b21000/
   10a2b300, PPC RAM+0x913000-0x95xxxx = same area as the Dec 4 hang, 0 idle
   calls, no faults, 22 packets out/2 in), no snapshot (hang watch waited
   for "boot end"); B probe = G4 (0/0/13/2), speeds = 0.1.8 interpreter;
   C AppleShare copy G4 -> local .dsk at 0.6-1.0 MB/s with Mac OS ~50 %
   idle (network round trip 2.8 ms, Mac OS's share 0.7 ms; G4 on 2.4 GHz
   WiFi: the link sets the speed), 0 queue drops; Cancel -> Finder alert
   "error -113" (dirNFErr) again after each OK -> Ctrl+Esc; 365 memory
   faults skipped (ignoresegv) at pc 10267914, address 01a6001c.
   Mac Pro 0.1.16 probe with governor "performance": int20M 181 ms, fp4M 94,
   mem 1.7, BMD 77 = fastest ever there (vs G4 0.84 0.73 1.25 1.59; schedutil
   runs 233-334 ms): the Mac Pro "slowdown" = CPU frequency scaling. Advice:
   /etc/tmpfiles.d line (one sudo command, persistent; see report).
   - Memory layout: Apple silicon build = DIRECT_ADDRESSING (NATMEM_OFFSET
     0x400000000000), RAM at 0x10000000 (RAM_BASE), low memory 0-0x3000
     separate; Linux real addressing = RAM from 0 (memory_mapped_from_zero);
     macOS x86_64 = REAL_ADDRESSING + -pagezero_size 0x3000 + PAGEZERO_HACK
     (RAM at 0 if mmap allows, else anywhere: the profile header now tells).
     A read of a real-Mac RAM address below RAMBase faults on the M4;
     ignoresegv skips it, and on arm64 aarch64_skip_instruction only moves
     pc (the host register keeps a stale value: wrong data, not 0). Theory
     (~35 %): such reads cause M4-only errors (-113 loop). Fix: main_unix.cpp
     tries RAM at 0 in direct addressing too (pref "ramzero", default true),
     once per computer: marker ~/.shapeshiftshaver_nvram-ramzero (macOS;
     Linux: xpram_name + "-ramzero"; xpram_name exists on Linux only, and
     macOS sets its PRAM path later in InitAll) ("trying" before the
     first start, "ok" when the tick thread sees idle_calls > 0, "failed" if
     a start finds "trying": old place for good + WarningAlert; delete the
     file to retry). Lab: Linux direct-addressing build (configure
     --enable-addressing=direct,0x400000000000 --disable-jit) crashes early
     in BOTH layouts (native routine host addresses ~0x500100 used as Mac
     addresses: Linux direct mode is not usable), so only the trial logic
     was tested there (trying -> failed + alert -> old place; ok -> RAM 0).
     First real test = Alex's M4.
   - Profile: "Mac memory: RAM at .., ROM at .." header line; faults listed
     by pc (first 4 places: count, times, last address, traceback name,
     "RAM on a real Mac" when RAMBase && addr < RAMSize; prof_note_fault,
     prof_t_now since prof_secs is in an anonymous namespace); hang watch
     from the first idle call (prof_boot_end >= 0 || idle_calls); slirp
     summary counts SS_ISFCONNECTING; ether_last_in_us/out_us -> "last
     packet from the network / Mac OS sent: N s before"; nil-pc evidence
     ignores 0x2800-0x3000 (XLM area: Execute68k's return opcode 0x284c:
     the Mac Pro's "68k nil pc 0000284e" was that).
   - README: disk images in a normal folder, not Dropbox/iCloud (Alex keeps
     his .dsk in Dropbox shared by two machines: sync traffic on the weak
     WiFi, versions replacing each other).
   - macOS 27 removed the AFP client (Finder); Mac OS 9 in SSS speaks AFP
     itself through slirp: unaffected (a bridge for Alex's G4 files).
   - Alex: network copies less reliable than in SheepShaver 2.5 (Intel
     mini). Fair test asked: same copy with SSS on the Intel mini.
   Report: tools/probe/results/2026-12-05-0.1.17-runs-and-0.1.18.txt.

38. 0.1.19 (5 Dec night), from Alex's Mac Pro 0.1.18 run (19:01-19:20, JIT,
   governor performance): probe 1.3 = G4 (0/0/13/2), int20M 197 ms fp4M 99
   mem 1.6 BMD 80 (= the 15:27 "performance" run within 8 %). Profile:
   "Mac memory: RAM at 00000000" (Linux), no crash evidence, measured core
   ~3200-3350 MHz (4-op loop; fastest core 3500). Alex's stopwatch, same
   heavy documents, real G4 vs Mac Pro: Quark print to file 23 s vs 48 s
   (2.1x slower: 77-93 % 68k, hot system-heap 68k 0x0e3100-0x0e3600),
   Distiller 3:10 vs 2:25 (1.3x faster; ~50 % 68k): 68k = the gap (no DR
   emulator in SSS: "in RAM (translated) 0 %"). Pull from the G4 3-4x
   slower than push (profile: pull 136 MB at 300-800 KB/s, push 400-750
   KB/s; 0.1.16 had push 0.1-0.4 MB/s: the 0.1.17 queues helped pushes).
   Mac Pro WiFi: fast.com 37 Mbps down / 15 up. Server alias: 2+ min wait
   then "volume not found"; hang watch caught it (954-1052 s): no TCP
   connection in slirp, last packet from the network 325 s before, Mac OS
   sending (AppleTalk NBP / SLP lookups slirp drops); 68k name InitCursorCtl
   (spinning cursor). Keychain did not match when reconnecting by IP.
   - slirp tcp_fconnect (outgoing host sockets) had no TCP_NODELAY (accepted
     sockets had it; libslirp sets it): with Nagle a request reaching slirp
     in two segments, or a pipelined second request, waits for the server's
     delayed ACK. Now set (tcp_subr.c is latin-1: edit as bytes). Theory for
     pull < push: ~50 %. slirp itself ACKs at once (header prediction) or
     within FAST_TIMO 2 ms; its Nagle toward the guest is off ("1 ||").
   - Profiles: hot-code lists show the routine name (prof_find_name68 for
     68k MacsBug names, prof_find_name for PPC traceback tables, first one
     after the 256-byte block); prof_name_char: stricter name characters
     (letter/_/. first; then alnum _ % . : < > ~), also used by the hang
     snapshot. Lab no-disk boot: ROM+0c0600 strchr (68k), ROM+170400
     strncpy, ROM+175100 strcoll (PPC).
   - README: AppleShare section (no AppleTalk under slirp: no Chooser
     list, aliases wait ~2 min; use Server IP Address + Add to Keychain).
     Web: AppleShare 3.7 aliases/auto-mounts with AppleTalk+TCP showed 30 s
     delays (netatalk-admins 1997); ResolveAlias fails with AppleTalk
     inactive (macnetworkprog 2003): no "turn AppleTalk off" advice.
   - Asked: SheepShaver 2.5's network setting on the Intel mini (slirp or a
     bridged interface: bridged carries AppleTalk = aliases, Chooser list).
   Report: tools/probe/results/2026-12-05-macpro-0.1.18-and-0.1.19.txt.

39. 0.1.20 (6 Dec), from Alex's Mac Pro 0.1.19 runs (JIT, governor performance):
   probe 1.3 = G4 (0/0/13/2), fastest there yet (int20M 179 ms, fp4M 92, mem6MB
   1.47, BMD 75.8; G4 217/129/1.34/48). SheepShaver 2.5 on the Intel mini also
   uses slirp (Alex). Quark print to file 80 s twice (0.1.18: 48 s): same
   205-221 MB written, read = written; in slow runs a system-heap 68k routine at
   0x0e3100-0x0e3500 takes ~40 % of 68k time for 60 s (0.1.18: 13 %); 0.1.16
   (13:40) was 80 s too: 48 s was the outlier, CPU unchanged. Cause unknown
   (data-dependent; File Manager allocation? ~30 %); the "strcpy" name may
   belong to the next routine. Distiller 140 s (= 0.1.18). Hang at the end
   (Wi-Fi lost): 1750-1830 s SynchIdleTime polled 10,000/s, 0 network, 0
   screen updates, then 120 s of shutdown (62 idle calls/s, all slept), quit by
   itself. Two instances on one disk (09:53 + 10:06, the second ran Mac OS's
   disk check). ROM 1.6 traps: A030 OSEventAvail 0x10d8c, A054 UprString
   0x10ff8, ABF1 0x58ef2 (059a00 hot when polling), ABC9 0x5a040.
   - Disks (BasiliskII/src/Unix/sys_unix.cpp): flock LOCK_EX (writable) /
     LOCK_SH (read-only) | LOCK_NB after open (was macOS O_EXLOCK only,
     silent), O_CLOEXEC; EWOULDBLOCK -> SysDisksInUse() -> SheepShaver main.cpp
     InitAll ErrorAlert + false. Windows: share mode 0 already;
     ERROR_SHARING_VIOLATION recorded. Replaced image: img_dev/ino (writable
     files), SysCheckReplacedDisks every 5 s (emul_op.cpp OP_IRQ 1 s block):
     stat(name) differs or ENOENT -> WarningAlert once; SysRescueReplacedDisks
     first in ExitAll: pread copy to "<name> (rescued date time)<ext>"
     (fallback $HOME), the file at the name untouched. Sys_close: F_FULLFSYNC
     (macOS) / fsync for writable images. Lab: second instance alert + quit;
     rename-over -> warning, rescued copy = old content (md5).
   - Restart: ROM 1.6 _ShutDown (A895 0x32b52) sel 1 power off 0x32cfe, sel 2
     restart 0x32bc6 -> shutdown procs -> 0x32c08 bsr 0x32f18 (hardware
     restart; d0 'SamB' d1 'WLSC'; also vectors at [$2068]+0x10/+0x2C).
     Upstream made 0x32f18 an RTS; then the code loops (bra * at 0x32c42 /
     0x32c7a, by low-memory flags) or jmp (ROMBase+$0A) = Mac OS boots again
     inside the running emulator (devices not reset: the forum's "restart may
     freeze or crash"). Now EMUL_OP RESTART (op 54, FE79) + RTS there
     (rom_patches.cpp shutdown patch); pref restartrelaunch (default true) ->
     RelaunchRequested + QuitEmulator(); main_unix.cpp Quit() end: relaunch()
     (FD_CLOEXEC on fds 3-4095, SSS_RELAUNCHED=1 -> no settings window, execv
     /proc/self/exe or _NSGetExecutablePath with argv copied at main start);
     Windows CreateProcessA(GetModuleFileName, GetCommandLine). Lab
     (ShutDown(restart) from a task-level hook): 40 cycles in 20 s, same pid,
     fds 3-14, lock released each time.
   - slirp: tcp_subr.c so_watch_link on outgoing and accepted host sockets:
     SO_KEEPALIVE; Linux TCP_USER_TIMEOUT 30 s (18), KEEPIDLE 30 / INTVL 5 /
     CNT 3 (4, 5, 6); macOS TCP_RXT_CONNDROPTIME 0x80, KEEPALIVE 0x10, 0x101,
     0x102; Windows TCP_MAXRT 5, 3, 17, 16 (numbers written in: slirp's tcp.h
     replaces netinet/tcp.h). socket.c so_dead_link (ETIMEDOUT ECONNRESET
     ECONNABORTED EHOSTUNREACH ENETUNREACH ENETRESET EPIPE; WSA* on Windows)
     -> SS_DEADLINK 0x400 -> slirp.c poll loop tcp_drop = RST to the guest
     (was FIN, an orderly end); dropped in the loop, never inside soread
     (use-after-free). tools/slirptest/run.sh (CI, sudo): reset -> RST (old
     FIN); server cut off by iptables -> RST after 30.3 s (old: none in 100 s).
   - Busy cursor: video_sdl2.cpp update_busy_cursor (VideoVBL): EventQueue
     head 0x14c, evtQWhat (+6) 1/2/3/5, Ticks (0x16a) - evtQWhen (+12) > 120
     -> our clock cursor (drawn in code, scaled) shown; restored when taken.
     Pref busycursor (default true). Queue head is ffffffff at the no-disk
     "?" screen (guarded); lab with a fake queued mouseDown: on, then off.
   - Screen: APPLE_WIDE_624..870 (0x91-0x94) after APPLE_512x342: host shape
     at 624/720/768/870 lines (host wider than 4:3; width nearest multiple of
     8; skipped within 8 px of a size of that height), recommended. GTK3
     resolution combo filled from the monitor (Apple sizes that fit, the 4
     wide, half screen, Maximum; typing kept; tooltip); macOS "Common sizes"
     pull-down right of Width (setupSizeMenu; not seen on a Mac). Xvfb
     1920x1080: 1112x624 1280x720 1368x768 1544x870; 1920x1200: 1000x624
     1152x720 1232x768 1392x870.
   - README: Linux governor once for good (tmpfiles.d), disks, rescue, lost
     server, Restart, busy cursor, widescreen sizes.
   Report: tools/probe/results/2026-12-06-macpro-0.1.19-and-0.1.20.txt.

40. 0.1.21 (6 Dec afternoon), from Alex's 0.1.20 Mac Pro runs: probe 1.3 = G4
   (0/0/13/2) and = 0.1.19 on all 19,668 lines (int20M 180 ms, fp4M 91.5,
   mem 1.55, BMD 77.0); second instance on the same disk refused (works);
   widescreen sizes listed. Profile decode (ROM 1.6): ROM+00ef3c = sync I/O
   wait spin (move.w (a0),d0; bgt), 00ef44 poll-proc loop (InPollGlobals);
   010fe6 = _Delay (A03B) spin on Ticks; 010ff8 UprString (A054); 059a80 =
   Gestalt (A0AD at 058ea2) binary search (hot when idle); 312b00-313d00 =
   nanokernel interrupt path; ROM+46xxxx = the emulator's copy at
   ROM+0x400000. NATIVE_OP 2 VBL, 3 VIDEO_DO_DRIVER_IO (Monitors), 7 ether
   send, 8 ETHER_IRQ; EMUL_OP 29-32 Time Manager/Microseconds, 52 IDLE_TIME_2.
   - 68k DR emulator (B3 found in the ROM): Eric Traut's translator at ROM
     0x370000 (64 KB, copied to DR_EMULATOR_BASE 0x68070000), cache
     DR_CACHE_BASE 0x69000000 (512 KB; the ROM's own boot code 0x0c4aa0
     sizes 8 or 12 x 64 KB at that base). The interpretive emulator's
     BRA/BSR/BEQ/DBcc/JSR/JMP/RTS/RTE handlers and all A-line traps do
     "mtctr r23; bgtctr cr1": r23 = EmulatorData+0xa00 (hook: interpreter
     stub ROM+46d920, DR entry 0x68077964 when on); cr1.un = DR on (set only
     by FE05 selector $12, A0 bit 0, state ED+0x7a0&3 == 3), cr1.gt =
     cr1.un and SR allows (recomputed at SR changes/RTE; off at interrupt
     level). The bit lives in the 68k context's CR: Execute68k (fresh CR)
     runs interpretively. Setting jit68k (was a dead switch since upstream
     2004-2005: "occasionally crashes", "not stable enough yet"): main_unix
     maps both areas (DREmulatorReady; Windows: never), OP_RESET writes ED+
     7a0=3, 7c0/7c4 cache, b00/b04, copies the code (Mac2Mac_memcpy; the old
     host memcpy crashed), ROM patch after EMUL_OP RESET: jmp
     DR_ON_PATCH_SPACE 0x2fd2c0 = movem d0/a0; moveq #$12,d0; movea.l #1,a0;
     FE05; movem; rts (DR on in the boot context, inherited by Mac OS).
     GTK3 checkbox "Enable built-in 68k DR emulator (experimental)", macOS
     "68k DR Emulator (experimental)". Default off. Lab (/tmp/lab21, hooks in
     lab_dr.inc, never committed): loops 470-560 M 68k instr/s vs 85-150
     interpretive (3.5-5x); boot at the "?" screen translated (~45k words);
     9,000 random 68k blocks (tools: gen68k.py/cmp68k.py in /tmp/lab21/gen,
     ALU/shift/mul/div/BCD/bitfield/memory/Bcc/DBcc) identical to the
     interpreter except ADDX.B/W right after CLR.L d16(An): DR gives Z=0 C=0
     (spec and unicorn: Z unchanged=1, C=1); same with the PPC interpreter,
     so Apple's DR bug, as on a real Mac (if the G4 runs the DR: ~85 %).
     Without a flush the DR runs old code (like the real one; HW28);
     FlushCodeCacheRange (_HWPriv 9) and FlushCodeCache work; traps
     (A975, A055), EMUL_OPs and interrupts inside translated code work.
     Lab tick loss (2.1 GHz VM, software screen): 17 % off, 25 % on.
     Next: 68k probe (Retro68 m68k app: SMC detector = is the DR on, random
     blocks, speed) run on the G4 and in SSS; DR default on if Alex's runs
     agree.
   - Profiles: 68k time split interpretive / DR translated / DR itself /
     other PPC (hot68 only from interpretive samples: r24 is not the 68k pc
     in DR code); hottest 16 bytes per hot 68k block + ROM trap within 1 KB
     before it (ROM+0x22 trap table); "68k emulator:" header line; clock
     ticks lost (TickStats: triggered, skipped while XLM_IRQ_NEST, merged,
     served); network: time until EtherIRQ ran (ether_note_irq) and TCP
     shape (ether_tcp_note on the slirp paths: bursts each way, turn times,
     windows offered). Hang watch 68k stack = r1 (68k a7; was r23, wrong
     since 0.1.12).
   - Network: OP_IRQ takes INTFLAG_ETHER before INTFLAG_VIA (VBL draws the
     screen first otherwise).
   - Not done: spin waits (Delay, sync wait) as host sleeps (quiet, not
     speed); BlockMove native (not hot in any profile so far).
   Report: tools/probe/results/2026-12-06-macpro-0.1.20-and-0.1.21.txt.

41. 0.1.22 (6 Dec evening), from Alex's M4 0.1.20 runs (his own report, 17:00):
   probe 1.3 = G4 (0/0/13/2). 15:21 session: AppleShare copy G4 (Wi-Fi) -> M4
   stalled at 40.6 of 123.6 MB (~2170 s, after 20 s of PPC
   .clear_stackframe_backlink 37-53 % with 2,000+ blocks compiled/s), alert
   "connection has unexpectedly closed down [15:58]" ~145 s later (AFP's
   own timeout, not our 30 s rule), then reconnect stuck at "Contacting
   192.168.1.107" even after a G4 reboot; worked after an SSS restart
   (cause unknown: no packet counts then). 16:07: Quark print to file
   fast, Distiller "ioerror; OffendingCommand: awidthshow" (same job fine
   on the Mac Pro: copied files suspected, maybe partial ones from the
   failed copy); second copy -> SSS quit by itself at 2378 s (profile
   written at exit = a QuitEmulator path; "2 illegal" = tweqi r3,0 at
   0dec07a0, possibly passing checks). Save and Quit at the "?" screen did
   nothing; RAM-at-0 warning after a "?"-screen start.
   - Primary opcode 6 (SheepShaver's escapes) honoured only where SSS put
     them (sheepshaver_glue.cpp sheep_op_place_ok: ROM area, SheepMem
     (thunks.h SheepMem::Contains), DR areas when DREmulatorReady; compile1
     refuses elsewhere -> execute_sheep -> stray: counted, skipped with
     ignoreillegal). Garbage words 0x18xxxxxx could EMUL_RETURN / bogus
     selector (FATAL, silent quit) / RESTART / DISK_PRIME with garbage
     registers. Lab: no strays in boot, DR trap test (EMUL_OP in DR code)
     fine; PPC code in RAM with 4 stray words returns normally.
   - tw/twi (not in the decode tables: execute_illegal): condition
     evaluated; passing = no-op (was counted + printed as illegal);
     failing = ppc_trap_count. stderr prints capped at 20.
   - Quit reason: main.cpp SetQuitReason/QuitReasonText (first wins):
     emul_return_quit (Mac OS shut down), OP_RESTART, bogus EMUL_OP /
     NATIVE_OP (+ ErrorAlert, were silent printf), Ctrl+Esc (VideoVBL),
     SDL_QUIT with no volume, host fault (Linux), main loop returned.
     Profile "Session end: at N s: reason" (final write) or "not yet"
     (periodic writes: left like that = crash / force quit).
   - Crash notice (WarningAlert once per session, from HandleInterrupt):
     first illegal / failed trap / stray / fault at addr >= RAMSize
     (prof_note_fault; below RAMSize = RAM on a real Mac, our artefact).
     Env SSS_NO_ALERTS for headless tests. Crash places: prof_ills[6]
     (kind, n, times, lr) with traceback names at write time.
   - SDL_QUIT (window close, Save and Quit) with VCBQHdr.qHead (0x358) == 0
     (no volume mounted, "?" screen): emerg_quit (quit at once); else the
     Power key as before (Mac OS asks).
   - ramzero "ok" also when TickStats[3] >= 600 (10 s of ticks served).
   - Network events (ether.cpp ether_event, first 16 + last 48, spinlock;
     slirp via libslirp.h slirp_event_hook, SLIRP_EVENT macro): connecting,
     connected / failed (ms, strerror; slirp_now_ms), failed at once
     (ICMP unreachable to Mac OS, which keeps trying), host closed, link
     lost (+ reset to Mac OS), slirp timer drops; Open Transport opened /
     closed the driver, streams bound / unbound / closed while bound,
     first packet no stream takes, first allocb failure; queue toward
     slirp full; sampler watch: Mac OS not taking packets 3 s, slirp not
     taking Mac OS's packets 3 s (ether_m2s_put/got, ether_sl_turn_us).
     Timeline: packets in/out per second. tools/slirptest: events checked,
     new "refused" case.
   - slirp SSS_LINK_TIMEOUT 120 s (was 30; AFP itself waits ~2 min); the
     test builds with 30.
   - tools/kprobe/test_intjit (CI: x86 JIT 200k + tiered, arm64 qemu 50k +
     tiered, Apple silicon 200k + tiered): random blocks of integer ALU/
     rotate/compare/CR/XER-LR-CTR moves, loads/stores of all widths (update,
     indexed, byte-reversed, lmw/stmw, lswi/stswi, dcbz, lwarx/stwcx.),
     FP/vector loads/stores (lfs/stfs), forward bc, bdnz loops, bcl/mflr,
     computed bctr/blr; low region (inline memory path) and 0x68000000
     (arm64 helpers); compares GPR/FPR/VR/CR/XER/LR/CTR/FPSCR + 64 KB.
     KP_REPS=n with KP_JIT_THRESHOLD: interpreted, then compiled, chained.
     arm64: 1.6 M instructions identical under qemu, 5.3 M on real Apple
     silicon (CI macos job, run 47676753663). x86 found a real
     bug: stfs in the single-denormal range (exp 874-896) rounded in the
     precompiled op (interpreter truncates, Book I); gen_stfs_guard now
     sends every 0 < |x| < 2^-126 to the exact handler (constant
     0x701fffffffffffff). Then 29 M instructions identical. arm64 keeps
     stfs on the handler (not whitelisted); kpx_fp_store_single (arm64
     helper, unused for stfs) still rounds there.
   - Probe console (15:21 screenshot): 6 lines blank between vec-perm and
     estimates2 (file complete). Not reproduced; the dirty-box diff and
     present path show no lost update (one look); watch.
   Report: tools/probe/results/2026-12-06-M4-0.1.20-and-0.1.22.txt.

42. 0.1.23 (6 Dec night), Alex's request (0.1.22 still untested by him):
   right mouse button = Control-click (Mac OS 9 contextual menus: Empty
   Trash, Show Original). Setting "rightbutton": "ctrlclick" (default; any
   other value too) or "button2" (old ADB button 1 = SheepShaver; also when
   the setting is absent: Basilisk II has none). video_sdl2.cpp sends ADB
   code 3 (CTRL_CLICK, adb.cpp); ADBInterrupt sends Control (Mac key 0x36)
   through the keyboard handler right before the button-0 press and
   Control-up right after the release (keys otherwise go after buttons, so
   the key ring would be too late); mac_ctrl_down = what Mac OS was last
   told about 0x36 (user already holds Control: nothing extra);
   ctrl_click_ctrl also sets Talk 2's Control bit; adb_key_talk = the old
   key-loop body. Left + right held together share button 0 (released at
   the first release; harmless). Lab (ROM 1.6 handlers, "?" screen, real
   SDL events, /tmp/lab21 SSS_LAB_RCLICK / SSS_LAB_SDLRIGHT): KeyMap byte 7
   (0x17b) bit 0x08 set during the mouse talk, cleared after; user-held
   Control and fast press+release in one interrupt fine; button2 = ADB
   button 1, no Control. GTK3: Input tab row 7, GtkComboBoxText
   "rightbutton" (item ids = values; str_combos in prefs_editor_gtk3.cpp,
   cb_combo_str); Xvfb: shows, saves, reloads. macOS: NSPopUpButton in code
   (setupRightButtonMenu) right of Lines to Scroll in the Mouse/Keyboard box
   (nib: row free from x 223 to 516); not seen on a Mac. Windows README
   (written by build.yml) explains the line. menu.ui: Start/About
   ShapeShiftShaver. SDL1/SDL3/X11 back ends keep the old mapping (not built).
   Test list for Alex (0.1.20-0.1.23 items not yet tried):
   tools/probe/results/2026-12-06-0.1.23-test-list.txt.

43. 0.1.24 (7 Dec), from Alex's 0.1.23 runs (Mac Pro 07:48-08:28, M4
   08:44-09:05). Right-click = Control-click works on both (Empty Trash,
   Show Original); GTK right-button row ok. Probe 1.3: M4 DR off and on
   0/0/13/2; Mac Pro 0/1/13/2: case 18163 (fctiw f25,f30 of 3.8e-301, then
   fres f16,f28 of 2^31: fres exact, so FI must end 0) kept fctiw's FI=1,
   as if fres's FR/FI record had been dropped. Not found in code (record
   writes: fp arith, fctiw/frsp clear, interrupt settle/restore, JIT
   gen_fp_exact; fres/fctiw/mffs always on exact handlers, also x86 JIT);
   intermittent like 0.1.13's case 6167 (Mac Pro only, ~2 of 12 runs).
   Watch. Speeds vs G4: Mac Pro int 0.87 fp 0.75 mem 1.19 BMD 1.68; M4
   0.61 0.45 0.51 0.74 (DR on = off: PPC only).
   - GTK3 JIT tab (jit, jitfpu, jit68k, jitlazyflush, jitinline) had no
     toggled handler in prefs-editor.ui (UPSTREAM too, since GTK3; GTK2 had
     tb_jit_68k): ticking did nothing, Start saved the old values. Alex's
     Mac Pro "DR on" runs were DR off (profiles: interpretive). Fix: the
     signal line cb_check_box on the five. Xvfb: toggles saved; lab with
     jit68k true: "DR, Apple's translating one". Offer upstream.
   - M4 DR on (macOS window works): Distiller 74 s -> 60 s; 68k time 28 %
     interpretive, 44 % translated, 24 % DR itself; our JIT 1918 blocks
     compiled/s (DR output), invalidations 3635/s on the DR cache pages
     0x6901xxxx, JIT 0.2 %; no crash evidence. Mac Pro (DR really off):
     Quark print 86 s (G4 23 s), Distiller 153 s; 68k 96 % while printing,
     system-heap 68k 0x0e3000-0x0e3600 ("strcpy" after it) ~60 of the 86 s:
     the main Quark target (B1/B3). Same routine hot in M4 Acrobat Reader
     viewing (53-72 % of 68k, disk 7-10 MB/s read; the Mac Pro read ~1
     MB/s viewing): file-system path? Profile now dumps 64 bytes of the 3
     hottest RAM 68k loops (prof_hot, kind 0, i < 3; never commit them).
   - M4 session 084554, 453-482 s: emulator thread 2-3 % of a core, 0 idle
     calls, 0 screen updates, snapshot at the IDLE_TIME_2 patch: Mac OS
     paused. macOS runs the emulator on the MAIN thread (emul_thread =
     main()); Settings... = [NSApp runModalForWindow:] (prefs_macosx.mm
     openPreferences), menus held open and window drags block it too.
     Hang watch now records the emulator thread's CPU over the stretch
     (cpu_start_ms/cpu_end_ms, prof_cpu_emu_ms): < 30 % = "PAUSED, not
     stuck". Lab (sleep 30 in HandleInterrupt): "0 % ... PAUSED"; busy
     stretch: "63 % ... kept working". Profile header: jit68k on but areas
     refused is now said (was "setting off").
   - Stuck Shift/Cmd after macOS Shift-Cmd-4 (key-ups go to the screenshot
     UI; the window keeps the keyboard, so SDL's focus-loss reset never
     runs): video_sdl2.cpp fix_stuck_modifiers() before a mouse-down, a
     non-modifier key-down and on FOCUS_GAINED (macOS, SDL >= 2.24): SDL
     thinks a modifier is down but +[NSEvent modifierFlags] has none
     (utils_macosx.mm host_modifiers_up) -> ADBReleaseModifiers (adb.cpp:
     key-ups for 0x36 0x37 0x38 0x3a 0x7b 0x7c 0x7d held in the matrix),
     then SDL_ResetKeyboard; SDL_KEYUP now only sends ADBKeyUp for keys
     down in Mac OS (ADBKeyIsDown), so no double key-ups. Linux/Windows:
     SDL resets the keyboard on focus loss already. Not run on a Mac here.
   - M4 uploads to the G4 160 KB/s (1 packet each way per ~8.7 ms), Mac Pro
     490 KB/s; downloads M4 1.3 MB/s. slirp's window to Mac OS averaged
     37.9 KB on the M4 vs 63.8 on the Mac Pro: data waited for the M4's
     host connection to the G4 (host path, ~65 %). slirp acks at once in
     header prediction (TCP_REASS path: delayed, FAST_TIMO 2 ms). No host
     check by a macOS copy (macOS 27: no AFP client; Tiger = SMB1, password
     login reportedly refused by recent macOS). Next: the profile reads the
     host sockets' TCP state from the slirp thread (Linux TCP_INFO, macOS
     TCP_CONNECTION_INFO: srtt, peer window, cwnd, resent), in a file apart
     from slirp's own tcp.h (it replaces netinet/tcp.h there).
   - Probe window blank lines (screenshot 08:57:20): transient, the file is
     complete; probe prints via Retro68's console (printf, no event loop
     until "Press Return"): likely its redraw timing; cosmetic.
   Report: tools/probe/results/2026-12-07-0.1.23-runs-and-0.1.24.txt.

44. 0.1.24 (same version, 7 Dec midday), Alex's Catalina runs of 0.1.23
   (Mac mini 2012, JIT): probe 1.3 = G4 (0/0/13/2), = M4 0.1.23 on all
   19,668 cases, = Mac Pro except its 18163 FI flag; vs G4 int 0.84 fp 0.68
   mem 1.80 BMD 1.98. Intel macOS: RAM not at 0 (ASLR loads the program low,
   ~0x0ef34000: RAM 0dd66000/107d7000/10adf000, ROM 1de00000/20800000/
   20b00000, new place each start). Session 10:58:44 (67 s): from 10 s the
   emulator thread at 3-5 % of a core, ticks not served: paused (Settings
   window, ticking the DR box, ~85 %). Next start, DR on: crash ~4 s in
   (10:59:57): the Mach exception thread died in sigsegv_handler ->
   dump_disassembly -> read_mem at 68081314 (pc 68081334; only 68070000-
   6807ffff and 69000000-6907ffff mapped). On a real Mac ROM 0x300000-
   0x3fffff is mapped at 68000000: 68081334 = 68k interpreter dispatch entry
   for opcode 0266 (ANDI.W #,-(A6)) + 4 ("b handler"). Not found why: the
   DR's 16,384 words (decoded one by one: capstone's linear sweep stops at
   68071034) hold no branch leaving its 64 KB; it emits branches only to
   itself (r7 = [ED+0xb00] + 0x280...) and cache->cache (chaining via the
   hash at [ED+0xb04]); its interpreter exit loads r29/r30 from ED+0x74/0x78
   (= ROMBase+0x480000/+0x460000, checked in the lab); 8,100 branches of
   translated code (lab dump) point only there. Lab boots with the DR to the
   "?" screen: fine with RAM at 0, RAM 0x10000000 + ROM 0x14000000, RAM
   0x10000000 + ROM 0x20000000. Intel macOS keeps low memory and kernel data
   in gZeroPage/gKernelData (vm.hpp redirect); every basic and FP/vector
   load/store op of ppc-dyngen-ops-x86_64_macos.hpp redirects, lmw/stmw/
   lwarx/stwcx/dcbz do not (DR code and lab translations use none);
   handle_badaccess emulates 7 x86 forms. Candidates: a DR path past the
   lab's boot, or the Intel-macOS memory scheme (about even).
   Fix: ppc-cpu.cpp ppc_code_base/size (RAM, ROM area, SheepMem, low
   memory, kernel data x2, DR areas); ppc_check_new_block() at the start of
   jit_interpret_block (cold blocks) and compile_block, never per
   instruction; compile_chain_block sends unlisted targets back to the loop;
   decode-cache interpreter unchecked. LESSON: do not edit execute()'s JIT
   loop: 85234729 added two inert lines there (check + a global store) and
   kprobe's x86 JIT probe crashed (codegen's code pointer overwritten with
   probe text; globals alone and the chaining change alone were fine);
   the fix keeps execute()'s machine code identical (objdump: 286
   instructions, 0 differ). [Explained 12 Dec, item 70: compiled code did
   not give back r15 (op_execute); kpx_jit_enter keeps it now, so
   execute() can be edited again; the UBSan gate in CI watches.] Outside -> ppc_new_block_hook = stray_jump_hook
   (sheepshaver_glue.cpp): mac_readable (write() to a pipe -> EFAULT; Windows
   VirtualQuery) rules out false alarms; message (pc, ppc_last_block_pc =
   last new block started, lr,
   ctr, 68k pc), ILL_JUMP evidence, SetQuitReason, ErrorAlert, QuitEmulator;
   DR on -> jit68k false + SavePrefs. Fault handler: dump only readable
   words; DR emulator area counts as mac_fault. Lab (call_macos of a fake
   TVector -> 68081334, DR off/on): clean quit, profile session end, DR off.
   Lab artefact (no disk, since 0.1.20): DR off -> 131,072+ skipped faults at
   ROM+0x4ff270 writing 69000000-6907fffc; none in Alex's profiles.
   README/notes: Catalina tested; DR off on Intel Macs for now; macOS <= 12
   Gatekeeper path. Hardware detection (Alex): agreed (start-time detection,
   old path kept, CI with features masked); profiles: 68k 50-96 % of busy
   time, FPU < 1 % of all, AltiVec ~0; his 2012-2013 Intel CPUs lack FMA3/
   AVX2 (2018 mini has them): old machines gain from the 68k side.
   Report: tools/probe/results/2026-12-07-catalina-0.1.23-and-0.1.24.txt.

45. 0.1.25 (7 Dec afternoon). Alex published 0.1.24 (12:26 UTC) and ran it
   on Mojave 10.14.6 (second Mac Pro 2013, 8-core) and Catalina; his files
   did not come with the message (asked again). Catalina DR on: "instant
   crash, black screen, error message" = probably 0.1.24's stray-jump stop.
   - Alex's spec: middle button = F13. Setting "middlebutton": "f13"
     (default; any other value too) or "button3" (ADB button 2, also when
     absent: Basilisk II). video_sdl2.cpp and video_sdl3.cpp: middle_f13,
     middle_f13_held, MAC_KEY_F13 0x69; down = ADBKeyDown(0x69) once; up /
     SDL focus lost / grab_mouse() / ungrab_mouse() = middle_f13_release()
     (ADBKeyUp only if ADBKeyIsDown: a real F13 key may have released it).
     prefs_items.cpp entry + default; GTK3 Input row 8 GtkComboBoxText
     "middlebutton" (str_combos); macOS setupMiddleButtonMenu: mouse wheel
     row right of its popup (nib free x 330-516; label "Middle Mouse
     Button:" / "Middle Button:" / "Middle:", first leaving >= 90 pt; not
     seen on a Mac); Windows README line 5 (build.yml + tools/ci copy).
     SDL3 compile-checked with SDL 3.2.26 headers (-DUSE_SDL3; a planted
     error was caught). Lab (/tmp/lab21 SSS_LAB_SDLMIDDLE, real SDL
     events): KeyMap byte 13 (0x181) bit 0x02 = F13 down while held, up
     after release, focus loss and Ctrl-F5; button3: never.
   - Quark pictures "Modified" on Mojave only (same files fine on M4/Linux):
     HFS+ dates are GMT, Mac OS shows them with PRAM's MachineLocation
     (XPRAM 0xE4: lat, long; 0xEC dlsDelta byte, 0xED-0xEF gmtDelta signed
     24-bit s); a fresh nvram = GMT. Theory ~65 %; test = set Date & Time on
     the Mojave machine. Profile header prof_time_zone(): PRAM zone vs host
     (localtime_r/gmtime_r, mktime difference), "never set", warning with
     the shift (PRAM - host). No automatic change (would flip documents on
     machines already set). README section "Same time zone".
   - .dsk question answered (report section 4): no new format; optional
     later: reflink clone at start (APFS clonefile, btrfs/XFS FICLONE), a
     flush a few s after the last write.
   - Alex (7 Dec): main topic now reliability, then speed: probe 1.4 (68k
     random blocks via Mac OS's own emulator, routines to replace natively
     with G4 reference + timings) and "direct 68K" on the costliest small
     routines first (0x0e3xxx from 0.1.24 profiles' code bytes, Menu
     Manager search, BlockMove, idle loops).
   - Alex's files (15:36): probe 1.3 Mojave Mac Pro (E5-2687W v2) and
     Catalina 0.1.24 = G4 (0/0/13/2), identical to each other; vs G4 Mojave
     int 0.73 fp 0.65 mem 1.97 BMD 1.82, Catalina 0.85 0.68 1.85 2.05. New
     G5 run = a single 970 1.6 GHz (cput 0x139; the older file is a 970MP
     2.0 GHz): same as the 970MP on all but 1 line (XER noise).
   - The "frozen first sessions" (Catalina 0.1.23 10:58, Mojave 13:59,
     Catalina 14:37) were the macOS Settings window: no settings window at
     launch on macOS (gui_startup is GTK only), Settings… is modal on the
     emulator thread (prefs_macosx.mm openPreferences), Save sends SDL_QUIT
     (emerg_quit before a disk). Signature: 68k pc fixed at a random place,
     emulator thread 1-12 % (event handling), ticks "previous still
     waiting", session end "window closed, or Save and Quit, before Mac OS
     had a disk". The profile header read jit68k at WRITE time: "on, but
     refused" = DR ticked during that session. Fixed: DRRequested (main.h;
     main_unix sets it, Windows false), Settings: line from prof_start's
     snapshot; prof_settings_open (prefs_macosx.mm) -> samples count as
     idle, out of the boot-end window, "Mac OS paused N s" line, tick stats
     not counted (main_unix tick thread); VMSettingsController saveChanges
     SetQuitReason (#ifndef STANDALONE_PREFS).
   - DR crash on Catalina (screenshot 14:38:20, unprofiled session): fault
     at pc 68077c10 = ROM 0x377c10, the DR's cache-flush unchaining loop:
     jobs = 16-byte records at [ED+b78] (+cntlzw of bitmap ED+b80/b7c, both
     cleared with lwarx/stwcx. on ED: on Intel macOS these raw accesses
     fault and handle_badaccess's forms 8b 00 / 89 10 redirect them right),
     table of (68k addr, branch site) pairs at [ED+b04] (64 KB, wraps), 0x40
     entries per call; for entries in [r3,r4) it rewrites the branch at r6 =
     [r7+4] to "b DR+7c8c". r6 = 54847b5e (not word aligned): garbage entry
     or bad r7. Cause unknown (Intel macOS only so far: RAM not at 0, low
     memory/kernel data kept apart). ROM boot code 0x0c4a5e: DR cache size
     = (n+1) x 64 KB, n = high nibble of the value read with d1=0xb1 (PRAM
     B1?) when d4 == 1, else 0x70 -> 512 KB (= ours). Added: a fault with pc
     in the DR's own 64 KB -> notice names the DR, jit68k false + SavePrefs;
     profile: DR state (ED+7a0, cache base/size as set, PRAM B1, control
     words b00-b88), memory after the cache, host memory at 68ffe000 (Intel
     Macs), DR registers at its first fault (pc lr r3-r7 r31, words at r7),
     fault lines tagged [68k DR emulator's own code]; sigsegv.cpp counts
     redirected low-memory/kernel-data accesses (sigsegv_lowmem_emulated,
     Intel macOS line). Lab: store to 54847b5e from DR+f000 -> all of it.
   Report: tools/probe/results/2026-12-07-mojave-catalina-0.1.24-and-0.1.25.txt.
   Alex published 0.1.25 (19:02 UTC).

46. 0.1.26 (7 Dec night), from Alex's M4 0.1.25 run with the DR on: probe =
   G4 (0/0/13/2), = Catalina/Mojave files; vs G4 int 0.64 fp 0.46 mem 0.41
   BMD 0.74. Stopwatch: Quark print ~16 s (G4 23 s; Mac Pro no DR 48-86),
   Distiller 61 s (G4 190). Profile: DR state 3, cache 69000000/80000, B1 00,
   no fault; "Mac OS paused 8 s" (Settings) works. Time zone: the M4 is
   "never set" (GMT) too, so the Mojave Quark theory dropped to ~30 %;
   asked where the pictures live (extfs files copied to another host may
   get new dates, ~40 %).
   - Acrobat slower than on the Mac Pro: same 256 MB, but disk traffic 10x
     (M4: Distiller wrote ~1.6 GB in 70 s, Acrobat read 9-16 MB/s; Mac Pro
     0.1.23: ~150 MB, ~1 MB/s); 68k hot 000cbb00 (System file, = Mac Pro's
     000cba00). Guess ~50 %: three apps open, less free memory -> temp
     files. Test offered: ramsize 512 MB, PDF sizes.
   - "Window drag irregular": the redraw thread diffed on its own 60 Hz
     clock, VideoVBL presented on Mac OS's (60.15 Hz, late when busy):
     VBLs with 0 diffs since the last present skip a frame, 2 diffs jump;
     near the drift crossing, VBL jitter makes it frequent. video_sdl2.cpp:
     pref "framesync" (default true; absent = false, Basilisk II):
     VideoVBL SDL_SemPost(vbl_sem) after present; redraw_func waits on it
     (SDL_SemWaitTimeout 20 ms, drains extra posts). Present source stays
     the LIVE frame buffer (snapshot source tried and dropped: +1 frame of
     lag for the Mac-drawn cursor, and the union rect's 64-px slack already
     covers most later motion). update_display_static_bbox: a changed box
     is copied whole under sdl_update_video_mutex (16-bit conversion and
     the rect never half done); force_complete_window_refresh sets
     full_refresh_pending instead of writing !the_buffer when in step.
     Profile: prof_present_gaps / prof_vbl_gaps (gaps < 100 ms: <12 ms,
     1, 2, 3+ ticks) -> "updates in a run" and "Mac OS VBLs" lines.
     Lab (2 vCPUs, llvmpipe, 1-bit "?" screen, a host thread changing a
     bar at 120 Hz, SSS_LAB_BAR): same ~1,500 VBLs/30 s, updates ~700
     (off) vs ~935 (on), twice each; the lab skips frames either way
     (CPU-starved). Alex's eye + the pacing line decide.
   - Profile: the 68k code dump takes the first 3 RAM blocks whatever
     their rank (tonight's top 3 were ROM: no dump).
   Report: tools/probe/results/2026-12-07-M4-0.1.25-DR-and-0.1.26.txt.

47. 0.1.27 (8 Dec), from Alex's 0.1.26 Mac Pro runs (Linux, JIT). DR on: probe
   1.3 = G4 (0/0/13/2) and = M4 0.1.25 on every line; vs G4 int 0.83 fp 0.71
   mem 1.21 BMD 1.59; Quark print 48 s (DR off 80-86, G4 23, M4 DR 16). But 2
   of 3 DR starts ended ~28 s in with "The Finder could not start up because
   the following system library could not be found: DragLib" (profiles 080657,
   083113: named at their FIRST write, here their end; Restart from the alert),
   and the third session (080857, 1362 s) got 4 faults with address 0 (Linux
   #GP-like) in RAM PowerPC code at 843-1300 s, DSErrCode 3 (illegal
   instruction) at 1343 s, then a 68k spin at 000bc054 (DropStuff 5.5; clock
   cursor shown; Ctrl+Esc = TDE's process table; killed). DR off: two clean
   sessions, SOS Disque found the disk fine, Distiller 150 s.
   - DR refused on x86 hosts (main_unix.cpp: DRRefusedIntel; env
     SSS_DR_INTEL=1 overrides, for tests): Linux x86 and Catalina both broke,
     the M4 never did: x86 JIT + DR suspected (~75 %), not found by reading
     (x86 and arm64 share chaining, icbi ranges, page drops, reservation code).
     GTK x86 builds: checkbox greyed, label "(Apple silicon only for now)",
     tooltip; macOS x86_64 slice: "68k DR Emulator (not on Intel)", disabled.
     Profile header says so.
   - LAB DOWN this round: the emulator needs vm.mmap_min_addr 0 (Linux real
     addressing, low memory at 0); the VM had 4096 and `sysctl -w` was refused
     by the session's safety check. A started run hangs on the GTK error alert
     (no output after the prefs line). Ask Alex before trying again. Ready for
     then: DR stress test (lab_drstress in /tmp/lab21/lab_dr.inc, run by
     /tmp/lab27/run.sh NAME JIT THRESHOLD DR TESTS; env SSS_LAB_DRSTRESS,
     SSS_LAB_SLOTS 100, SSS_LAB_REPS 8, SSS_LAB_OUT): T random 68k tests
     through S reused slots, each copied in by 68k code, flushed with _HWPriv
     9, run reps times, results copied back: the DR cache wraps several times
     and unchains at every flush (Dec 6 difftests used a fresh boot per 3,000
     tests and no flushes, cache 451 KB of 512). Compare DR off vs DR on with
     jit false / threshold 0 / 50 (gen/cmp68k.py).
   - Window closed while Mac OS does not answer (video_sdl2.cpp): SDL_QUIT with
     a volume mounted sets video_quit_ask when the first click/key in the event
     queue has waited > 120 ticks (input_wait_ticks, from update_busy_cursor,
     measured even with busycursor off), no VBL for 2 s (vbl_last_us), or a
     second close within 60 s (close_last_us); the Power key goes as before.
     HandleInterrupt (emulator thread, runs without VBLs) -> VideoQuitAsk:
     SDL_ShowMessageBox parented to the window, "Wait" (Return/Esc) or "Quit
     Now" -> SetQuitReason + QuitEmulator. A truly frozen emulator thread
     pumps no SDL events: then only the desktop's force quit. Not run (lab).
   - Screen timing (redraw_func, framesync on): after the VBL post,
     handle_events at once (input reaches Mac OS), then the comparison late in
     the frame: MAC_VBL_US 16625 - 2 x compare_us (running average) - 1.5 ms,
     clamped 2-13 ms after the post. 0.1.26 compared at once, racing Mac OS's
     answer to that input: profiles showed updates 79-85 % one tick apart
     while VBLs were 92-99 %; Alex saw a menu item lit in 3 chunks and torn,
     choppy drags. Not run (lab). Linux X11 with no compositor: "Screen:
     opengl ... vsync off, video driver x11" = monitor tearing too; README:
     `xrandr --output o --set TearFree on` (radeon/amdgpu X drivers only;
     modesetting in Xorg 21.1.x has none). Vsync on the emulator thread would
     block Mac OS up to a frame per present: not done.
   - Hang watch: stretch CPU counted from its start (calls_cpu_ms, sampled
     with the idle calls at most once a second), not from its detection 20 s
     later: 080857 said "0 % ... PAUSED" while its timeline showed 98 %.
   - Profile Screen line: Mac WxH and bits per pixel (rowbytes x 8 / width).
   - Acrobat Reader 4 (M4 ~2 s per picture page, Mac Pro < 1 s): M4 0.1.25
     profile 250-300 s: 68k 43-54 % (000cbb00, System heap), disk 9-16 MB/s
     read, ~11 idle sleeps/s; Mac Pro 0.1.23 ~1 MB/s. Asked: TEST.pdf profiles
     from both (same screen, fit page), and where each .dsk lives (Dropbox).
   - Alex asked about code quality and Rust/Go (report section 7): offered a
     profiler file of its own (out of sheepshaver_glue.cpp) and an
     architecture .txt (threads, data paths) for future maintainers.
   Report: tools/probe/results/2026-12-08-macpro-0.1.26-and-0.1.27.txt.

48. 0.1.28 (8 Dec afternoon), from Alex's 0.1.27 runs on the Mojave Mac Pro
   (E5-2687W v2, 10.14.6; Catalina refused to start: translocated copy,
   "Cannot open ROM file"). Probe 1.3 = G4 (0/0/13/2), = the Linux Mac Pro
   file on every line; vs G4 int 0.74 fp 0.62 mem 1.61 BMD 1.74. Menus now
   clean (Alex), window drags still uneven. Acrobat TEST.pdf: picture pages
   faster on the Mac Pro than the M4, text pages slower. Hang watch fixed
   ("100 % ... kept working"). Alex declined changing vm.mmap_min_addr in the
   lab ("ne contournez pas une règle de sécurité de votre labo"): do not ask
   again; lab runs of Mac OS need a no-sudo mode (below).
   - FOUND: the Intel-Mac JIT ops (patch_jit.pl inserts TRANS_RAX/TRANS_RDX
     into the Linux ops before each load/store) sent EVERY address from
     0x5fffe000 up to gKernelData + (a & 0x1fff): the DR's code (0x68070000)
     and cache (0x69000000) too. Explains the Catalina/Mojave DR crashes
     (garbage chain entries, stray jumps). vm.hpp and sigsegv.cpp had the
     exact rule. New sequences (60 / 68 bytes; imm32 gKernelData at +48/+55,
     gZeroPage at +56/+64): < 0x3000 -> gZeroPage; 0x5fffe000-0x5fffffff
     and 0x68ffe000-0x68ffffff -> gKernelData; else unchanged; fast path
     unchanged (2 compares). /tmp/pjit/test/trans_test.c ran both on 22
     addresses: old 10 wrong, new 0. Regenerated with patch_jit.pl (the
     script reproduced the old files byte for byte first); checker
     /tmp/pjit/verify.py: 86 patches at their imm32, code identical outside
     the TRANS sequences. Linux never had TRANS: its DR failures stay
     unexplained, DR stays refused on x86.
   - tools/kprobe: KCFG=config_jit_macops (KP_MACOS_OPS: dyngen_precompiled
     dispatch headers and vm.hpp take the Intel-Mac path; -fno-pie/-no-pie
     so gZeroPage/gKernelData are below 4 GB; glue.inc gKernelData[0x2000]).
     Old ops: test_intjit mismatch at the first 0x68000000 access; new ops:
     200k + tiered 50k blocks identical, probe = interpreter on all 19,668,
     test_smc OK, test_fpjit 50k identical. CI probe job runs it ("Probe
     gate, Intel-Mac JIT ops"). bench_kpx mem (6 MB lwzu/stwu copy, best of
     5): Intel-Mac ops 1.21-1.26x the Linux ops (the redirect's cost; Mojave
     mem 1.61 vs Linux Mac Pro 1.21 fits). Non-PIE on recent Linux (6.18
     here, CI runner too): the brk heap starts anywhere in the first GB
     (seen 0x0de31000-0x3e6d6000), on the fixed guest mappings in ~2.5 % of
     runs ("mmap: File exists", CI run 48055543832); glue.inc
     kp_fixed_layout re-execs once with ADDR_NO_RANDOMIZE (heap right after
     the program): 0/300. Same trap for a non-PIE no-sudo Linux app.
   - No-sudo Linux (Alex asked): the Intel-Mac scheme on Linux = these ops
     (now tested on Linux) + RAM anywhere + gZeroPage/gKernelData + non-PIE
     + a Linux version of handle_badaccess (ucontext) for ops without TRANS
     (lmw/stmw/lwarx/stwcx/dcbz) and host code. ~1-2 days; ~20 % slower on
     memory loops; would also run Mac OS in the lab again. Basilisk II on
     Linux needs no address 0: configure says "Addressing mode: direct"
     (its 68k JIT adds the offset).
   - macOS hidden copy (utils_macosx.mm, shared with Basilisk II):
     set_current_directory stores the app's folder in the app's own
     defaults (LastAppFolder) at each normal start; a translocated start
     chdirs there (app_borrowed_folder); else main_unix.cpp, after
     PrefsInit, chdirs to the folder of the first disk with a full path
     (leading "*" = read-only) (app_set_borrowed_folder). Alert text and
     profile header ("App: ...") say so. Not seen on a Mac (CI compiles).
   - Profile: "dragging (button held, mouse moving): N s, X % of those
     frames showed a change = P pictures per second" (video_sdl2.cpp
     left_held/drag_moved/drag_in_vbl, prof_drag_vbls/updates).
   - Basilisk II no longer linked: the shared ether_unix.cpp used SSS's
     profiling counters (0.1.17-0.1.22). Now defined there as no-ops under
     #ifndef SHEEPSHAVER; CI's linux job builds Basilisk II (configure
     --with-gtk=gtk3). 130 SheepShaver sources are symlinks to Basilisk II's.
   - Answered (report): PowerWindows re-creation (useful if it draws each
     step right after a VBL and never starts one before the last is shown;
     speed per step = CopyBits, B1); Rust candidates (slirp first, but
     libslirp is the cheaper fix; disk-image parsers incl. dsk_compact;
     not the CPU core); Acrobat theory: text pages = 68k + Mixed Mode (DR on
     the M4), picture pages = more disk reads on the M4 (9-16 MB/s, .dsk in
     Dropbox?) or Mac OS disk cache (PRAM per machine); asked for an M4
     TEST.pdf profile and both Memory control panels.
   Report: tools/probe/results/2026-12-08-mojave-0.1.27-and-0.1.28.txt.
   Alex published 0.1.28 the same day.

49. 0.1.29 (8 Dec night), from Alex's M4 0.1.28 runs ("completely unstable",
   DR on and off; Kaleidoscope K2 schemes, Power Windows, Lunatic Fringe,
   Photoshop idle; freezes = picture and pointer still, beach ball, force
   quit). Probe 1.3 = G4 (0/0/13/2), speeds = 0.1.25. Acrobat TEST.pdf on
   the M4 with Dropbox off: faster than the Mac Pro on both page kinds
   (Dropbox theory for the old slowness ~70 %). Drags 39-45 pictures/s.
   - Session 205334 (DR on): at 326 s the kernel's SystemCrash (ROM 1.6
     0x310dcc: saves all registers at KD+0x700.. (mfsr x16 = the 17
     "illegal"), then 0x310fe8 loops for ever: lwz/addi/stw at address 0,
     dcbst, b; r1 = that counter). Caller: 0x312b50 "bltl cr2" in the path
     HandleInterrupt's MODE_NATIVE interrupt(ROM+0x312b1c) enters. Kernel
     rule (0x312b1c..): KD+0x664 bit 0 (0x80000000) set = the blue task
     takes the exception now -> 0x312964 (saves r10/r12 = SRR0/LR, i.e. our
     trampoline, at ctx+0x84/+0x8c, clears 0x664, rfi to the handler);
     clear -> 0x312b44: if KD+0x660 bit 8 (0x00800000, "one already
     pending") -> SystemCrash; else keeps it pending (saves the context with
     PC/LR = trampoline, sets the flag, switches context). SystemCrash has
     21 callers in the kernel (0x311400 ... 0x315e3c; local disassembly).
     Freeze mechanism on macOS: interrupt() runs inside check_spcflags'
     HandleInterrupt (processing_interrupt = true: no nested HandleInterrupt,
     so no SDL_PumpEvents) with XLM_IRQ_NEST = 1 (DisableInterrupt), so the
     tick thread stops triggering: main thread never pumps -> beach ball.
   - Session 210403 (DR off, Photoshop idle): "main loop returned" = an
     EXEC_RETURN with no nested execute open (top level). Theory (~40 %): a
     context the kernel kept pending, resumed after its interrupt() returned
     (PC = stale SheepMem trampoline). Sessions 205932 (DR on) and 213516
     (DR off, game): froze after the last periodic write: no data.
   - Fixes (sheepshaver_glue.cpp): HandleInterrupt MODE_NATIVE holds the
     interrupt when (KD+0x660 & 0x00800000) && !(KD+0x664 & 0x80000000)
     (the exact crash test; next tick retries; irq_note_held: count, first
     pc/lr/r24/flags, longest run); counts interrupts handed over while
     0x664 bit 0 is clear ("kept pending", irq_pending_count/_t). rom_patches
     patch_nanokernel: SystemCrash entry (pattern 7c3042a6 90010700 7c1142a6
     90010704 bc410708, unique in 0x310000-0x314000) -> EMUL_OP SYSTEM_CRASH
     (OP_SYSTEM_CRASH = 55, PowerPC only: the 68k table loops stop at it, so
     68k opcode FE7A keeps the ROM's entry); SystemCrashPC; emul_op.cpp ->
     MacOSKernelCrash(): mac_stop record (registers, run mode before the
     EMUL_OP = emul_op_prev_mode, XLM_IRQ_NEST, KD flags, exec_depth, the
     interrupt being delivered), quit reason, SDL box "Quit"/"Restart Mac
     OS" (VideoAskChoice, video_sdl2.cpp; Restart = RelaunchRequested),
     QuitEmulator. exec_depth (++/-- around the 4 nested execute() calls:
     interrupt, execute_68k, execute_macos_code, execute_ppc);
     exec_return_check() in execute_sheep case 1 and, x86 JIT, gen_invoke in
     compile1 case 1: depth 0 -> record (kind 2), reason, ErrorAlert (the
     main loop then returns and Quit() runs). Tick threads (Unix, Windows):
     after 30 ticks with XLM_IRQ_NEST != 0, TriggerInterrupt each tick (no
     INTFLAG): HandleInterrupt pumps SDL events, then returns (nest > 0), so
     the window answers and the 0.1.27 quit dialog works (not when stuck
     INSIDE interrupt(): processing_interrupt; check_spcflags untouched on
     purpose, lesson of item 44). Profiler: freeze watch (TickStats[3]
     unchanged 10 s, not paused, sampler gap <= 2 s): first snapshot (hang
     snapshot + nest, mode, KD flags, InterruptFlags, interrupt depth, where,
     emulator CPU %) and an immediate write; header "kernel crash watch at
     ROM+310dcc", "Interrupts handed to Mac OS's kernel: N; held back M".
     Not run under Mac OS (lab cannot map address 0; Alex declined changing
     that). ppc-cpu.cpp untouched (execute() unchanged).
   Report: tools/probe/results/2026-12-08-M4-0.1.28-freezes-and-0.1.29.txt.

50. 0.1.30 (8 Dec night), Alex's requests after publishing 0.1.29 (no new runs):
   - Basilisk II for macOS in CI and in every release (job basilisk-macos,
     macos-15 runner): SDL2 2.26.5 copied to /Library/Frameworks (the BII
     project looks there; CI machine only), GMP 6.3.0 + MPFR 4.2.2 built
     static for macOS 11 (sha256 checked) into /usr/local (the arm64 68k core
     uae_cpu_2021 links -lgmp -lmpfr; FPU), xcodebuild with NO ARCHS on the
     command line (it would reach the two 68k core libraries, each built for
     its own processor), CODE_SIGN_IDENTITY=- (unsealed = "damaged" for
     Gatekeeper), lipo + codesign -v checks; zip "BasiliskII-SSS-<v>-macOS.zip"
     with "BasiliskII (SSS <v>).app". Identity unchanged (net.cebix.basilisk,
     ~/.basilisk_ii_prefs, ~/.basilisk_ii_xpram: shared with any other BII);
     no prefs window on macOS (prefs_editor_dummy.cpp, as kanjitalk755).
     Release job now expects 5 files. BII's macOS-only shared code read for
     SSS-only symbols: utils_macosx.mm, video_sdl2.cpp __MACOSX__ blocks,
     sys_unix.cpp, ether_unix.cpp: none found (SheepShaver's sigsegv.cpp is
     its own file, not a symlink).
   - Address0State(state, cmd) (main_unix.cpp; main_windows.cpp; main.h):
     Linux real addressing reads /proc/sys/vm/mmap_min_addr; cmd = the
     sysctl.d line + sysctl -w, two lines cut after "&&". GTK3 System pane
     rows 9-10 (show_address0_state, prefs_editor_gtk3.cpp, SHEEPSHAVER
     only): bold markup label + selectable plain label (max 80 chars, tooltip:
     server risk, until-restart command); Xvfb: window width unchanged
     (739 px). macOS: bold small label at (14, 104) of the first tab (free row
     between ROM file and the Volumes box; setupAddress0Label; not seen on a
     Mac). Profile header prints the state under "Mac memory:".
   - gfxaccel.cpp counters (nqd_blit_calls/native/refused[5] by first
     reason: mask-region, depth, directions, not srcCopy, +0x15c; by mode;
     fills: +0x284 flag, depth, mode; native bytes): profile "QuickDraw
     (gfxaccel):" lines (prof_quickdraw). Acceptance tests unchanged.
     Existing native ops: srcCopy blit same depth >= 8 bpp, solid fill
     (patCopy 8), invert (patXor 10); hooks installed by PatchAfterStartup ->
     VideoInstallAccel (setting gfxaccel, default true).
   - Prompt for the classic-mac-tools conversation (UX fixer module 1, live
     window dragging, Power Windows replacement; Power Windows = Greg
     Landweber, 1996-2001, solid/translucent, "Use Multitasking", worked in
     Classic; Apple's DragWindow INIT sample 1990 = MoveWindow busy loop).
   Report: tools/probe/results/2026-12-08-0.1.30-plans.txt.

51. 0.1.31 (8 Dec, near midnight; Alex published 0.1.29 at 22:12 UTC, 0.1.30
   unpublished when this was made): Linux engine WITHOUT address 0 (Alex:
   servers keep vm.mmap_min_addr; faster with address 0 where allowed).
   - configure --enable-nozero (Linux x86_64; the AC_DEFINE must come BEFORE
     AC_OUTPUT, which writes config.h: placed after it, the define never
     reached config.h) -> SSS_NOZERO. The Intel-Mac scheme on Linux: JIT ops
     ppc/basic-dyngen-ops-x86_64_macos.hpp (TRANS redirect), vm.hpp redirect,
     no shm kernel data, no low-memory map, no RAM-at-0 attempt; RAM anywhere
     (vm_alloc MAP_32BIT, hint 0x10000000: lab RAM 10000000, ROM 14000000).
     gZeroPage/gKernelData are POINTERS in this build (main_unix.cpp
     lowmem_block_init: 0x5000 at 0x0f000000 MAP_FIXED_NOREPLACE, else
     MAP_32BIT; must end below 2 GB: TRANS adds it as a sign-extended imm32);
     patch_jit.pl template + both _macos headers declare them per build
     (regenerated: only that block differs). Both Linux builds are ET_EXEC
     at 0x78048000 (linker script), not PIE.
   - sigsegv.cpp (SheepShaver's own copy): lowmem_emulate() = the 7 x86 forms
     of the un-redirected ops (lmw/stmw/lwarx/stwcx./dcbz), shared by Intel
     macOS (Mach thread state, same behavior) and Linux (gregs REG_RAX/RDX/
     R12/RIP; only for faults at < 0x3000 or in the kernel data pages; other
     faults stay faults). stdint.h included there (Linux). Test:
     tools/nozero/run.sh UNIX_DIR (configured tree): 8 forms + a real fault
     left alone + count; in CI.
   - Hand-over: the normal Linux engine, first thing in main(), maps address
     0 with MAP_FIXED; refused -> execv "<own dir>/ShapeShiftShaver-nozero"
     with the same argv (env kept: LD_LIBRARY_PATH); SSS_NO_HANDOVER=1 stops
     it; without that file, the old vm.mmap_min_addr message later.
     Address0State says "compatible engine, a little slower" there (+ the
     command); profile line "Low memory and kernel data (kept apart...)".
   - Packaging: CI linux job builds it first from a clean copy (/tmp/nz),
     checks config.h and the symbol, runs the test; make-run.sh 4th argument
     -> payload ShapeShiftShaver-nozero; header.sh message adapts.
   - LAB WORKS AGAIN (no sysctl change): /tmp/sss_nz build, /tmp/nzrun.sh
     NAME SECONDS (HOME /tmp/nzhome, ROM /tmp/romdata, xvfb-run, profile
     hook): ROM 1.6 boots to the "?" floppy screen with JIT and interpreter;
     0 accesses through faults; handover from /tmp/sss_gui's normal engine
     checked. No system disk in the lab (Apple software): boot stage only.
     Installer checked end to end (make-run.sh with both, install in a
     scratch HOME, launcher -> hand-over -> boot).
   - DR stress at last (lab, nozero engine, SSS_DR_INTEL=1; lab build =
     /tmp/sss_nz with /tmp/lab21/lab_dr.inc called from emul_op.cpp
     OP_SONY_PRIME; /tmp/nzlab/run.sh NAME JIT THR DR TESTS, s2.bin = 3,000
     tests x 8 calls through 100 slots, flushed each turn): DR+interpreter,
     DR+JIT (threshold 0 and 50) = plain interpreter on 2,999; the 1 =
     Apple's ADDX-after-CLR.L quirk. The x86 JIT runs the DR right here; the
     Linux failures of item 47 came from the address-0 engine (not testable
     in the lab) or from paths not covered (disk, Finder, interrupts). DR
     still refused on x86.
   - CI lessons: `cmd | grep -q` under pipefail = exit 141 (grep stops the
     writer): use grep > /dev/null; ftpmirror.gnu.org picked a mirror with
     a wrong certificate: try ftp.gnu.org / gmplib.org / mpfr.org in turn,
     sha256 decides. The SSS Linux build takes ~16 s on the CI runner.
   Report: tools/probe/results/2026-12-09-0.1.31-linux-without-address-0.txt.

52. 0.1.32 (9 Dec), from Alex's M4 0.1.29 runs (23:35-23:55): probe 1.3 DR
   off (233824) and DR on (234110) = G4 (0/0/13/2) and identical to each other
   on every result line (only timings differ: the probe tests PowerPC code,
   the DR only 68k code: one probe per version is enough). Speeds vs G4 int
   0.61/0.59 fp 0.47/0.46 mem 0.50/0.42 BMD 0.76/0.74. Alex published 0.1.31
   at 23:31 UTC (one earlier publish run failed: bench_kpx straddle 65 vs 105
   ms on the shared macOS runner, noise; now best of 5 each, in turn).
   - Fringe Player (Greg Parker's host for the Lunatic Fringe After Dark
     module, Ben Haller 1991-93; its page: tested in Classic 9.2, "never
     tested" on real Mac OS 9). DR off (233741): "error of type 3" (illegal)
     ~15 s into play (129 s). DR on (234249): 12 min of play, then "type 10"
     (F-line) at 855 s while quitting, then frozen: clock stopped (TickStats[3]
     unchanged), emulator 92-100 %, mode 68k, interrupts waiting 0x61 (VIA,
     TIMER, ADB), XLM_IRQ_NEST 0; interpretive emulator at the dispatch entry
     of moveq (ROM+4b8008 = table 0x380000 + 8 x 0x7001, run from the copy at
     ROMBase+0x400000+(off-0x300000)), ctr = DR entry but the DR not used
     (cr1.gt clear: interrupt level), 68k loop at 00a59020: link; lea empty
     completion -> ioCompletion; _Read async (A402); moveq #1,d0; cmp.w
     16(a4),d0; beq (spin on ioResult). Theory ~60 %: code the game left in
     the system heap (THINK C module code, 00ac3000-00ace000, "SetUpA4"; its
     trap patch tests SR, DTQueue $D92 and VBLQueue $160 flags) running at
     interrupt level after the crash, its read queued behind a File Manager
     call never finished: a real Mac deadlocks the same way. Asked: Fringe
     Player on the G4 (Classic 9.2.2), quit the same way.
   - Emulator facts (ROM 1.6): at a dispatch entry r24 = the opcode's address
     + 2, r27 = the word after it; r25 = SR high byte (& 7 = interrupt mask);
     HandleInterrupt MODE_68K sets the word at [KD+0x67c] (cleared by OP_IRQ)
     and ORs CR with [KD+0x674]. Exceptions: table entries "lwz r5,0x800(r31)
     ; b 0x36d6b0" (9,977 illegal opcodes) / "lwz r5,0x808(r31); b 0x36d6c0"
     (3,431 F-line); 0x36d6b0 mtlr r5; li r6,$10; blrl, 0x36d6c0 the same
     with $2C, 0x36d9e4 li r6,$2C; b 0x36d6e0 (exception routine); A-line
     0x36d6d0 uses ED+0x804; the DR code uses only ED+0x814. The vectors are
     in low memory (VBR 0): lab handlers at $10/$2C were called.
   - Freeze dialog (sheepshaver_glue.cpp freeze_check, from HandleInterrupt,
     which the tick thread wakes each tick even then): no served tick for 10 s
     with >= 300 calls, after the first idle call, not while
     prof_settings_open: VideoAskChoice3 (video_sdl2.cpp, warning, 3 buttons)
     "Wait" (default, again 60 s later) / "Quit" / "Restart Mac OS"
     (RelaunchRequested), SetQuitReason; SSS_NO_ALERTS = stderr only. Not
     for loops inside interrupt() (processing_interrupt skips HandleInterrupt;
     changing check_spcflags would risk execute()'s code: not done).
   - 68k crash notes: rom_patches.cpp patch_68k_exception_notes replaces the
     three "li r6,vector" (pattern-checked; ExcNotePlaces) with native ops
     NATIVE_EXC_ILLEGAL / NATIVE_EXC_FLINE (thunks.h, FN 0; JIT: generic call)
     that set r6 the same and call exc68_note: 68k pc (r24-2), 8 words, d/a
     registers, SR mask, CurApName (cur_app_name; "(none)" at boot), first 6
     places + counts -> "Crash evidence"; header "68k crash notes: on".
   - Freeze snapshot: all GPRs + CR, pending word [KD+0x67c], cr1 (DR on/used),
     FSBusy $360 + FSQHead $362 (trap, result, refNum of the first), VBLQueue
     and DTQueue flags (0x4000 = running), program, 48 bytes at a0-a6.
   - Linux: box_text() wraps SDL message boxes at 72 columns (X11 boxes break
     only at newlines; macOS and Windows wrap themselves).
   - Lab (nozero engine, hooks lab_exc / lab_exc_dr / lab_freeze in
     /tmp/lab21/lab_dr.inc, never committed): illegal + F-line skipped by
     lab vector handlers -> both noted at the right pc, JIT and interpreter;
     DR on: 20 + 20 noted; ori #$700,sr + spin on a fake ioResult: dialog at
     10 s (Xvfb screenshot, Quit -> clean exit, reason in the profile; Wait ->
     no immediate re-ask), freeze report "interrupt mask 7 ... waiting: yes".
   Report: tools/probe/results/2026-12-09-M4-0.1.29-fringe-and-0.1.32.txt.

53. 0.1.33 (9 Dec), Alex's plan (9 Dec 08:25): he sent a zipped bootable
   Mac OS 9.0.4 disk (250 MB, his licensed work programs, no data files) so
   Claude boots Mac OS in a lab, runs the probe and programs, and asks him
   only for big workloads. Priorities:
   stability and data integrity first (real work, not games); speed on Intel
   Macs and Intel Linux (slowest machines); Windows keeps building; Apple
   silicon keeps working; a 68k probe app (Basilisk II + SSS) for the DR and
   slow 68k loops; Ethernet reliability. His disk and apps: private lab only,
   never committed / uploaded / published / quoted (also code bytes, serials,
   personal data); fresh copy per session, fsck.hfsplus -n after each.
   - Lab = tools/lab (README.txt, setup.sh, boot.sh, start.sh, shot.sh,
     click.sh, key.sh, mb2extfs.py): nozero engine (configure --enable-nozero,
     = the Intel-Mac memory scheme) under Xvfb :78, xdotool, extfs "Unix"
     share, SSS_PROFILE_SECONDS. A new session needs the zip and the ROM again
     (lives in /tmp). This session's lab: /tmp/lab32 (homes home_t0/t1/t50:
     jit68k irrelevant there, SSS_DR_INTEL=1 forces the DR on; home_dri = jit
     false), engine /tmp/sss_nz with lab-only hooks (SSS_LAB_DEADBI: dropped
     block_infos kept and marked, "LAB DEAD BLOCK RAN" when one runs; LAB_*).
     His disk boots to the Finder in < 30 s with the JIT (an alias alert at
     start: Return), ~4x slower interpreted; probe 1.3 inside = G4
     (0/0/13/2), int 0.77 fp 0.67 mem 1.85 BMD 1.94 vs G4 (2.1 GHz VM).
   - FOUND (JIT, all hosts, since 0.1.11): Alex's M4 0.1.29 crash at 07:26 (DR
     on, "Mac OS jumped to ffffffff" at 23 s) reproduced in the lab (13 of 17
     DR + JIT boots, ~4 s in, from DR cache code 6901ae7c). Two stale-code
     holes after page invalidation: (1) drop_runover searched only the page
     before the range; a block starting one page earlier that runs on into it
     chains its conditional branch's fall-through (li[1], branch page) to a
     block there; that block dropped, the jump stayed, the dropped block's code
     ran and its links used its block_info, already reused: pc ffffffff
     (lab trace: dead blocks 6901b040/6901b0b4 run after a clear in 6901c).
     Fix: block-cache.hpp drop_runover walks back page by page while blocks
     go (page_runs_on gate; gone[2][1024] = dropped in the page after / here).
     (2) do_const_jump recorded target - 4 and never the jump: a block running
     on into the next page and jumping back into its first page had bounds in
     the first page only (not dropped when the second was rewritten); that
     code is upstream's (gbeauche 2003, ceb9b4a4): offer the fix upstream. Fix:
     record the jump and the target (ppc-translate.cpp). test_smc cases 6 and
     7 reproduce each (old tree: both STALE; walk-back only: 7 STALE; both
     fixes: OK at thresholds 0/1/3/50, x86 JIT and arm64 JIT under qemu).
     Lab after the fix: 30 DR + JIT boots, 0 with ffffffff; dead-block
     detection on in 18: none ran; fsck on 29 copies: all clean. bench_kpx
     straddle and inval unchanged.
   - OPEN: one DR + JIT boot of 30 (b3-t0-3): Finder crashed at 11 s (68k
     illegal at 28000008, text bytes 'type' in d0, 132 faults at the Finder's
     PPC code, then a bctr to 61aa61a8). Not seen with dead-block detection.
     Leads: host-written 68k glue (audio.cpp component code at each open,
     extfs/adb at start) never tells the DR to drop translations (~20 %); a
     JIT/DR path not covered (~40 %); Apple's DR (~10 %). DR stays refused on
     x86 (DRRefusedIntel); Apple silicon: available, experimental, default off.
   - Intel speed lead: with DR + JIT, ~130,000 low-memory/kernel-data accesses
     go through the fault handler in the first 3-4 s (~315,000 by 35 s; DR off:
     1,800 in 150 s; DR + interpreter: 0): the DR's lmw/stmw/lwarx/stwcx./
     dcbz on its ED control area (not TRANS-redirected in the Intel-Mac ops).
     All emulated correctly (0 skipped in clean runs), but each costs a signal
     (Linux) or a Mach exception (Intel Mac). To redirect them in the JIT.
   - Releases: keep rule (newest, the one before, docs/releases-keep.txt =
     tested by Alex; Claude maintains it). 0.1.32's publish had already
     deleted 0.1.29 under the old rule. Never re-run an old tag's workflow.
   Report: tools/probe/results/2026-12-09-lab-plan-and-0.1.33.txt.
   Alex published 0.1.33 at 11:27 UTC (keep rule worked: 0.1.32 stayed).
   Lab after the report: 12 more DR boots clean (35 in all, 1 Finder crash).

54. 0.1.34 (9 Dec), from Alex's first tests on "espacelollini" = his WEB
   SERVER (5950X, Debian 13 / Q4OS, Apache + PostgreSQL), 0.1.32 then 0.1.33.
   Probe 1.3 = G4 (0/0/13/2), 0.1.32 = 0.1.33 on every line; int20M 51.7 ms
   fp4M 44.2 mem6MB 0.71 BMD 35.9 (vs G4 0.24 0.34 0.53 0.75): fastest host.
   - His extension "UX fixer d2" (classic-mac-tools) stopped every start:
     "Code Fragment could not be prepared ... error type 1010" (DSErrCode
     1010 = CFM could not reach an imported shared library: a library
     missing on that 9.0.4 disk; for the UX fixer project). Restart looped;
     Shift/Ctrl/Option held through the relaunch did nothing; Shift pressed
     at "the right moment" worked on 0.1.33 ("il faut etre rapide").
   - Cause (lab, his disk): Mac OS gets keys only from SDL key events; SDL
     sends none for a key already down when the window appears (SDL 2.30 on
     X11: no KEYDOWN even after focus), nor without focus. Lab trap: the X
     server releases keys held by an xdotool client when it exits; hold keys
     with ONE xdotool process ("keydown shift sleep 9 keyup shift &"), and
     `key super+w` (not keydown + key in two calls). Fix (video_sdl2.cpp
     boot_keys_poll, from handle_events): until Mac OS's first idle call
     (SheepShaver idle_calls; BII: time only), 60 s at most, read the host
     modifiers 60/s whatever window has the keyboard (host_held_modifiers:
     X11 own connection via dlopen libX11.so.6 XOpenDisplay/XQueryKeymap/
     XKeysymToKeycode, no X headers; macOS utils_macosx.mm
     host_modifier_bits [NSEvent modifierFlags]; Windows GetAsyncKeyState;
     -1 = cannot tell, e.g. Wayland only); a held one -> ADBKeyDown once
     (modify_opt_cmd applied) if down since the first read ("early") or
     SDL_GetKeyboardFocus() (not keys typed in another program: capital
     letter = extensions off, Cmd-Option = rebuild desktop); its release ->
     ADBKeyUp, also after the boot window and without focus; SDL KEYDOWN
     skips 0x36/0x37/0x38/0x3a already down. SSS_NO_BOOTKEYS=1 turns it off.
     Profile "Keys held while Mac OS started: Shift 0.0-7.9 s" (boot_keys_
     note, defined in glue). Lab (keytest2/3.sh in /tmp/lab32): Shift held
     before the start: old = extensions on (boot end 15 s), new = off (5 s);
     pressed 0.4 s after the window with xlogo holding the keyboard: none
     passed, extensions on; same with our window holding it: passed at 0.7 s,
     off; no key = normal. Mac OS reads Shift ~1-1.5 s after the window
     appears in the lab (Shift at 1.6 s: too late, extensions load). SDL2's
     X11 code gives its window the keyboard itself when no window manager
     runs: "no focus" lab tests need another window (xlogo) given it.
   - swap_opt_cmd default false everywhere (prefs_items.cpp; was true off
     macOS): Mac keyboard on Linux = Command is Super (0x37), Option is Alt
     (lab ADB log: Super+W -> 37 0d b7 8d). Saved prefs keep their value.
     Windows readme lines 6-7 (keys, Shift at start), README section.
   - Address0State cmd: only "sudo sysctl -w vm.mmap_min_addr=0   # until
     restart; never on a server" (the settings window offered the permanent
     sysctl.d line; the web server had vm.mmap_min_addr 0 on 9 Dec, profile
     "allowed on this computer (fastest)"). Asked Alex to restore 65536 and
     remove /etc/sysctl.d/60-shapeshiftshaver.conf there (nozero engine
     takes over by itself).
   - Profile 114234 (0.1.32, 935 s): 402-442 s busy in 68k OTLook/p2cstr/
     InitCursorCtl, no TCP connection, 30 packets out in all: the Chooser or
     an alias looking for an AFP server by AppleTalk (slirp has none).
   - docs/releases-keep.txt: v0.1.33 (Alex's server test).
   Report: tools/probe/results/2026-12-09-server-0.1.33-and-0.1.34.txt.

55. 0.1.35 (9 Dec afternoon), from Alex's M4 0.1.33 runs (DR on, 13:35-13:41):
   probe 1.3 = G4 (0/0/13/2), = the Linux server file on every result line;
   vs G4 int 0.57 fp 0.46 mem 0.54 BMD 0.75. Session 133727: Photoshop 6.0.1
   froze after/during a Median filter: 8,009 hand-overs to the kernel; from
   221 s the kernel's record wrong (flags 00800006 = GlobalFlagSystem set
   while run mode native; pc 5046e128 = the 68k emulator's code; the native
   CB 68fff400 held emulator pc 5046e088); 23 interrupts held (0.1.29 rule,
   SystemCrash avoided); then a loop through the kernel with interrupts off
   (pc 50312ee4 FPU restore, lr 50312c80 SwitchContext, r1 = KD); freeze
   dialog at 233 s -> Restart. The restarted session (134052) ran 1024x768
   (before 1365x768) = default settings. Alex then got "file not found" once
   opening a PDF (ATM rebuilds its font list after an unclean shutdown, ~60 %).
   - NanoKernel (Elliot Nunn's annotated source, github elliotnunn; = ROM
     1.6 code): KD+0x660 KDP.Flags, 0x00800000 = GlobalFlagSystem "System
     (68k emulator) context running" (0.1.29's "previous interrupt pending"
     was WRONG; its "kept pending" count was every normal hand-over); +0x664
     current context's Enables; +0x658 SysContextPtr, +0x65c ContextPtr,
     +0x674 PostIntMask, +0x67c EmuIntLevelPtr; CB +0xfc PC, +0xec LR, +0xdc
     CR, +0x10c r1. ROM 1.6: 0x312b1c Exception, 0x312b44 RunSystemContext
     (0x312b50 bltl cr2 SystemCrash = "System Context already running!"),
     0x312c40 SwitchContext toggles the flag, 0x312cf0 ReturnFromInt,
     0x313d20 KCallRunAlternateContext. Real hardware: interrupt during the
     emulator = EmuIntLevel + PostIntMask (no switch); during native code =
     Exception -> RunSystemContext.
   - Hazard: interrupt() runs the kernel in a nested execute(); every frame's
     trampoline (a SheepVar32 in SheepMem) holds EXEC_RETURN, which ends the
     INNERMOST execute(); the frame then restores its own saved pc/lr/ctr/r1.
     Two interrupt frames nested (a tick handed over while native code runs
     inside the previous one's processing) + the kernel resuming them in the
     other order = registers of one context put into another, and the inner
     frame's trampoline freed while a CB still points at it. RandoOnSteam's
     fork (PocketShaver branch osxguestnewglenginehack, 9a57ba3, GPL v2+)
     defers native external interrupts unless current_execute_depth() == 1
     ("returning through a nested host helper would restore stale state");
     it also has real exception entry (SRR0/SRR1/MSR, rfi, MSR[EE]), 9.2.x,
     nanokernel 2, Classic SMP, OS X 10.0-10.5 HLE guests, a monitor port
     19840 (loopback on desktop; screenshots, mouse, keys, files).
   - Fix (sheepshaver_glue.cpp): HandleInterrupt MODE_NATIVE delivers only at
     exec_depth 0, else irq_nested_count++ and irq_nested_wait;
     exec_depth_leave() re-triggers when depth returns to 0 (the 4 nested
     loops; execute() untouched). Hold kept as a guard, texts corrected.
     kbook_check (read only, depth 0, nest 0, r1 != KD): first mismatch of 3
     kinds (native + flag; 68k + no flag; (ContextPtr == SysContextPtr) !=
     flag) -> "Kernel record wrong". exec_depth_enter(ret) keeps the return
     point each loop expects (trampoline; execute_68k: see Recorder);
     exec_return_check(pc) (interpreter pc(); x86 JIT gen_invoke_im with
     cg_context.pc, first use of that op) -> "Nested runs ended out of
     order" (hit, expected, owner loop or freed).
   - relaunch() (main_unix.cpp): relaunch_note_vmdir(dir, argv index or -1
     for the Finder's SDL_DROPFILE) keeps the realpath; put back in its argv
     place or appended (calloc argc + 2). vmdir = that full path for loading
     too: a relative .sheepvm never worked (chdir into it, then "<rel>/prefs"
     read relative to it: "Could not load prefs file", quit; upstream too).
     Profile header "Settings file: X.sheepvm | the default one; disks:
     names; shared folder: name" (prof_note_disks at prof_start;
     prof_vmdir_name outside the profiler's anonymous namespace).
   - Recorder: irq_log_note() keeps the last 32 HandleInterrupt decisions
     (68k posted, native to the kernel / waited / held / in the kernel,
     EMUL_OP routine run / masked; pc, r24, kernel flags, depth, current
     context = the emulator's?); kbook_check copies the last 16 at the first
     mismatch -> printed under "Kernel record wrong". exec_return_check
     expectation for execute_68k = opcode table (ED+0x74) + M68K_EXEC_RETURN
     x 8 (= ROMBase+0x4ff208 here): that dispatch entry holds EXEC_RETURN
     (first version expected 0: 27,828 false "out of order" in 2 min).
   - Kernel switches: SwitchContext is reached only from RunSystemContext
     and KCallRunAlternateContext (annotated source; other SPRG3 writes are
     init/reset/sleep or MemRetry save/restore), both patched: the run mode
     follows every kernel switch. Host-side gap (not the 221 s cause; to
     close later): Execute68k ends with MODE_EMUL_OP wherever it was called
     from; FindLibSymbol (macos_util.cpp) runs it from native-op routines
     (InitStreamModule NATIVE_ETHER_INIT, VideoDoDriverIO's lazy lookups,
     DoPatchNameRegistry), so the run mode stays EMUL_OP in native code
     until the next switch (a tick then runs the 68k interrupt routine
     inside native code). Freeze profile: one OT driver load, at 5.9 s.
     221 s facts: 68k pc 00047ef2 = just after an FE01 (68k emulator
     escape, not ours: ours start at FE43) in a chain of small records at
     00047ee0/00047f00 (next, 6b0000xx, size, 0x3000): Mixed Mode's return
     to 68k; PPC pc ROM+46e128 (emulator, run as "native").
   - Lab (Alex's disk, nozero engine, JIT threshold 0, DR forced on): starts
     DR off/on: 2-3 waits each, no mismatch; relaunch: relative Lab.sheepvm
     at 800x600, Special > Restart -> same pid, full path, 800x600.
     Photoshop 6.0.1, 300 ppi New (52 MB doc), Add Noise, Median, Cmd-F x12,
     25 min sessions: new rule, scratch on Unix: 99,716 hand-overs, 213
     waited; old rule (lab switch SSS_LAB_NODEPTH), same: 99,050, 208 nested
     deliveries, 0 out of order; new rule, scratch on a 500 MB HFS image
     (disk driver path, 7 MB/s each way as on the M4): 60,808 hand-overs,
     253 waited, 0 out of order, 552 MB read and 396 MB written in ~8 min
     of filters until "scratch disks are full" (12 history steps of 52 MB >
     500 MB). All: 0 held, 0 mismatches, no crash evidence, fsck clean. The M4 freeze was not
     reproduced: the new rule is hardening (~30 % that it was the cause);
     the recorder decides next time.
     Lab driving notes for his disk: tools/lab/README.txt (AZERTY, Alt =
     Command in old lab prefs, ATM note hides the disk icon, Find File,
     scratch volume); scripts /tmp/lab32/ps.sh, ps2.sh, psf.sh (lab only).
   Report: tools/probe/results/2026-12-09-M4-0.1.33-photoshop-freeze-0.1.35-and-0.1.36.txt
   (0.1.36: sections 3 and 8).
   Alex published 0.1.35 at 18:46 UTC from 3b3a1bc7 (a first run at 18:16 was
   cancelled: the macOS runners were never acquired).

56. 0.1.36 (9 Dec evening), Alex's answer: on the M4 and the Intel Macs he
   always starts the app itself (double-click or Dock), never a .sheepvm.
   - The 1024x768 restart was NOT the .sheepvm (0.1.35 fixed a real bug there):
     Mac OS asks at every start-up (twice, at idle_calls 0) for its Display
     Preferences size (his disk: 1024x768, id 0x85); 0.1.13's refusal ended
     at the first click/key, and a click during the restarted start-up let it
     through (lab: clicks every 2 s, old rule -> 1024x768, new -> settings'
     800x600). Now video_sdl2.cpp sets video_user_acted only when
     video_startup_over() (video.cpp: idle_calls > 0, else 90 s after
     VideoOpen; idle_calls counts only with the idlewait patch). Monitors
     after start-up: switch taken, Mac OS's confirm dialog, reverted without
     OK. Profile: "Mac OS asked N time(s) for another size ... kept" / "size
     changed N time(s)" (video_asks_refused, video_switches). Tip for Alex:
     choose the settings' size once in Monitors.
   - Ptolemy (dadanobel, 1.0b5 sources from Alex, GPL-2.0-or-later; read in
     /tmp/ptolemy_src): PowerBook G4 7447A full machine on Apple silicon only
     (Hypervisor.framework, Epicycle PPC->ARM64 JIT, OpenBIOS fork, Radeon
     9700 on Metal), Tiger/Leopard; Mac OS 9 only as Classic. Reusable: web
     gateway (src/web.c: parse of the guest's request + https->http rewrite;
     web_macos.m: NSURLSession fetch, WebP/AVIF/HEIC -> JPEG/PNG via ImageIO;
     net_user.c diverts guest port 80 to it, 443 left alone) = our B5;
     epicycle/jit.c native ARM64 FP with PPC rounding/FPSCR (for C1);
     tests/ (fp-oracle.py, altivec-cases.json, lab.py). Their open items our
     G4 data answers: fctiw/mffs high word (G4 fff8000x), fres/frsqrte
     hardware estimates (ours bit-exact); 0*inf+QNaN VXIMZ / 0*inf-inf VXISI
     maybe (probe file holds results only: decode the cases).
   Report: same file as item 55.

57. 0.1.37 (10 Dec), from Alex's M4 0.1.36 runs (9 Dec 22:25-22:48, JIT, DR on):
   probe 1.3 = G4 (0/0/13/2), = his 0.1.33 M4 and server files on all lines;
   vs G4 int 0.60 fp 0.48 mem 0.54 BMD 0.76. Restart kept 1365x768 (Mac OS
   asked twice per start for 1024x768, refused: 0.1.36 fix works). Acrobat
   "slowness" = his Distiller setting (500 dpi, no compression); M4 PDF 37 s.
   - Freezes 22:25 (Acrobat Reader, 31 s) and 22:37 (DragThing + AppleShare,
     435 s) = kernel self-switch loop: pc ROM+312c20/312c80, r3 = r6 = native
     CB 68fff400, interrupts off, 95-100 % CPU; 22:25 68k pc 00047ef2 (after
     FE01, Mixed Mode return to native); 22:37 first 34 interrupts held (0.1.29
     rule) as the loop flips GlobalFlagSystem. NanoKernel SoftInts.s
     KCallRunAlternateContext: NCB cache hit -> stw ContextPtr; b SwitchContext,
     no test against r6 (only a cache miss tests cmpw r8,r6 -> @fail): a record
     saying native while the emulator runs = endless self-switch. 22:37's
     recorder: tick at 435.135 s, nesting 1, 68k pc 5051003e = adb.cpp
     adb_move_to proc (M4 SheepMem procs: proc1 +0, proc2 +0x20, debugstr
     +0x34, adb_move_to +0x3c "2F08"; order = first use, varies per run) with
     the record already native. First cause on the M4 not proven (~50 %).
   - Guards (sheepshaver_glue.cpp kernel_native_current, kernel_record_to_system):
     (a) rom_patches.cpp Mixed Mode stub 0x36fa00: cmpw r6,r3; beq @self ->
     NATIVE_KCALL_SELF (native op appended before NATIVE_OP_MAX: SheepMem data
     16 bytes lower): r7-r13 copied from the wrong CB to the system CB, record
     set (ContextPtr = SysContextPtr, GlobalFlagSystem, flags/Enables from the
     system CB), r6 = scp; (b) execute_68k: record native (any run mode) ->
     system CB (0x300 bytes) and KD 0x65c/0x660/0x664 saved, record = system
     for the call, both put back after; (c) HandleInterrupt: MODE_68K + record
     native -> record set right; EMUL_OP left to (b) (setting it there loses
     the suspended emulator's state when native code really runs); (d)
     FindLibSymbol (macos_util.cpp): 68k way only when the record says system
     (or TVECTs missing); (e) execute_68k gives back the caller's run mode
     (0.1.36: always EMUL_OP, stale in native code -> the next tick ran the
     68k interrupt routine inside native code); (f) main_unix / main_windows:
     the main loop returning without a quit -> ErrorAlert; profile: last
     exec_return_check pc/time/depth, exec_depth at the end. Profile lines:
     x68n / kself / recfix counts, else "always right where checked".
   - Lab (/tmp/sss_nz2, lab switches SSS_LAB_CORRUPT(_N,_ONLY), VBLFLS
     (_REPEAT), FLS68K, OLDMODE (0.1.36 run mode), NOFIXE, NOKSELF, NOINTFIX;
     prints LAB X68 / LAB FLS; never committed): guards off + OLDMODE + 68k
     lookup from the VBL native op = Alex's freeze (107 M self-switches in 50 s,
     flags 00800006, 68k pc after FE01, interrupts off); guards on: record
     corrupted x3 -> kself 3, goes on; lookup x25 -> x68n 50, goes on; + OLDMODE
     -> x68n 50, goes on. Normal start: no 68k routine from native code, all
     30 lookups take 0.1.36's way. Repo code (/tmp/sss_chk) DR on and off:
     clean. DR lab starts (x86): 0.1.37 code 11/13 clean, 2 crashed in DR
     translated code ~8 s (no guard acting); 0.1.36 8/8; item 53: 1/35. DR
     stays refused on x86.
   - 22:27: "main loop returned" at 555 s after 24 s of busy PPC C++ code
     (.__ptmf_test), no evidence; unexplained. EXEC_RETURN goes through
     exec_return_check on every engine (arm64 JIT: SHEEP ops = generic
     execute_sheep call), so the loop ended through a return found in order.
   - Basilisk II (report 6): -120 printing (Chooser Create; PrintMonitor
     Documents / Printer Descriptions / Printing Prefs folders); 256 colors
     white for black (asked module names); Dark Side (asked cpu/fpu lines).
   Report: tools/probe/results/2026-12-10-M4-0.1.36-freezes-and-0.1.37.txt.
   0.1.37 was never published (Alex, 10 Dec: he builds 0.1.38 directly).

58. 0.1.38 (10 Dec), Alex's requests of 10 Dec 08:21 (M4 profile 075609 of
   0.1.36, DR on: clean 17 min, AppleShare to the G4, nothing new):
   - Pings (his classic-mac-tools note, checked): ip_icmp.c ICMP_ECHO to
     anything but 10.0.2.2 was answered only if the target's UDP port 7
     answered. Now icmp_sock_ping(): socket(AF_INET, SOCK_DGRAM,
     IPPROTO_ICMP) (macOS any user; Linux if net.ipv4.ping_group_range covers
     the group: Debian/systemd default), else SOCK_RAW (root), else the old
     imitation (ping_imitated++); one socket per request in list icmpsock
     (not udb: no UDP lookups), so_type 200 (Linux datagram: no IP header,
     kernel's own id: match type 0 + seq) / 201 (BSD/macOS datagram and raw:
     IP header first, every ICMP message: match id, seq, sender); reply =
     icmp_reflect of Mac OS's own request (type set back after sendto);
     expiry slirp_now_ms() + 10 s (curtime may be 0 before the first select:
     the first test ping expired at once), at most 32 waiting (more dropped);
     slirp.c fill/poll/quiet + init hooks, all #ifndef _WIN32 (Windows keeps
     the imitation); slirp.c now includes ip_icmp.h (clang: implicit
     declarations are errors). Counters slirp_ping_stats -> ether_unix.cpp
     slirp thread -> ether_sl_ping[5] (ether.cpp; no-op copy for Basilisk II)
     -> profile "pings from Mac OS" line; SLIRP_EVENT at the first ping.
     tools/slirptest/ping.c (run.sh; "run.sh ping" = that test only): guest
     -> 10.0.2.5 (= loopback) answered with id/seq/data/checksum, 10.0.2.2,
     no ICMP socket -> SKIP. Lab: root -> raw path 2/2; user nobody
     (ping_group_range "1 0" here) -> imitation, fine. CI probe job: as user
     (runner allows none -> SKIP), as user with ping_group_range opened for
     that one test on the throw-away runner (Linux datagram path, 2/2), root
     (raw, 2/2); macOS job first (BSD datagram, 2/2). Not changed: the
     lab's ping_group_range (Alex: no lab security workaround).
     Alias test asked (AppleShare pings before mounting by alias, ~55 %).
     Chooser idea: host Bonjour (_afpovertcp._tcp) + SLP answers for the
     Network Browser (1-2 days) rather than a /24 scan; Chooser's own list
     is AppleTalk only. Network-library rule (Alex): old slirp kept reliable,
     a new one only after the same tests and all our additions.
   - DR on Intel allowed again for tests (Alex: Intel needs the speed; real
     work DR off): DRRefusedIntel removed (main_unix, main_windows, main.h,
     glue); SSS_DR_INTEL=1 still forces it; GTK/macOS checkbox enabled with a
     tooltip; window title + " - 68k DR on" (video_sdl2.cpp, SHEEPSHAVER);
     profile "(experimental setting on; Intel: for tests)". DR crash in its
     own code / stray jump still turn jit68k off (0.1.24/0.1.25).
     Old settings: jit68k true left by pre-0.1.27 tests would switch the DR
     on by surprise. main_unix.cpp (x86 only): dr_left_on = saved value read
     right after PrefsInit (before the settings window can change it);
     first start (pref "jit68kintelcheck" false, prefs_items.cpp) -> set it
     true; if dr_left_on and still on (and no SSS_DR_INTEL): jit68k false +
     WarningAlert; SavePrefs. Lab (no disk, GTK alert under Xvfb: Return
     does not reach it without a WM, click OK): alert, saved false/true;
     ticked again -> DR on, no alert; fresh DR off -> nothing shown.
   - Intel-Mac scheme faults: lab LAB_XR experiment: lmw/stmw/lwarx/stwcx./
     dcbz on exact handlers only inside the DR's own code (0x68070000+64 KB)
     -> faults per DR start 317,160 -> 1,194 (= DR off); adding the DR cache
     range changes nothing. ppc-translate.cpp ppc_jit_exact_mem_lo/hi (empty
     by default: kprobe and arm64 unaffected) + jit_unredirected_mem(), set
     by init_emul_ppc when DREmulatorReady on __APPLE__ x86_64 or SSS_NOZERO.
     Repo code: 1,122 / 1,190 faults, clean starts.
   - DR lab starts (Intel scheme, before this): 0.1.37 code 11/13, 0.1.36
     8/8; with the inert-in-normal-starts check (lab nz2 prints LAB X68 /
     LAB FLS: no 68k call from native code, all 30 lookups as 0.1.36), so
     the 2 failures = DR + x86 JIT flakiness (item 53), not the guards.
     0.1.38 code: 10 starts, 9 clean (~1,100 faults each), 1 failed (K5-7:
     8 s, 68k jumped into data at 101e289c, "error of type 3", DR code
     690143c4 read 0x0004101c = a data word; then 25 M skipped faults at
     ROMBase+0x480000; disk clean). Since 0.1.33: 4 of 66 failed, all in the
     first 15 s. Never on the M4 since 0.1.33. New lead (~25 %): a real G4's
     32 KB I-cache hides a missing icbi (the line is usually gone), our JIT
     keeps every translation until an icbi: lab test = invalidate compiled
     code on dcbst/dcbf of code pages too, 20+ starts each way.
   - Ptolemy (dadanobel/ptolemy, 1.0b5, GPL-2.0-or-later): machine disk =
     Installations/<name>/Tiger.sparsebundle (hdiutil create -type
     SPARSEBUNDLE -fs HFS+J -layout SPUD; engine block.c: backingstore
     version 1 only, band 4 KB-1 GB, unencrypted; LBA28 8-120 GB), RAM 512 MB
     -2 GB, new machines only from an install DVD image (validateSystemVolume
     needs System/Installation/Packages), Media > Insert Disk Image = raw
     read-only USB disk. Procedure for Alex (report 4): G4 hdiutil create
     -type SPARSE -layout SPUD + attach -owners on + CCC + detach/compact;
     M4 hdiutil convert -format UDSB -o Tiger.sparsebundle (never opened in
     Finder: macOS 27 makes it version 2); make a machine from his DVD,
     then swap the sparse bundle in its folder (~70 % it boots). Ideas:
     probe 1.3 in Ptolemy's Classic, offer our G4 data (his GitHub call).
   - Basilisk II (Alex: little time there): cpu 4 / fpu true; type 25 = out
     of memory in the app (Get Info); -120 = copied desktop printer (trash
     it, generic LaserWriter 8, print to file); Tholian Web inverted in
     2/4/8-bit only (SetEntries/GetEntries read right; needs a trace,
     deferred); G4 unreachable: check "ether slirp".
   Report: tools/probe/results/2026-12-10-0.1.38-ping-DR-Intel-Ptolemy.txt.

59. 0.1.39 (10 Dec afternoon), from Alex's Intel mini 2018 runs of 0.1.38
   (Sequoia, i7-8700B; copy of his work disk; 3 sessions DR on, 3 off, heavy
   prints, no crash): probe 1.3 = G4 (0/0/13/2); vs G4 int 0.65 fp 0.52 mem
   1.25 BMD 1.52. AppleShare aliases work (0.1.38 pings). 0.1.38 added to
   docs/releases-keep.txt (labels station). GitHub: v0.1.33's release and the
   tags v0.1.3..v0.1.33 are gone (not our workflow: it keeps tags; asked).
   test.pdf 8.5 MB to/from the wired G5: send DR on ~2.5 s, DR off 30.6 s;
   receive 4.1 / 3.4 s. Profiles: Mac OS's answer per turn 3.9 vs 8.0 ms,
   bursts 10.7 vs 3.5 KB: the send path is 68k-heavy (~65 %). His
   idlewait false since 2 Dec (0.1.6 era): advised ticking it again.
   - Full screen (Alex: ugly except 1920x1080 and 960x540): 0.1.12's sharp
     rule used k = floor/ceil by fit^2 > k(k+1), so 1 < fit < 1.414 stayed
     plain linear: the default 1024x768 and 1365x768 on 1080p (x1.406)
     were blurred. Now k = floor(fit) + 1 for every non-whole fit >= 1
     (nearest x k into the target, then linear DOWN: ratio fit/k in
     [0.5, 1), each Mac pixel >= 1 output pixel so none is skipped); fit < 1
     linear. Pref "scaling" (prefs_items.cpp SSS and BII, default "sharp"):
     smooth = always linear, pixels = always nearest; scale_nearest true =
     pixels (old pref kept); scale_integer unchanged. GTK3: the "Nearest"
     checkbox replaced by GtkComboBoxText "scaling" (Audio/Video tab, row 3
     of "Scaling (SDL)"; cb_scaling_choice clears scale_nearest; an old
     scale_nearest true shows as Pixels, read before the str_combos loop).
     macOS: setupScalingMenu, "Scaling:" + popup on the Video Type row (nib:
     Video Settings box 516 wide, videoType at x 206 w 141, free 347-516);
     saveChanges writes scaling + scale_nearest false. Lab (Xvfb 1920x1080,
     lab-only env to allow sharp on llvmpipe, his disk full screen 1024x768):
     /tmp/lab32/scal/scaling-zoom3x.png, -1to1.png (sent to Alex only: his
     desktop). SDL 2.26.5 Metal sets a texture's sampler at queue time
     (METAL_SetTextureScaleMode) and binds it per draw: our per-frame mode
     changes are honoured.
   - Settings window (macOS) -> Save -> SDL_QUIT: the 0.1.27 quit question
     fired (vbl_last_us stale through the modal pause): "Wait" every time.
     video_sdl2.cpp: VBL-gap rule skipped while prof_settings_open or < 3 s
     after video_settings_closed_us (set by prefs_macosx.mm after
     runModalForWindow).
   - slirp (BOTH programs): slirp.c SLOW_TIMO 5 ms since gbeauche 2006
     (896ada92; was 499): every slow TCP timer runs 100x fast. KEEP_INIT 75 s
     -> 0.75 s: Alex's LPR to the Canon (192.168.1.100:515) failed 7 times
     at 0.9 s ("timed out in slirp (the server never answered)"), printed
     at 318 s. tcp_timer.h TCPTV_KEEP_INIT = 75*200 (15000 ticks of 5 ms;
     t_timer is short: socket.c's x2 = 30000 still fits). Other timers left
     (RTO min 10 ms, persist 25 ms...: spurious retransmits toward Mac OS
     possible, ~40 %): profile line "slirp's TCP toward Mac OS" from
     tcpstat (slirp_tcp_stats in ip_icmp.c -> ether_sl_tcp[4]) decides
     whether SLOW_TIMO goes back to 499 (libslirp: 499 slow, 2 fast).
     tools/slirptest/dead_link.c "slow" (Linux): listen backlog 0 + a dummy
     connection fill the queue 2 s; old code: the same event, guest never
     connected; new: SYN-ACK after 2.0 s. run.sh runs it (CI root run).
   - ROM placement (Intel macOS, RAM anywhere): main_unix.cpp ROM_ALIGNMENT
     1 MB -> 2 MB. PatchROM ends with memcpy(ROM+0x400000 <- ROM+0x300000,
     1 MB), "Copy 68k emulator to 2MB boundary"; Mac OS derives the opcode
     table from a 2 MB-aligned address (rlwinm search in 0x300000-0x400000
     found only 1 MB masks: the code is elsewhere; behaviour proven): with
     ROMBase at an odd MB it dispatched through ROM+0x380000 (the original,
     same bytes). Alex's profiles: odd ROM (2d700000/25b00000/21d00000) ->
     2,684/51,778/52,994 "nested runs ended out of order" (hit =
     expected - 0x100000); even (2de00000/24400000/22400000) -> none. Lab:
     ramsize 255 -> ROM 1ff00000: 2,969 with 0.1.38, ROM 20000000 and none
     with 0.1.39. exec_return_check also accepts want - 0x100000 for
     execute_68k loops (table twin). Lab DR failures (ROM 0x20000000, even)
     are not this.
   - Keychain "could not be saved": AppleShare adding a duplicate (~65 %).
   Report: tools/probe/results/2026-12-10-intel-0.1.38-and-0.1.39.txt.

60. 0.1.40 (10 Dec evening; 0.1.39 never published), Alex's 15:17 message:
   - Full screen on the Intel mini 0.1.38 was pure nearest neighbour (his
     screenshot: 5 colours in a text strip, radio buttons 17 px for Mac 12 px:
     x1.406 = 1024x768 on 1920x1080), where 0.1.38's code asked SDL for linear
     (fit^2 < 2: way 1). SDL 2.26.5 read (/tmp/sdlsrc: render_metal.m,
     SDL_render.c): SetTextureScaleMode reaches the native ARGB8888 texture
     (our BGRA8888 texture is a converted wrapper on Metal), Metal rebinds
     the sampler per texture after each clear: nothing forces nearest. Two
     candidates: an old "scale_nearest true" line in his prefs file (~45 %;
     no default anywhere, not in our docs) or Intel Metal not filtering
     (~35 %). His spec: whole multiples always exact; other sizes Sharp
     (default) or Smooth only; no nearest; a short note in the windows.
     video_sdl2.cpp: scaling_mode 0 sharp / 1 smooth ("smooth" or anything
     else = sharp); scale_nearest ignored; scale_integer kept (file only,
     not in the windows any more); check_linear_filter() at renderer
     creation (2x1 black/white texture drawn linear into a 4x1 target,
     SDL_RenderReadPixels: middle pixels grey = works) appended to the
     renderer line ("smooth filter works / NOT applied / not checked");
     video_scale_full_desc (last way in full screen) and
     video_scaling_setting (setting + old lines) in the profile Screen lines.
     GTK3: combo Sharp/Smooth, the Integer checkbox replaced by a small note
     label (scaling_note, scale 0.83); header "Scaling". macOS: popup
     Sharp/Smooth, note (10 pt, secondaryLabelColor, two lines) on the
     Refresh Rate row under it. Lab: llvmpipe "smooth filter works"; sharp
     and smooth pictures distinct (424 vs 620 colours in the menu bar); GTK
     window: scale_nearest true shown as Sharp, Smooth saved.
   - Crash at quit (his crash report, 14:47:57, Intel mini 0.1.38): redraw
     thread in handle_events -> ADBMouseMoved -> pthread_mutex_lock(NULL)
     while the main thread joined it in VideoExit: SheepShaver main.cpp
     ExitAll ran ADBExit before VideoExit (upstream; Basilisk II has video
     first). Now VideoExit, then ADBExit. Not reproduced in the lab (events
     are pumped on the emulator thread, which is quitting: the race needs an
     event pumped just before), 8 clean quits with the mouse moving.
   - Clipboard: first paste into Omnis after a host copy gave nothing; after
     a Mac -> host copy it worked. The host text came in only inside a
     program's GetScrap (clip_macosx64.mm, lazy, nested Execute68k), and the
     scrap count never changed for a host copy. Known SheepShaver problem
     (basilisk-devel 2009-2012: AppleWorks etc. paste after switching
     programs). ClipHostCheck() (clip.h; no-op in dummy, windows, unix,
     macosx 32-bit): sony.cpp (shared) accRun under SHEEPSHAVER keeps the
     periodic action (dCtlDelay 30 ticks, dNeedTime left on) and calls it at
     task level after the first run (mount + PatchAfterStartup); macOS: host
     changeCount new, text, no image, <= 64 KB -> ConvertHostPasteboardTo
     MacScrapIfChanged (each change looked at once). Pictures/long text stay
     lazy. Programs that import only on a resume event (private scraps) are
     not helped (would need a Process Manager switch). Lab: accRun every
     0.5 s, boot fine; the macOS part is compiled by CI only.
   - Printing: Alex "75 s trop long, tester toutes les 10 s". 75 s is a
     limit; added a fresh try: tcp_subr.c fconnect_socket() shared by
     tcp_fconnect and tcp_fconnect_again() (new socket + connect, old one
     closed, so_sss_try/so_sss_tries in struct socket); slirp.c fill: a
     connecting socket with no answer for 10 s tries again ("no answer from
     ... after N s: trying again"). tools/slirptest dead_link "retry"
     (server queue full 21 s: tries at 10 and 20 s, connected at 21.0 s; in
     run.sh) and manual "silent" (iptables: tries every 10 s until slirp's
     own limit, ~90 s with 5 ms ticks of a 2 ms select loop; the guest is not
     told, as with a real silent host). Linux completes a pending connect as
     soon as a full accept queue frees.
   - Profile PRAM offsets: Mac OS's XPRAM is at NVRAM 0x1300 (emul_op.cpp);
     prof_time_zone read 0xe4.. (Open Firmware area: always "never set",
     0.1.25-0.1.39; Alex's Macs are set to Paris) and the DR "PRAM B1" read
     0xb1. Both now 0x1300 + offset. Lab: "GMT+01:00; host GMT+01:00".
     Item 45/46's time zone theory for the Mojave Quark dates was built on
     that wrong reading.
   - Alex's idle CPU numbers (0.1.38, idlewait false): Finder 13 %, Omnis
     28 %, Omnis label preview 68 % (likely whole-machine %: his profile shows
     the emulator thread at 99-100 % of a core all the time); he re-ticks
     "Allow CPU to idle". He skips 0.1.39 (builds 0.1.40).
   Report: tools/probe/results/2026-12-10-intel-0.1.38-and-0.1.40.txt.

61. 0.1.41 (10 Dec night), from Alex's M4 0.1.40 runs (20:57-21:20, all DR
   on): probe 1.3 = G4 values (0/1/13/2: case 7585 fnmadds without FR+FI);
   vs G4 int 0.61 fp 0.47 mem 0.52 BMD 0.76.
   - FOUND, lazy FR/FI lost at interrupts (A5 since 1 Dec): check_spcflags
     (ppc-cpu.cpp) copies the registers to r, calls HandleInterrupt(&r),
     copies r back. interrupt() settled the record into the LIVE FPSCR and
     dropped it; r, taken before, lacked FR/FI and went back. Explains Mac
     Pro 6167 (0.1.13), 18163 (0.1.23: fctiw's FI kept, fres's dropped) and
     M4 7585. Fix (glue only, ppc-cpu.cpp untouched): HandleInterrupt =
     ppc_fp_host_env_check, ppc_fp_settle_fpscr(r->fpscr), handle_interrupt
     (old body), ppc_fp_forget_last_op (whatever interrupt code recorded).
     Lab (probe in Mac OS, extra interrupts from a lab thread every 300/150
     us; lab-only switches SSS_LAB_IRQ_US, SSS_LAB_OLDIRQ): old 4 and 2 lost
     flags in two runs, new 0 in four. kprobe cannot see it (no interrupts).
   - Scaling in light: Sharp/Smooth mixed VALUES (gamma space): a 1-pixel
     bright line on black kept 81 % (sharp, k = floor + 1) / 62 % (smooth)
     of its light (Alex: Lunatic Fringe darker than at whole sizes). New
     BasiliskII/src/SDL/scale_linear.h (namespace lin_scale): dec[256] sRGB
     value -> 14-bit light, enc[16384] back (identity on unmixed values),
     per-axis tables (sharp = box weights by area, smooth = bilinear;
     weight 0..256; lo/hi map a changed Mac range to screen pixels),
     scale_rect (32-bit words, x R G B in memory; copy when all taps equal,
     row copy when the same Mac row). video_sdl2.cpp: ways 3 (sharp) / 4
     (smooth) when fit > 1, viewport <= 4.2 M pixels and fits the renderer,
     sdl_texture BGRA8888 (not BII's VOSF), little-endian; light_texture
     (BGRA8888 streaming, viewport size) updated for light_dirty (union of
     the present rects, taken in present_sdl_video), drawn 1:1 with
     SDL_RenderCopyF (dst = viewport / scale; logical_viewport() repeats SDL
     2.26's UpdateLogicalSize); freed when another way is used. Else ways
     1/2 (GPU) as in 0.1.40. Pref scalinglight (SSS and BII, default true).
     Bench (2.1 GHz VM, a real Mac screen): full 1440x1080 3.9 ms sharp, 4.5
     smooth; light kept 100.00 %. Lab: 1024x768 and 1365x768 full screen on
     1920x1080 land exactly on SDL's rectangle (x 240-1679; 0-1918).
   - Profile: loop log (loop_note; 32 newest: enters I interrupt / 6
     execute_68k / M execute_macos_code / P execute_ppc with entry, return
     point, r1; R return instructions with the expected point; L leaves; T
     outermost loop returned), printed with "main loop returned" and with
     Mac OS stop kind 2, plus which loop the last return ended (when, for
     whom). exec_depth_enter(ret, kind, entry, r1); execute_68k notes it
     before switching the run mode (the log shows the caller's mode).
   - Alex's 0.1.40 sessions: 205938 Omnis 7 bomb "error type 22016"
     (DSErrCode 0x5600, no Apple code) at 350 s after 10 s of PPC (ROM+12a400,
     0d9ee200); the x68n guard at 350.3 s = VBL's ADB handler during the bomb
     box. 210540 Photoshop 6.0.1: main loop returned ~338 s (last return
     depth 1 at 338.4 s, 504ff208 = an execute_68k's), no crash evidence,
     before Median. 211357 Fringe Player 960x540 8-bit: from 245 s faults at
     PPC 002a6xxx-002b3xxx reading addresses like e4e5e6e7 (pixel or palette
     bytes used as pointers), our warning, then error 7. 211906 832x624:
     68k illegal at pc 0 (type 3) at 135 s, then Monitors F-line at
     00e63da6 (pc 2 bytes into an instruction) at 158 s. Asked: Omnis and
     Photoshop again with the DR off.
   Report: tools/probe/results/2026-12-10-M4-0.1.40-and-0.1.41.txt.
   First 0.1.41 CI run: Windows failed (windows.h's wingdi.h defines OPAQUE
   as a macro): scale_linear.h constants renamed PIX_RGB / PIX_ALPHA. New
   names in shared headers: avoid OPAQUE, TRANSPARENT, min, max, near, far,
   IN, OUT, ERROR, DELETE, interface (Windows macros).
   - Shared-folder dates (found in the emulator survey, Cat_7's fork):
     MacTimeToTime (BasiliskII/src/macos_util.cpp AND SheepShaver's own
     copy) added t to mktime(1904-01-01 local): summer time ignored, and
     tzdata's 1904 offset is local mean time (Paris +0:09:21): Paris dates
     +50:39 winter / +1:50:39 summer. Now the date is rebuilt and given to
     mktime with tm_isdst -1 (round trip exact except the repeated autumn
     hour). set_finfo: Linux sets mtime only if the Mac changed it, atime
     kept (was creation date); macOS (extfs_macosx.cpp set_dates,
     setattrlist ATTR_CMN_CRTIME|MODTIME, only changed ones) set nothing
     before; Windows mtime only if changed, -1 skipped (mktime: no dates
     before 1970 there). Lab, TZ=Europe/Paris, Finder Duplicate on the
     share: old 10:00 -> 11:50:39 (winter 10:50:39), new 10:00 kept; sweep
     2023-2026 every 20 min, 6 zones: Mac time always round-trips. macOS
     and Windows parts compiled by CI only.
   - Survey of the E-Maculation 2026 emulator list (Alex's request, 10 Dec):
     tools/probe/results/2026-12-10-emulator-survey.txt (40 repositories
     cloned read-only in /tmp/a42/repos; never built or run).

62. 0.1.42 (11 Dec), Alex's 10 Dec 23:56 message + 4 M4 0.1.40 profiles.
   DECISIONS (Alex): no Mac OS 9.2.2 in SSS. Two worlds: 9.0.4 made fully
   reliable (fewest crashes first, then speed: interpreter, JIT, DR, Intel and
   Apple silicon), or Tiger 10.4.11 + Classic 9.2.2 (Photoshop 7 with his
   Focus Fixer / NEAT Image filters, absent in Classic) = a Ptolemy-like
   machine with a UNIX shared folder and good networking. SSS + Basilisk II
   (Mac universal, Windows, Linux amd64) = the best for 8.1 and above all
   9.0.4; v1 near. Mic input and USB: later, modular, only if nothing breaks.
   GUI: settings window as alike as possible everywhere, titled
   "ShapeShiftShaver <v> prefs". Dear ImGui for all AGREED (Alex, 11 Dec
   00:49), provided it handles the text settings file as well as the
   current macOS/Linux windows (same LoadPrefs/SavePrefs path: known items
   rewritten in program order, comments and unknown keywords dropped, as
   today) and that it later gives Windows and Basilisk II a window. Plan:
   SDL2 + imgui_impl_sdlrenderer2 (MIT, ~1 MB compiled, vendored sources),
   own file picker (ImGui has none), Platinum-grey theme; SSS on the three
   systems first (same tabs as GTK, ~1 week; old windows kept until Alex
   approves), then Basilisk II (~2-3 days). AppleTalk
   both ways wanted (Chooser names; his File Sharing reachable from real
   Macs). Other disk image types (move to Ptolemy): SSS already has
   upstream's Unix/disk_sparsebundle.cpp (.sparsebundle folders, Linux and
   macOS; untested by us).
   - Settings checked before Mac OS starts: BasiliskII/src/include/
     prefs_check.h (header only, symlink in SheepShaver/src/include):
     prefs_check::Problems(sheepshaver, &fatal) -> plain lines; Notice().
     ROM as loaded (pref "rom" else "ROM", SSS also "Mac OS ROM"): SSS 4 MB
     or CHRP-BOOT + "constant lzss-offset" (parcels-offset = 9.1+ ROM:
     warning); BII 64K-1M. Disks ("disk", BII + "floppy"; "*" read-only;
     /dev/, \\.\, X: and folders = not looked into): missing -> "moved or
     renamed?"; startup = HFS drFndrInfo[0] (MDB+0x5c) / HFS+ finderInfo[0]
     (VH+0x50), HFS wrapper (drEmbedSigWord +0x7c, drAlBlSt +0x1c, embed
     start +0x7e x drAlBlkSiz +0x14), Apple partition map (Apple_HFS
     entries); unknown formats assumed fine; cdrom + bootdriver -62 counts.
     Fatal = no ROM, no disk found, or none bootable. extfs: "/" (Windows:
     drive roots) or not a folder (Windows: relative = next to the .exe and
     created by posix_emu: only a missing parent counts). keycodefile set
     and unreadable. Hooks: SSS main_unix.cpp after PrefsInit + SSS_RELAUNCHED
     (GTK: use_gui forced, gui_startup loops notice + PrefsEditor while
     fatal; macOS: PrefsEditorBeforeBoot (prefs_macosx.mm: NSAlert Open
     Settings/Quit, then openPreferences with prefs_before_boot = true:
     VMSettingsController saveChanges then returns before SetQuitReason/
     SDL_QUIT; one settings_opener for menu and boot) loops while fatal;
     other: ErrorAlert/WarningAlert). main_windows.cpp pre_boot_check right
     after PrefsInit (before vm_init: quit = return 0; SDL message box
     works before SDL_Init; Notepad via CreateProcessA; PrefsFilePath() in
     prefs_windows.cpp). BII main_unix.cpp: same GTK loop; macOS (no
     settings window: prefs_editor_dummy) pre_boot_box: SDL box, "open -t"
     ~/.basilisk_ii_prefs (PrefsFilePath in SDL/prefs_sdl.cpp, which BII's
     Xcode project uses; prefs_unix.cpp both branches too);
     set_current_directory() called before the check on macOS. Titles:
     STR_PREFS_TITLE "ShapeShiftShaver <v> prefs" / "Basilisk II prefs";
     openPreferences sets the nib window's title (nib: "Virtual Machine
     Settings"; window has no close box: Save/Cancel only). Lab (Linux,
     Xvfb, his disk copy): disk moved, ROM moved, extfs "/", all right: as
     designed; GTK message dialogs need a click (no WM: Return ignored).
     macOS/Windows parts: CI-compiled only.
   - Guard (a) of 0.1.37 reordered (rom_patches.cpp 0x36fa00 stub): test
     ContextPtr == r3 BEFORE storing r7-r13 (lwz r6,0x65c(r1); subf; addi 1;
     mtctr; bdz @self: CR untouched; @store reloads CTR = emulator r1 from
     4(r1) and r6 = ContextPtr); NATIVE_KCALL_SELF only sets the record
     (cb from KD+0x65c). 0.1.37 stored into [ContextPtr] = the wrong (native)
     block, clobbering its saved r7-r13. Lab: 3 corruptions -> kself 3, start
     went on, native block's r7-r13 slots unchanged; guard off -> 115 M
     self-switches. Not the cause of profile 213649 (kself 0 there).
   - Profiles 0.1.40 (M4, DR on): 213538 Save; 234629 idle; 232458 Fringe
     1024x768 8-bit, hang watch 244-933 s = game busy loop, gfxaccel refused
     20,597 srcCopy blits ("other"); 213649 Fringe Player: 396.9 s record
     native while DR code ran (recfix + x68n from NATIVE_OP 2 fixed it),
     787 s 68k jump to 0 (type 3), 792.9 s freeze in an interrupt handed to
     the kernel at native pc 0020be30: emulator pc 5046e088, r1 = KD, r3 =
     68fff400, 68k pc after an FE02 record (= 9 Dec Photoshop family). Open.
   - AFP server of Mac OS 9 through slirp (no code change): pref "redir
     tcp:5480::548" (ether_unix.cpp slirp_add_redir; empty guest address =
     10.0.2.15); File Sharing control panel + "connect over TCP/IP". Lab
     tools /tmp/lab42/scripts dsi_status.py, afp_list.py, afp_read.py (DSI +
     AFP 2.1 clear-text, read only): server info, owner log-in, volumes,
     600 KB fork at 0.77 MB/s. Lab driving: File Sharing's password field
     takes keys only when its window is in front (first click activates);
     Guest access needs a server restart before "No User Authent" is offered.
   - CI: basilisk-macos needs: [macos] (one macOS runner at a time for this
     account; a job waiting 15 min unassigned is cancelled: 0.1.41's publish
     run 48667755347 lost basilisk-macos so, release skipped, 0.1.41 never
     published). Windows readme line 8 (settings check).
   Report: tools/probe/results/2026-12-11-0.1.42-settings-check-and-file-sharing.txt.
   - 0.1.41 publish #2 (run 48676116552, 5c8d54a2) failed at gh release
     create: HTTP 403 "Resource not accessible by integration" with Contents:
     write. Cause: our push of f135a05c (it changed build.yml) during the run;
     GitHub (changelog 2023-11-02) wants the workflows permission for a release
     whose target SHA has no ref (no longer a branch head) and changes a
     workflow file. RULE: never push to main while Alex's publish run is in
     progress. The publish step now checks main's head first (clear message).
     Also seen: the tags of deleted releases are gone too (11 Dec: only
     v0.1.38 and v0.1.40), although gh release delete keeps tags by default:
     unexplained, harmless (history keeps the source).

63. 0.1.43 (11 Dec), Alex's 10:15 message (Mac Pro 2013, Q4OS, 0.1.42, DR on;
   0.1.42 published 00:30 UTC). Probe 1.3 = G4 (0/0/13/2); vs his M4 0.1.40
   file one line differs, 7585 (M4 lost FR/FI; now right = 0.1.41 fix proven
   on real hardware). Speeds vs G4 int 0.85 fp 0.73 mem 1.20 BMD 1.62. Profile
   1013 s clean; DR translated 47 % / DR itself 19 % of 68k, DR cache pages
   0x6901xxxx rewritten 4,009/s (bigger DR cache = lead: ROM sizes it (n+1) x
   64 KB, up to 1 MB; our map is 512 KB); LPR to 192.168.1.100:515 refused at
   once (printer port closed); 15 HTTPS to Wikipedia (185.15.58.224 =
   text-lb.drmrs.wikimedia.org) closed by the server (old TLS: B5 gateway);
   slirp 31 retransmit timeouts. "Watch" in Photoshop 5.5 blur tool = our busy
   pointer (event waiting > 2 s): Photoshop computing; hang watch empty.
   - Alex's questions: A) 8 kHz mice: lab (tools /tmp/lab43/mflood.c XTest
     motion at a rate, mtest2.sh; lab-only counters in /tmp/sss_043nz, never
     committed): ADB interrupts ~55/s at any rate (Mac OS keeps the latest
     position); SDL_PumpEvents on the emulator thread (it must: window's
     thread) 0.9 ms/s idle, 2.5-3 at 125 Hz, 5 at 1 kHz, 23-25 at 8 kHz (X11,
     ~3 us/event). 0.1.42 also triggered an interrupt per report (7,718/s).
     Fix: video_sdl2.cpp handle_events keeps motion (last absolute position,
     or summed deltas when grabbed) and flushes once per batch or before any
     other event (motion_flush; events[64]); ADBMouseMoved 7,718 -> 57/s;
     clicks 14/14 after jumps, menus close as before. Possible later: X11
     PointerMotionHintMask + XQueryPointer (Linux X11 only, ~1 day; offered).
     B) Dropbox + resource forks: today Linux/Windows extfs = ".rsrc"/".finf"
     dirs, macOS = native fork + FinderInfo (+ org.BasiliskII xattrs): no host
     reads the other's format. Dropbox ignores "Icon\r" (and desktop.ini,
     thumbs.db, .ds_store); syncs xattrs com.apple.ResourceFork/FinderInfo
     (macOS), user.com.apple.* (Linux; ext4 ~4 KB per inode), streams
     com.dropbox.apple.* (Windows); forum report: files with a macOS resource
     fork silently not synced to Linux; "._" files sync as plain files.
     Proposed (waiting for Alex: a) macOS writes "._" too? b) BII too? c) now?):
     AppleDouble v2 "._name" on all hosts, only when needed (non-empty fork;
     type/creator not implied by the extension; flags custom icon, alias,
     bundle, invisible, locked, stationery, label; NOT positions/window
     rects); folder custom icon: "._folder" + "Icon\r" stored as "Icon" +
     U+F00D (SFM private-use mapping, Samba fruit:encoding private); old
     formats read, rewritten on change; "._" hidden from Mac OS. ~2-3 days.
   - slirp.c SLOW_TIMO 5 -> 499 ms (libslirp 499; gbeauche 896ada92 2006 set
     5 with FAST 200 -> 2): every TCP timer counts slow ticks (PR_SLOWHZ 2):
     RTO min TCPTV_MIN 2 ticks = 10 ms -> spurious RTOs toward Mac OS (cwnd
     to 1 segment), persist 50 ms, keepalive idle 72 s, 2MSL 50 ms. Now normal;
     tcp_timer.h TCPTV_KEEP_INIT back to 75*PR_SLOWHZ (0.1.39's 75*200 was the
     local patch for 5 ms). Lab: /tmp/lab43/fs.dsk = copy of Alex's disk with
     File Sharing on (owner test/test, TCP/IP), pref redir tcp:5480::548;
     /tmp/lab42/scripts afp_write.py (FPCreateFile 7, FPOpenFork 26, FPWrite
     33 via DSIWrite 6, FPDelete 8; Mac OS 9 server quantum 4,624 bytes),
     afp_read.py: 29.7 MB in, 5 ms: 100 RTOs / 140 resent / 7 dups; 499 ms: 0
     (profile line omitted when all zero); MB/s equal (request/response test:
     1.6-1.8 write, 1.0-1.5 read). slirptest suite passes. Expected gain:
     bulk pulls into Mac OS (G4 -> SSS); Alex to measure.
   - docs/releases-keep.txt: v0.1.42.
   - CI: basilisk-macos waited 15+ min for a runner even with needs: [macos]
     (push run 48761043486: macos done 10:12:49, basilisk still queued 10:27):
     GitHub's macOS pool, not our concurrency ("job not acquired by a hosted
     runner" -> cancelled). Its steps now run inside the macos job (one macOS
     machine per run; BII zip in outb/, artifact name basilisk-macos kept;
     release needs no longer lists it). macOS job ~7 min instead of ~3.
   Report: tools/probe/results/2026-12-11-macpro-0.1.42-mouse-dropbox-and-0.1.43.txt.

64. 0.1.44 (11 Dec afternoon), Alex's 13:09 message (0.1.43 published by him, not
   yet tested). His decisions: A mouse = "je vous laisse juge" (no lost click, no
   jerk beyond what Mac OS would do, polling rate must not cost output); B the same
   shared-folder format everywhere (Mac, Windows, Linux, Dropbox), AppleDouble
   unless Dropbox forbids, identical in Basilisk II, documented in the read-mes;
   C Dear ImGui settings window "de front". A + B + C reliable + better network
   copies = SSS v1.0 (Alex).
   - A, ticks: tick thread (main_unix.cpp, main_windows.cpp) no longer drops a tick
     that finds XLM_IRQ_NEST != 0 (Mac OS inside an interrupt; 2.1 % on the Mac Pro,
     each a frame with no cursor/screen update): it polls the nest (250 us x16, then
     1 ms) until 2 ms before the next tick, then delivers as usual; not when the
     previous tick was already stuck (off_ticks). TickStats[5] (main.h, emul_op.cpp):
     [4] = late but delivered; profile line says so. Lab A/B (Alex's disk, 60 s idle,
     60 s mouse 125 Hz, 60 s 1 kHz, twice each; /tmp/lab44/ticktest.sh): ticks
     reaching Mac OS 93.3/93.2 % -> 96.8/96.5 %, lost in an interrupt 3.2/3.5 % -> 0,
     VBLs one tick apart 93 % -> 96-97 %, two apart 6 % -> 3 %, VBLs +3.6 %. Rest
     (3.2-3.5 % "previous still waiting") = lab CPU starvation (Mac Pro: 1.4 %).
     "57 positions/s" of 0.1.43 = the lab's lost VBLs (6 % gaps), not a limit.
     Mouse cost not touched further: X11 sends every report (SDL 2.30 selects XI2
     XI_Motion on the window and XI_RawMotion on the root; motion hints do not
     apply to XI2), macOS and Windows merge moves; deselecting raw events would
     reach into SDL internals (fragile across 2.26/2.30/2.32/sdl2-compat): not done.
   - B, shared folder: BasiliskII/src/include/extfs_ad.h (header only, symlink in
     SheepShaver/src/include; included once by each host's extfs_*.cpp, which define
     plat_* hooks for old storage, dates, hiding, old name spellings). Implements
     get_finfo/set_finfo/get_rfork_size/open_rfork/close_rfork/extfs_read/
     extfs_write/extfs_remove/extfs_rename plus new extfs_lseek/extfs_fsize/
     extfs_ftruncate (fork fds inside "._" files: registry ad_forks[512], base 0xee2,
     length read from header 0x2e each time; extfs.cpp uses them for every fd),
     extfs_new_item (fs_create/fs_dir_create: stale "._"/.finf/.rsrc of a name
     deleted on the host removed), extfs_host_name (find_fsitem_guest: new
     spelling, else an existing old one: raw bytes, UTF-8 without stand-ins,
     plat_old_name = Windows %XX / macOS CFString), extfs_root_path (extfs.cpp).
     "._" layout = xnu create_xattrfile (vfs_xattr.c, checked against it in the
     test): v2, filler "Mac OS X", entries [9 @0x32 len 0xeb0 incl. empty 'ATTR'
     header (total 0xee2, data_start 0x78)], [2 @0xee2], 286-byte "This resource
     fork intentionally left blank" placeholder when no fork (4096 bytes). Reads v1,
     v2, foreign layouts (netatalk order, fork not last: converted on write, via
     memory, fd closed first for Windows), macOS files with xattrs (FI written in
     place, ATTR block kept). Kept only when meaningful: fork > 0, type/creator not
     the extension's (one shared table now, was 3 identical copies), file flags
     alias/invisible/bundle/locked name/stationery/custom icon/label, folder flags
     custom icon/invisible/locked/label (the Finder sets 0x03e0 on every new folder:
     lab), script byte; positions never. Names: MacRoman <-> UTF-8 NFC, NFD composed
     back; SFM stand-ins 0x01-0x1f -> U+F001-F01F, "*:<>?\| -> U+F020-F027 (':' =
     the Mac's '/'), final space/period -> U+F028/F029; "Icon\r" = "Icon"+U+F00D;
     not UTF-8 or no MacRoman for a char -> bytes kept (old behaviour). Root's own:
     "._"+U+F029 (macOS "._." with the period's stand-in, read too); the root's old
     .finf (outside the share, parent/.finf/<name>!) left alone. Migration: any
     Finder-info write or write-open of a fork moves the item: "._" written via a
     temp ".sss-tmp-pid-n" + rename, then old copies dropped (.finf/.rsrc; macOS:
     org.BasiliskII xattrs + com.apple.ResourceFork, never com.apple.FinderInfo).
     Rename: "._" first to a temp name (Windows: open file -> nothing moves; case-
     insensitive hosts), then the item, stale "._new" removed. Remove: item first,
     then "._"; folders: "._*" and .finf/.rsrc files inside dropped, then rmdir
     (Windows: remove()). macOS host: sidecars too (Dropbox drops files with a
     com.apple.ResourceFork xattr on the way to Linux: community.dropbox.com report);
     native forks/FinderInfo read as fallback (old get_finfo logic = plat_old_finfo).
     Windows: SheepShaver.manifest (activeCodePage UTF-8, asInvoker, Win10 supportedOS;
     "1 24" in SheepShaver.rc) so narrow paths are UTF-8; posix_emu stops %XX
     escaping (decodes only the old escapes), my_hide sets FILE_ATTRIBUTE_HIDDEN on
     "._" files; drive-mode "Icon" uses the fork API. Needs Windows 10 1903+.
   - Tests: tools/extfs_ad/run.sh (1352 checks; Linux layer; on macOS the macOS
     layer + its own forks: native fork moved, com.apple.FinderInfo kept; mutations
     caught), CI probe job + macOS job; Windows job builds tools/extfs_ad/win_acp.c
     with the manifest and checks GetACP 65001 + UTF-8 names (U+F00D) round trip.
     Lab (nozero engine /tmp/sss_044b, Alex's disk copy, /tmp/lab44): Disk First Aid
     copied to Unix (APPL/scav, 182,666-byte fork in "._"), launched from there;
     host names "Été", NFD "Noël", "Q?A" (U+F025), "12:30" shown right; custom
     folder icon pasted (Icon+U+F00D, "._Icon"+U+F00D icon/MACS invisible, folder
     flag); rename, move into folder, Trash + Empty: "._" follow/go; folder copied
     with cp -r (as a sync): icon shown, app launches; old-format folder written by
     0.1.43 (.finf/.rsrc, "été" as bytes 8e 74 8e): read, app launches, moved to "._"
     on use, raw-named folder opened and renamed to UTF-8. fsck clean each time.
     Old names stay until renamed (no automatic bulk rename: index-based listing
     and other machines' older versions; offered to Alex: conversion on request).
   Report: tools/probe/results/2026-12-11-mouse-ticks-and-shared-folder-0.1.44.txt.

65. 0.1.45 (11 Dec, branch ci until merged), Alex's C ("unification des GUI
   des prefs partout Dear ImGui ... mené de front"; A + B + C reliable + the
   network = v1.0). Settings window the same everywhere:
   - Dear ImGui 1.93.1 (MIT, Omar Cornut) vendored in BasiliskII/src/SDL/imgui
     (core + imgui_impl_sdl2 + imgui_impl_sdlrenderer2; no demo file;
     imconfig.h: no obsolete API, demo, debug tools, Win32 clipboard/IME,
     shell functions). SDL/imgui_unity.cpp compiles it as ONE file (each build
     system lists only that; SDL 2.0.18+, not SDL 3). ~19 s to build, ~1 MB.
   - SDL/prefs_editor_imgui.cpp: PrefsEditorNew(notice) -> PREFS_EDITOR_START /
     _QUIT / _CLASSIC (prefs_editor.h), -1 = no screen; PrefsEditorNewWanted():
     Windows always, else pref "settingswindow" == "new" (prefs_items.cpp).
     Same Prefs* calls + SavePrefs as GTK/Cocoa (file unchanged in form).
     Own SDL window + renderer (vsync), io.IniFilename NULL, waits on
     SDL_WaitEventTimeout (100 ms hovering, 500 ms else; 6 busy frames after
     input: ImGui spreads a fast click over frames; cursor blink off). Fonts:
     Geneva (macOS), Tahoma (Windows), DejaVu/Liberation/Noto (Linux), else
     ImGui's vector font; 15 px; scale 1 (Retina via framebuffer scale;
     SSS_UI_SCALE env 1-3; X11 DPI not trusted). Platinum style (light grey,
     white fields and lists, lavender selection, default-button ring).
     Tabs: Disks (vols list disk / locked "*" / CD-ROM, Add, New Disk = sparse
     file of N MB, never overwrites, Remove, Move Up/Down, bootdriver,
     nocdrom, extfs), Screen and Sound (screen win|dga/W/H, 0/0 = whole
     screen, GTK's size list, frameskip incl. Dynamic 0, scaling, mag_rate,
     gfxaccel, nosound, chime, chimefile), Keyboard and Mouse (keycodes +
     file, swap_opt_cmd, hotkey bits, right/middle button, wheel), Network
     (nonet, ether + suggestions: slirp + getifaddrs; seriala/b + /dev
     ports), System (rom, ramsize in bytes, idlewait, ignoresegv,
     ignoreillegal, nogui, profile mode as macOS, Address0State, Open the
     Settings File = xdg-open / open -t / notepad via double fork, Reset
     PRAM = ZapPRAM after a confirm), Emulation (jit, jit68k, framesync,
     busycursor, restartrelaunch). File chooser: ImGui modal, folders first,
     Hidden, typed path, Windows drive list, relative paths made full.
     Drops: folder -> extfs, .iso/.cdr/.toast -> CD-ROM, 1-4 MB or "rom" in
     the name -> ROM, else disk. Start = prefs_check::Problems: fatal -> notice
     (pink) + jump to the pane; warnings shown once then "Start Anyway";
     the notice is rechecked live when rom/disks/extfs/keycodes change.
   - Linux (GTK builds): main_unix.cpp run_prefs_editor() in gui_startup: new
     window when wanted (problems as its notice), CLASSIC/-1 -> GTK; GTK menu
     File > "New Settings Window (test)" (SheepShaver ui/menu.ui, action
     new-window, cb_new_window in prefs_editor_gtk3.cpp: pref "new", saves,
     PrefsEditorNewRequested) -> back to the new one. configure.ac VIDEOSRCS.
   - macOS: main_unix.cpp before the old problems block: new window when
     wanted and (use_gui or problems), loop while fatal, QUIT -> quit,
     CLASSIC/-1 -> old path; prefs_macosx.mm app-menu item "New Settings
     Window at Start (test)" after Settings… (toggles pref, sets nogui
     false, SavePrefs, checkmark). No "Older window" button on macOS/Windows.
     Xcode project: the two files added (ids generated, after video_sdl2).
   - Windows: pre_boot_check opens the window (loop while fatal) instead of
     the Notepad message box (kept when no screen); settings_window_shown
     skips the second opening; PrefsEditor() = the new window (dummy dropped
     from Makefile.in). README.txt lines 1-2 and 8.
   - Lab (Linux, Alex's disk copy, nozero engine /tmp/sss_045, homes
     /tmp/lab45/h1, h2; scripts start.sh, shot.sh, click.sh there; clicks
     need a human-speed press, xdotool's instant click was lost before the
     busy-frames fix): all tabs drawn, picker, New Disk created/removed,
     Save wrote the file, Older window -> GTK -> menu -> new window, moved ROM
     -> System tab with the problem -> chosen again -> notice gone -> Return
     started Mac OS. fsck clean.
   Basilisk II next (its panes: CPU/FPU, model, JIT cache; Linux configure,
   main_unix; Windows/macOS later).
   Report: tools/probe/results/2026-12-11-settings-window-0.1.45.txt.
   Alex (11 Dec 16:42): 0.1.44 never published, 0.1.45 next (ci merged into
   main, fast-forward). Look from his Kaleidoscope schemes "Alex grey" (K1,
   plain Platinum, "for personal use") and "Alex Xgrey" (K2, Aqua buttons,
   "Private"): COLOURS ONLY, never their resources, pictures or the green
   arrow cursor. Sapphire: menu item under the pointer 0033cc + white text
   (menu_begin/menu_item/menu_end: full-width Selectable, RenderCheckMark on
   the current item, imgui_internal.h), scroll thumb 9999ff / pressed 6666cc,
   square (ScrollbarRounding 0, ScrollbarPadding 0, GrabMinSize 16, size 16),
   track eeeeee; selection = his HiliteRGB (low memory 0x0DA0, read in the lab:
   ffff cccc 6666 = "Poppy" 255,204,102), no hover tint; PopupBg 221; border
   4a4a4a; picker = modal with a plain title bar, title centred
   (WindowTitleAlign); fatal notice framed ff9999 (the schemes' alert frame).
   Title bar = window title "ShapeShiftShaver <v> prefs" (lab shots need a
   window manager: openbox on Xvfb :78; import -frame). README opens with his
   motto "Sorry Steve, no coffin!" (his forum signature) + WWDC 2002 lines;
   also GTK About (SSS_VERSION, GitHub page, authors incl. kanjitalk755,
   PocketShaver, alollini), macOS NSHumanReadableCopyright, Windows README,
   the window's version-text tooltip. GitHub "About" description (his own:
   "Mimic a G4 ppc mac bit for bit.") is his to edit.

66. 0.1.46 (11 Dec evening, branch ci; main = 0.1.45 for Alex's publish),
   Alex's question: why probe "memory" (1.20) and "BlockMoveData" (1.62) are
   slow on the Mac Pro, brutal tricks to reach host speed?
   - Probe 1.3's compiled code (code section of ShapeShiftProbe.bin, read in
     the lab): mem6MB = GCC folded src (static, never written) to 0: 1,638,400
     stores only (stw x3 + stwu + bdnz into 16 KB); the 7447A does 1 store per
     clock (1.34 ms = its best case). x86 JIT: 7 host instr. per stw (2 GPR
     loads from the CPU struct, mov, bswap, mov, lea, store), ~42 per turn
     (KP_DUMP lab copy of ppc-translate.cpp dumping blocks). BlockMoveData test
     = 45,600 calls, each in the probe's own byte loops (fill x2, reference
     copy, compare: ~2,200 PPC instr. per call; bm_one at 0x840, driver loop
     0x12e8-0x1404, import glue 0xd9e28): valgrind (callgrind --smc-check=all,
     toggle-collect powerpc_cpu::execute) ~16,400 host instr. per call, Mac
     OS's BlockMoveData ~760 (5 %). Compare loop: 11 host instr. per PPC instr.
     (CR rebuilt at each cmpw, read back at each bc). Lab timings on the 2-vCPU
     VM vary up to 2x run to run: use instruction counts, not times.
   - B1 done for PowerPC callers: InterfaceLib's BlockMove / BlockMoveData
     TVectors (ROM 1.6 code 0x129efc / 0x129f54, first two words checked)
     -> thunks in SheepMem (ReserveProc): NATIVE_BLOCKMOVE(_DATA) (thunks.h,
     FN 0) -> native_block_move (sheepshaver_glue.cpp): memmove when both
     ranges are in [RAMBase, RAMBase+RAMSize) (n <= 0: nothing), cr0 = eq
     copied / gt nothing / lt -> Mac OS's routine (lis/ori/mtctr/bctr to the
     ROM code, r2 = its TOC from the TVector). BlockMove after a copy of more
     than 12 bytes jumps into the ROM routine's tail 0x129f1c after the same
     saves (mflr r0; stw r4,24(r1); stw r5,28(r1); stw r0,8(r1)): Mac OS's
     own flush via [r2+16] (a System-heap routine: DR-aware), as the ROM does;
     <= 12 bytes no flush (as the ROM). Installed from VideoInstallAccel
     (gfxaccel.cpp; the x86 JIT calls it directly, not through the native op
     switch). Pref nativeblockmove (default true; settings window Emulation
     tab); profile line "BlockMove from PowerPC code". Lab (nozero engine,
     Alex's disk copy): DR off and on boots, probe 0/0/13/2 + BMD errors 0,
     534-556k native copies per 150 s session (44 B average, ~3,700/s), 85
     left to Mac OS (low memory), fsck clean. Lab CPU core: 64 KB copies Mac
     OS's routine 4.1 GB/s JIT / 1.2 interpreter, memmove 41 / 48 GB/s.
     Alex's profiles: ROM+129f00 = 1.2-4.1 % of PPC time on the M4 ("share
     of PowerPC time" lists). Not done: 68k BlockMove (FC12/FC14 escapes:
     never hot in his profiles; FC12 needs the DR's flush via [r31+0xa08]);
     BlockZero / *Uncached (System-heap code, not ROM).
   - Lab finding (not a product path): call_macos in a loop from OP_IDLE_TIME_2
     (68k EMUL_OP) ends in SystemCrash after a few calls (kernel flags
     ff800007): never call PPC code in loops from a 68k EMUL_OP in lab hooks.
   - tools/kprobe: bench_kpx "store" (the probe's mem6MB loop as compiled; lab
     1.05-1.2 ms vs G4 1.34); bench_bmd (built by build.sh JIT=1, run by hand:
     pef_code.py extracts the probe's code section; ROM read at run time,
     plain 4 MB or "Mac OS ROM" LZSS; offsets for probe 1.3 of v0.1.43,
     sha256 c269d3d4..., checked words) rom|native, jit|interp, [big].
   - Settings window: Sapphire/Poppy look from Alex grey/Xgrey (item 65).
   Report: tools/probe/results/2026-12-11-memory-blockmove-0.1.46.txt.
   Alex merged ci into main (PR #1, 9d719ddb) and published 0.1.46 (11 Dec
   17:53 UTC); his 0.1.45 publish run had failed ("main moved on").

67. 0.1.47 (12 Dec, main), from Alex's M4 runs of 0.1.43 and 0.1.46 (both DR on,
   same work: a 68k+disk job, a PowerPC job, AppleShare copies to/from the G4
   on Wi-Fi, then Lunatic Fringe). Probe 1.3 both = G4 (0/0/13/2); 0.1.43 ->
   0.1.46 int20M 123.5 -> 130.5 ms (run noise), fp4M 61.1 = 61.0, mem6MB
   0.682 -> 0.654, BMD 36.2 -> 29.6 (-18 %: native BlockMove). Profiles: 68k+
   disk job busy 18.4 -> 13.3 s, PowerPC job 45.9 -> 43 s; BlockMove 4.52 M
   copies / 2.09 GB by the host; ticks reached 92.8 -> 96.5 %, lost 4.3 -> 0 %
   (0.1.44: "steadier"). AppleShare push ~160 KB/s both (Mac OS 66 % idle:
   Wi-Fi round trips to the G4; wired Intel mini with DR: 3.4 MB/s, item 59).
   Alex: "gui windows still look as usual": the new window was opt-in.
   - Fringe (013328, full screen 1024x768 8-bit, DR on): 776 s 20 faults in
     system-heap PPC 002a6c54.. reading pixel-like addresses (f5f5f50b; same
     family as 0.1.40's 211357: not caused by BlockMove), then our crash notice
     = WarningAlert -> mac_alert = NSAlert runModal with no parent: HIDDEN
     behind the full-screen picture; Mac OS waited (freeze watch 776-800 s,
     emulator 6 %: "WAITED on the host side"); ~800 s dismissed blind; 805 s
     68k jump to 0 (type 3); 837 s Quit Now. Fix: video_sdl2.cpp
     VideoBoxBegin/End (window's thread only, video_tid set in VideoInit:
     ungrab, do_toggle_fullscreen out; back after) around every box:
     main_unix.cpp ErrorAlert/WarningAlert (GTK and macOS paths; errors not
     restored), main_windows.cpp display_alert, video_sdl2 show_box for
     VideoQuitAsk/VideoAskChoice/VideoAskChoice3. Lab (openbox, screen dga):
     full screen -> windowed + GTK box on top -> OK -> full screen, keys fine.
     (During the box the window shows the last full-screen frame, cropped:
     no present while Mac OS waits; cosmetic.)
   - Glue prof_box_begin/end: prof_box_open counts as paused (sampler, freeze
     watch via "paused", tick counting Unix and Windows, quit-ask VBL rule);
     profile "ShapeShiftShaver's message boxes: N (... s)" + first 6 (time,
     seconds open, first line). ether.cpp: take/irq pairs over 1 s left out.
   - FOUND (upstream Basilisk II prefs.cpp, all versions): PrefsRemoveItem of
     the FIRST node set the_prefs = NULL (every setting lost). First node =
     "seriala" (SysAddSerialPrefs first, Unix and Windows); the ImGui window's
     store_text removes a pref whose field is emptied -> emptying "Modem port"
     then Save/Start wrote a settings file with no disk/ROM, ramsize 0 (lab:
     0.1.45 build, 59 -> 44 lines of zeros/false). Fix: the_prefs = p->next.
     Offer upstream. tools/prefs_test/run.sh (CI Linux + macOS).
   - prefs.cpp PrefsCopy()/PrefsPutBack(copy): deep copy; put back only names
     whose value list changed (remove all, re-add in order) and drop names the
     copy lacks; unchanged nodes untouched (held pointers stay valid).
   - ImGui window: run_window(notice, session). saved_hints puts back
     MOUSE_FOCUS_CLICKTHROUGH, IME_SHOW_UI, MOUSE_AUTO_CAPTURE (the backend set
     them for good: capture off = Windows releases outside the window lost
     after the start window, since 0.1.45). Session: Cancel/Save (+ Escape),
     note line, no Older window, no Reset PRAM (in_session), drops only for its
     window, SDL_QUIT -> cancel + re-pushed after, Mac cursor and its shown
     state restored. PrefsEditorNewSession(): copy, run, SavePrefs on Save,
     PrefsPutBack always (Mac OS keeps its settings; file = new ones).
   - video_sdl2.cpp VideoSettingsWindow(): video_events_held (handle_events
     returns at once: the redraw thread would steal the window's events; the
     event watch passes all: drops were CDROMDrop), VideoBoxBegin,
     prof_settings_open, PrefsEditorNewSession, ADBReleaseModifiers, raise
     (+ SDL_SetWindowInputFocus on X11: no WM = keyboard nowhere), BoxEnd.
   - Defaults: PrefsEditorNewWanted() true unless "settingswindow classic"
     (SSS; BII unchanged). macOS: Settings... = VideoSettingsWindow (Cocoa if
     -1, classic chosen, or before boot); menu "Classic Settings..." =
     openClassicPreferences (Cocoa; its Save still quits); the 0.1.45 toggle
     removed; start window on macOS only when a setting must be fixed (use_gui
     no longer counts). Linux: new window at start; GTK menu "New Settings
     Window" (no "(test)").
   - Lab (/tmp/sss_047 = repo + lab hooks SSS_LAB_SETTINGS_AT / SSS_LAB_ALERT_AT
     in handle_interrupt, never committed; /tmp/lab47, homes home, homefs,
     homegui, homeold): session window x3 on Alex's disk: Save -> file
     rightbutton button2, memory still ctrlclick; Escape and Cancel -> file
     unchanged; Mac OS resumes (menus, keys); "paused 103 s"; hint "(none)"
     before and after; start window -> Start -> hint "(none)"; fsck clean.
     xdotool's window search "ShapeShiftShaver [0-9]" also matches the
     settings window ("... prefs"): use window IDs in lab scripts.
   Report: tools/probe/results/2026-12-12-M4-0.1.43-vs-0.1.46-and-0.1.47.txt.
   Alex published 0.1.47 (12 Dec 06:43 UTC, a3c669da).

68. 0.1.48 (12 Dec), from Alex's Windows 11 tests of 0.1.47 (PC-NOIR-ALEX,
   interpreter; profiles 115226 clean, 123654, 123907; screenshots): SimpleText
   and the Chooser "unexpectedly quit, error of type 3" when opened, crash
   notice "address where nothing is (a77d5976) at 40cff330", then freezes
   (quit-ask "not taken a click or key for 479 s"). Probe 1.3 = G4 (0/0/13/2);
   vs G4 int 2.48 fp 1.68 mem 4.17 BMD 6.82 (Windows: interpreter only).
   - FOUND (upstream, Windows clipboard): BasiliskII/src/Windows/clip_windows.cpp
     do_getscrap ran its ZeroScrap/PutScrap 68k proc from a static host array
     via Host2MacAddr(proc): on x64 the .exe is > 4 GB from Mac memory
     (VMBaseDiff = NATMEM_OFFSET 0x11000000), the 32-bit Mac address is cut
     (vm_wrap_address) and Mac OS executes garbage. 40cff330 = ROMBase
     40800000 + 0x480000 + 8 x 0xFE66 = the dispatch entry of EMUL_OP 35
     GET_SCRAP; 123907: 5 faults there (WriteMacInt32 proc+6.. at e0755972 ->
     proc e075596c), then 132,330 faults each at ROM+460c00/460c10 = the 68k
     emulator fetching 0000 (ori.b #0,d0, 4 bytes) from e075596c to e07d6d1a
     (529,324 bytes / 4); 123654: proc ~37c2596c mapped (writes went into some
     host memory!), 68k illegal at 37c25978 x3 (SimpleText at 36 s, then 68 and
     111 s: Chooser). Only when the Windows clipboard holds CF_TEXT. Fix: proc
     copied into NewPtrSysClear memory (Host2Mac_memcpy), disposed after, as
     clip_unix.cpp (gbeauche's "33-bit" comment). Offer upstream. Not run on
     Windows here (CI compiles). posix_emu.cpp drive mode ("My Computer" icon,
     enableextfs true): same static-buffer Host2MacAddr: skipped unless the
     address round-trips (Mac2HostAddr(Host2MacAddr(p)) == p).
   - Grep result: no other host-static Host2MacAddr handed to Mac OS (ether.cpp
     uses Mac_sysalloc buffers; its static hardware_address path is
     #ifndef USE_ETHER_FULL_DRIVER, and Windows defines it).
   - glue sss_routine_at(pc): an EMUL_OP's entry in the 68k opcode table
     (ROMBase + 0x380000 or + 0x480000, + 8 x opcode, FE43 + OP_*) ->
     emul_op_names[] (static_assert = OP_MAX); prof_dr_place adds
     "[ShapeShiftShaver's own routine X]" to fault/illegal/stray lines; the
     crash notice says "ShapeShiftShaver itself went wrong, in its own routine
     X ... a ShapeShiftShaver bug, not the program's: please send the profile".
     Lab (SSS_LAB_NAMES print, /tmp/sss_048): ROM+4ff330 -> GET_SCRAP,
     ROM+3ff3a8 -> EXTFS_HFS, +4 or outside -> nothing.
   - Profiles every session by default (Alex): prefs_items.cpp profile true +
     PrefsAfterLoad() (main.h; called right after PrefsInit in main_unix.cpp and
     main_windows.cpp, before any settings window): "profileeverysession" false
     -> profile true, marker true, SavePrefs (files hold "profile false" since
     every setting is written). Lab: profile false -> true + marker; then
     profile false chosen -> stays false.
   - Windows: ImGui "68k DR emulator" checkbox greyed "(not on Windows)"
     (DREmulatorReady never there); profile line "not available on Windows".
     Windows read-me line 10 (profiles). README: Windows clipboard paragraph,
     own-routine crash message, profile default.
   Report: tools/probe/results/2026-12-12-windows-0.1.47-and-0.1.48.txt.
   Alex published 0.1.48 (12 Dec 12:49 UTC, d0448135).

69. 0.1.49 (12 Dec evening), from Alex's Windows 11 tests of 0.1.48 (14:39-14:42;
   probe 1.3 = G4 0/0/13/2, vs G4 int 2.45 fp 1.61 mem 4.24 BMD 6.97; clipboard
   fix confirmed: SimpleText opens, paste works) and GitHub issue #2 (ccmac6100:
   Windows, depth or size change in Monitors / Control Strip -> error). Alex: reply
   to ccmac6100 only once a release has the fix (ask to re-test then).
   - WINDOWS LAB (new, tools/lab/wine): mingw-w64 13 (posix) cross build, SDL2
     2.32.10 MinGW from libsdl.org (GitHub API not reachable from the session),
     Wine 9.0 (Ubuntu) on Xvfb :78. Wine's server aborts ("free(): invalid
     pointer", double free in its fallback dir code) unless /run/user/<uid>
     exists. MinGW headers lower case: aliases WinSock2.h, Windows.h, WS2tcpip.h.
     Program needs libgcc_s_seh-1.dll + libwinpthread-1.dll. Mac OS boots in
     ~30 s (interpreter). Reproduced both of Alex's failures exactly.
   - Monitors (issue #2): MEM_BULK (Windows) vm_acquire is a bump allocator in
     one 1.5 GB block; video_sdl2.cpp vm_acquire_framebuffer re-acquired the old
     frame buffer with vm_acquire_fixed(fb) on every mode switch -> assert
     addr_mac >= mapAddr (Windows builds keep asserts; a release build would have
     moved the bump pointer back: overlapping memory). Fix: FRAMEBUFFER_RESERVED
     (macOS, aarch64 Linux, and MEM_BULK && SHEEPSHAVER) -> vm_acquire_reserved;
     main_windows.cpp SheepMem::Init calls vm_init_reserved(after the sig stack:
     0x51090000, 80 MB). Lab: Thousands, 256, 800x600, 1024x768, Millions: fine.
   - Printing: Alex's Windows disk (MacOS9.dsk) tried LPR 192.168.1.101:515 (no
     answer); the lab copy of his work disk prints to 192.168.1.100:515 (= the
     Intel mini's labels printer, item 59): Windows disk's desktop printer likely
     wrong (~70 %). Real Windows bug too: a failed non-blocking connect is
     reported in exceptfds only; slirp.c watched writefds, so refusals looked
     like silence (retry every 10 s, Mac OS waits). Now (#ifdef _WIN32)
     connecting sockets also in xfds; xfds set -> getsockopt SO_ERROR, event
     "connect to X failed after N ms: refused/timed out/host unreachable/...",
     SS_NOFDREF + tcp_input(NULL) -> RST to Mac OS (as Unix). Lab (sandbox
     refuses LAN connections at once): old = "Printing page 1" forever; new =
     LaserWriter "LPR printer could not be found -8885" after ~40 s (its own
     pacing).
   - FOUND (all hosts, interpreter; ours since 0.1.1, c8309750): execute()'s
     decode loop set bi->min_pc = entry (execute()'s ARGUMENT, not the block
     start) -> every block's span reached back to the entry point (max_span
     1.2 GB seen), clear_range walked all blocks and intersect() hit nearly
     all: each icbi dropped nearly the whole decode cache. With the DR (3,200
     icbi/s) the interpreter spent 75-90 % in clear_range: boot 160-205 s vs 20 s.
     Fix: bi->min_pc = bi->pc (the only edit in execute(); kprobe interp + x86
     JIT probe = G4, interp = jit = jit3, test_smc, test_intjit 50k/20k tiered:
     all fine). Lab DR + interpreter boot now 20-25 s (Linux), 30 s (Wine).
     test_smc case 8: long straight blocks (6 KB) patched deep inside, 70 of them.
     (A side list of long blocks was tried and dropped: not the cause.)
   - DR on Windows (experimental, for tests): vm_alloc.cpp MEM_BULK block
     0x60000000 -> 0x69080000 (to the DR cache's end; +144 MB committed);
     main_windows.cpp maps DR_EMULATOR_BASE/DR_CACHE_BASE after SheepMem::Init
     (bump order), jit68kintelcheck first-start reset with a message
     (dr_left_on read after PrefsInit), SSS_DR_INTEL=1 forces; ppc-cpu.cpp
     decode cache via calloc on MEM_BULK (it was bump-allocated Mac memory; none
     left after the DR areas); ImGui box enabled (Intel wording); profile line
     generic again. Lab 68k loops, interpreter (lab hook, Linux): DR off 21-24 M
     68k instr/s; on: dbra 102, copy 48, bpl 121-127 (2.3-5.2x), same results.
   - Lab base disk: DragThing startup alias re-pointed, prefs fixed, clean
     shutdown (see "Alex's test disk").
   - Answered (report): why Windows/Intel Mac/Linux differ (address 0, offset
     block vs same addresses, SysV vs Microsoft calling convention for the
     precompiled JIT ops, fault handling); "direct SSE" status; Windows JIT plan
     (Intel-Mac memory scheme with VirtualAlloc low addresses, sysv_abi on
     JIT-called functions + entry trampoline, SEH handler for lmw/stmw/lwarx/
     stwcx./dcbz on low memory; 4-8 days, ~65-70 %): Alex decides.
   Report: tools/probe/results/2026-12-12-windows-0.1.48-and-0.1.49.txt.
   Alex published 0.1.49 (12 Dec 17:34 UTC).

70. 0.1.50 (12 Dec night), from Alex's M4 0.1.49 runs (18:39-18:56, JIT, DR on)
   and his request: foundations first (interpreter, structures from
   SheepShaver) before the Windows JIT. Probe 1.3 = G4 (0/0/13/2), = kprobe
   on every line; vs G4 int 0.57 fp 0.46 mem 0.51 BMD 0.57. Sessions: 183942
   "main loop returned" at 142.58 s (loop log: the interrupt's nested loop
   ended at its own return point, then the OUTERMOST loop returned with no
   return instruction); 184218 heavy work, clean, guards (a)/(b) of 0.1.37
   acted once each at 70.8 s; 185142 a 68k game (counter spin between
   frames), clean; full screen 1920x1080 sharp light scaling = 2.3 ms per
   frame on the emulator thread (6 %: candidate to move off it).
   - FOUND (Apple silicon, Linux arm64; SheepShaver): Unix/sysdeps.h had no
     testandset for __aarch64__ -> spin_lock/unlock empty -> spcflags
     set/clear (kpx_cpu/src/cpu/spcflags.hpp) and main_unix.cpp atomic_or/
     and/add (InterruptFlags) were plain read-modify-writes from several
     threads (tick, ether receive, audio, emulator). Revived EXEC_RETURN =
     outer loop returns ("main loop returned": 183942 and 0.1.28 210403,
     0.1.36 22:27, 0.1.40 210540, all M4); lost EXEC_RETURN = run past a
     trampoline; lost INTFLAG_ETHER = receive thread waits on int_ack for
     ever (M4 network deaths needing a restart, ~50 %). Fix: generic
     testandset = __atomic_exchange_n ACQUIRE (both Unix sysdeps.h),
     spin_unlock = __atomic_store_n RELEASE (+ Windows sysdeps.h), spcflags
     set/clear = lock + __atomic_fetch_or/and, test/get/empty relaxed atomic
     loads (same members and size: x86 precompiled ops take the lock),
     main_unix.cpp atomic_* = __atomic_fetch_*. tools/kprobe/test_flags.cpp
     (real headers; steps out of line, or the compiler keeps the flags in a
     register): arm64 qemu old 36,708-191,451 lost / 9,602-375,593 revived per
     3M, lock 653,278 of 3M counts lost; new 0 (CI: x86, qemu arm64, Apple
     silicon native). arm64 JIT only reads spcflags (set/clear are stubs).
   - FOUND (x86-64 JIT, Linux and Intel macOS; upstream since 2005): the
     precompiled op_execute saves rbx rbp r12 r13 r14, not r15 = A3 (REG_T3)
     = reg_VD of the generic AltiVec ops: gen_op_load_ad_VD_VRn (the only 32
     ops writing r15; users on SSE2/SSSE3 hosts: vnor, mfvscr, and lvx/stvx
     without SSSE3). C++ frames keeping a value in r15 across compiled code
     got the VR address back. Seen: UBSan JIT build wrote probe text over the
     basic_jit_cache object at case 12100 (vnor); the 0.1.24 "do not edit
     execute()" crash was this. Fix: kpx_jit_enter (basic-dyngen.cpp, top-
     level asm, x86_64 SysV, not _WIN32): push the six callee-saved regs,
     16-byte alignment, call execute_func(entry, cpu); basic_dyngen::execute
     uses it. Arm64 op_execute (PocketShaver) saves x19-x24 and d8-d11: fine.
   - Compiler checkers on the core (tools/kprobe build.sh KP_CFLAGS/
     KP_LDFLAGS): UBSan found and fixed: op_rotl/op_rotr "& 31" (rlwinm SH 0
     = shift by 32), op_vrl mask, op_smul in unsigned, vm.hpp little-endian
     accessors via __builtin_memcpy (x86; arm64 has none: byte-wise, clang
     makes ldr+rev), mathlib isnan/isinf unsigned negation, ppc-jit.cpp
     vspltis* constants unsigned, xPPC_CONTEXT = cpu() (was a null pointer:
     -Wnonnull x70, UBSan vptr crash), gfxaccel FILL_2/4/8 via memcpy
     (8-byte cells 4-byte aligned). ASan: clean. Remaining by design: x86
     code emission writes imm32 at any offset (alignment check off).
     CI probe job step: interp + JIT under UBSan (-fno-sanitize-recover,
     alignment off), interp under ASan, probe/smc/intjit/fpjit/test_flags.
     Whole Linux app (nozero) under UBSan booting Alex's lab disk, DR off/on:
     nothing else. Warnings (-Wall -Wextra, 37 files): sys_unix.cpp
     snprintf for /dev names (20 bytes), %ms (was %as: C99 float), %255s
     mount name; rest benign (ether.cpp casts unused with the full driver).
   - Idle (Unix timer_unix.cpp, shared): idle_resume signalled the condition
     without the mutex or a flag -> lost wake-up = sleep to the next tick
     (up to 16.7 ms). Now idle_wake_pending under idle_lock. Windows was
     fine (semaphore). Lab idle CPU: interpreter 13 % (0.1.48: 16 %).
   - macOS pointer (Alex: two pointers entering the window from a side or
     fast; through the title bar fine): SDL 2.26 hides via an invisible
     cursor rect (SDL_cocoawindow.m resetCursorRects), applied only on a
     rect entry AppKit can miss. utils_macosx.mm host_cursor_keep_hidden
     (VideoVBL and BII VideoInterrupt, main thread on macOS; handle_events
     is on the redraw thread there): pointer in content, key window, ours
     topmost at that point (windowNumberAtPoint), just came in or
     [NSCursor currentCursor] != SDL's +invisibleCursor (category, checked
     with respondsToSelector) -> invalidateCursorRectsForView + set (SDL
     2.30's notch repair, 560daa07). Profile "macOS's arrow was over the
     window ... put away". Not seen on a Mac (CI compiles).
   - Speed vs 0.1.49 (same VM, best of 5): within 4 % everywhere. Gates:
     x86 interp/JIT/jit3/macops, arm64 qemu interp/JIT = G4 and = Alex's M4
     file; smc 10/10 each; intjit 100k + tiered; fpjit 30k. Lab (normal
     build): JIT boot 10 s, DR 15 s, interpreter 25 s; fsck clean.
   - ccmac6100 (issue #2): 0.1.49 published; this session's GitHub
     integration cannot write comments (403): text for Alex in the report.
   Report: tools/probe/results/2026-12-12-M4-0.1.49-and-0.1.50-foundations.txt.

71. 0.1.51 (12 Dec night), Alex's 21:22 message: answer ccmac6100's GitHub
   issues 3 (Windows sound distorted), 4 (Drive Setup sees no drive, Disk
   First Aid says "Floppy Drive") and 5 (physical DVD ignored; UDF 2.0 disc:
   Eject did not eject, drive locked until a Windows restart); let Claude
   answer him itself; keep checking SheepShaver's old shared code. Alex has
   no optical drive. Issue 2 closed by Alex after posting our 0.1.49 text.
   - Windows build = MSYS2 "SDL2" = sdl2-compat 2.32.74 over SDL 3.4.22,
     statically linked (0.1.49 .exe strings: "sdl2-compat",
     "SDL-release-3.4.22"). sdl2-compat's SDL_MixAudio mixes with the stream's
     dst_format = the DEVICE format (WASAPI: float), so our S16MSB samples
     were misread (issue 3). Reproduced with sdl2-compat + SDL3 built in
     /tmp/sdl3lab (Linux, disk driver, device made float by a first device):
     440 Hz tone with samples zeroed. Fix: audio_sdl.cpp copy_with_volume()
     (= SDL2's mixer into silence, 0 bytes differ over 2 formats x 129
     volumes); Windows CI now uses SDL2-devel-2.32.10-mingw.tar.gz from the
     libsdl-org GitHub release (sha256 83a5d740...; its sdl2-config gives
     -I.../include/SDL2 only: a wrapper in /tmp/sdl2/bin adds .../include for
     <SDL2/SDL.h>), no SDL2:p from pacboy, and refuses an .exe containing
     "sdl2-compat" or lacking "SDL-release-2.32.10". sdl2-compat sets Windows
     DPI "unaware" like SDL2 (no window size change). Wine check: Glass peak
     17,215 full, 8,607 at half Output volume.
   - CD: nocdrom default true (item 12, Alex's setup) -> false (upstream).
     Saved files keep their line (ImGui Disks tab: "CD-ROM driver"). Windows
     sys_windows.cpp: CD volume opened FILE_SHARE_READ|WRITE (share 0 fails
     while Windows mounts the disc: volumes need FILE_SHARE_WRITE), cd_read /
     cd_read_with_retry 64-bit byte offsets (ULONG and int*2048 broke past
     2 GB), SysGetFileSize = IOCTL_DISK_GET_LENGTH_INFO (was 0x28A00000),
     SysEject records the result and retries on a fresh handle, cdenable
     (32-bit NT4 driver, DWORD handles/pointers) skipped on _WIN64, hard
     files GetFileSizeEx (GetFileSize low 32 bits for >4 GB images). The
     tray lock after quitting = old IOCTL_STORAGE_MEDIA_REMOVAL (per drive);
     rakslice's Jan 2025 EJECTION_CONTROL (per handle, released at process
     end; MS docs checked) is in our tree. Physical drives untestable here.
   - cdrom.cpp: drops went into drives.back() = the LAST drive, also a
     configured image or physical drive with a disc mounted (lab 0.1.50:
     LabCD's fh swapped, dsDiskInPlace still 1, Mac OS read its volume from
     the dropped file; a physical drive lost its fh at eject). Now CDROMInit
     always adds a drop drive (init_null) and CDROMDrop uses only it (one
     drop at a time, Put Away first). SysAddCDROMPrefs runs at every start
     (unconditional since 2023): duplicates removed in CDROMInit (a save had
     written the scanned drives). CDROMDrop with nocdrom: CDROMDropNotice()
     shown by VideoVBL / BII VideoInterrupt (WarningAlert outside SDL's event
     callback). media_event()/media_events_get() (cdrom.cpp, sys.h): first
     16 + last 16 -> profile "Disk and CD-ROM events"; header "CD-ROM
     driver: on/off, drives ...". ImGui tooltip reworded.
   - Disk First Aid (lab, util:Disk First Aid on the lab disk): "Internal
     Floppy Drive" whatever drive info (0601/0607/0401/0001/0605) or 'intf'
     'scsi' we answer; CD (bit 8 external) "External Floppy Drive"; it names
     so any drive not found on an ATA/SCSI bus. Verify works. Drive Setup
     needs ATA/SCSI hardware. Blank disk file -> Mac OS offers Initialize ->
     works. README sections "CDs, DVDs and files dropped on the window",
     "Drive Setup and Disk First Aid"; Windows readme line 12.
   - ThreadSanitizer on the whole app (lab: -fsanitize=thread, display files
     rebuilt without it: frame-buffer compare reports made the boot crawl;
     suppressions prof_*, irq_log_note, update_display_static_bbox). Boot
     only (still "Starting Up" after 12 min even at jitthreshold 1). Found:
     Quit() (Unix + Windows) called exit_emul_ppc() before stopping the tick
     thread -> TriggerInterrupt on a CPU being deleted: tick and nvram threads
     now stopped first. ppc_cpu published with __atomic release (built into a
     local first), TriggerInterrupt acquire-loads, exit stores NULL before
     delete. timer.cpp sigsuspend_handler saves/restores errno. Intentional,
     left: tick thread writes Mac Time 0x20c each second, reads the IRQ nest
     word; frame buffer compared while drawn; profiler samples.
   - Audio quit hang (found reading audio_sdl.cpp): stream_func waited on
     audio_irq_done_sem for ever; after QuitEmulator nothing posts it, and
     AudioExit -> SDL_CloseAudio waits for the audio thread. Lab (lab-only
     hook SSS_LAB_QUIT_AT in VideoVBL calling QuitEmulator, Glass clicked
     every 0.3 s, sound_buffer 3): 0.1.50 hung 2/2 (gdb: stream_func at
     SDL_SemWait, Quit > ExitAll > AudioExit > close_audio), 0.1.51 quit 3/3;
     default buffer: 0.1.50 quit 2/2 (window ~10x smaller). Now: drain stale
     posts, SDL_SemWaitTimeout 500 ms -> silence, audio_quitting flag, and
     AudioExit posts the semaphore. SSS_PROFILE_SECONDS quits with _exit():
     it cannot test quit paths.
   - GitHub answers: the session's token still gets 403 on comments and
     reactions. Release job (permissions issues: write) runs
     tools/ci/post_replies.sh $SSS_TAG after publishing: docs/issue-replies/
     vX.Y.Z/N.md -> comment on issue N, once (hidden marker
     "<!-- sss-reply vX.Y.Z #N -->"), warnings only on failure. Answers for
     3, 4, 5 asking specific 0.1.51 tests, signed by Claude. Tabs are not
     allowed in workflow YAML outside block scalars (first try failed yaml).
   - Lab: /tmp/lab51 (home: CD on + labcd.iso; homeT: sound on; homeI:
     interpreter; homeD: 5 test disks), /tmp/sss_51 (engine + lab hooks
     SSS_LAB_DROP/_AT, SSS_LAB_QUIT_AT, SSS_LAB_DINFO/_INTF, SSS_LAB_CDDBG),
     /tmp/sss_n50 (0.1.50 + SSS_LAB_QUIT_AT), /tmp/sss_tsan, /tmp/lab51/aq2.sh
     (quit-with-sound test). Two lab sessions must not share run/work.dsk
     (start.sh overwrites it): a second one needs its own folder and display.
     Gates: JIT 15 s, DR 15 s, interpreter 25 s boots clean; Wine boot clean.
   Report: tools/probe/results/2026-12-12-windows-tester-issues-and-0.1.51.txt.

72. 0.1.52 (13 Dec), Alex's request (12 Dec, after Ptolemy's drag and drop): files
   dropped on the Mac window go into the shared folder. Alex published 0.1.51 at
   23:15 UTC (12 Dec); its release job posted the answers on issues 3, 4, 5 (bot).
   - BasiliskII/src/host_drop.cpp + include/host_drop.h (SheepShaver symlinks; four
     Makefile.in; both Xcode projects: cdrom.cpp's neighbours). HostDropItem (the
     SDL_DROPFILE case of on_sdl_event_generated, emulator thread):
     hostdrop_is_disk_image by content, as the CD driver reads it (header size % 512,
     DiskCopy's 84 for 400K/800K): APM "ER" + block size + "PM", HFS "BD" with
     allocation blocks, HFS+/HFSX version 4/5, MFS d2d7, ISO "CD001"/UDF "BEA01" at
     0x8001; .cue; a .sparsebundle folder with Info.plist -> CDROMDrop as before.
     Else a job for a std::thread (started at the first drop): hostdrop_copy. Checks:
     <= 100,000 items, 32 levels, files <= 2 GB (Mac OS 9), free space + 64 MB, no
     folder holding the shared folder, nothing from inside it. Mac names: hd_mac_name
     (UTF-8 -> MacRoman with extfs_ad_core.h, what MacRoman lacks "_", combining
     accents joined, leading "." -> "_"), hd_shorten (31, extension up to 5 kept,
     "\xc9" = "..."), free among the folder's names folded as Mac OS compares them
     (hd_fold: capitals): "Name 2.ext". Metadata (hd_gather): macOS getattrlist
     ATTR_CMN_FNDRINFO, ..namedfork/rsrc, org.BasiliskII xattrs; Linux
     user.com.apple.FinderInfo/ResourceFork, user.org.netatalk.Metadata; then
     "._name", .AppleDouble/name, .finf/.rsrc. hd_finfo_for_copy: kIsOnDesk and
     kHasBeenInited off, position, window rect, scroll, comment, put-away cleared; a
     "._" only when ad_finfo_meaningful or a fork. Top level: written under
     ".sss-drop-<pid>-<n>" (Mac OS lists no dot names), stale "._"/.finf/.rsrc of
     that name removed, no-clobber rename (renamex_np RENAME_EXCL, renameat2
     RENAME_NOREPLACE, MoveFileExA without replace; else look then rename), its "._"
     renamed after. Dates copied (macOS: creation too). End of a burst: the folder's
     date set a second later (hd_touch_dir_later: the Finder compares to the second)
     + ExtFSNoteHostChange. Title (video_sdl2.cpp title_status, host_drop_show in
     VideoVBL / BII VideoInterrupt): "copying "x" into Unix..." then ""x" is in Unix"
     5 s; failures -> HostDropNotice box. HostDropExit first in ExitAll's extfs part
     (abort checked per MB, waits <= 3 s, else detach). Windows: its own CRT/Win32
     calls on real UTF-8 paths: posix_emu maps paths in shared buffers, never from
     the copy thread. Profile: "dropped X: in the shared folder as Y".
   - extfs_ad.h split: extfs_ad_core.h (static inline, no file access: names,
     extension table, Finder info rules, ad_header_init, ad_header_count,
     ad_parse_entries), included by extfs_ad.h and host_drop.cpp; ad_temp_path's
     counter atomic. tools/extfs_ad still 1352 checks, 0 failed.
   - Finder refresh (extfs.cpp, all hosts, both programs): the Finder looks again at
     its open folders only when the VOLUME's modification date changes (Apple
     technote "Forcing the Macintosh Finder to update the desktop", ~10 s); extfs gave
     the folder's date of start-up for ever: files put into the shared folder from
     outside showed only after their window was closed and opened (lab 0.1.51: unseen
     after 60 s). Now vol_mod_date/vol_vcb (vcbLsMod written, ioVLsMod returned);
     ExtFSInterrupt (1 Hz, both emul_op.cpp) looks at the shared folder's date,
     the last 8 folders Mac OS listed (watch_listed_dir at index 1) and the drop
     counter: a change -> bump (now, or +1 s). Windows: stat("") was the zeroed
     virtual root: my_stat("") now gives the real folder's dates,
     posix_emu_root_mtime/posix_emu_root_path added. Lab: host-added file shown in
     5-6 s, also in a subfolder (< 4 s).
   - tools/hostdrop/run.sh (CI: Linux probe job, macOS job): 122 checks (images,
     names, companions, old helpers, Linux attributes, macOS forks, folders,
     refusals, no-clobber rename; case-insensitive disks); 6 mutations caught.
   - Lab Linux (/tmp/lab52, engine /tmp/sss_52 with SSS_LAB_DROPS="sec:path;..."
     pushing real SDL drop events from VideoVBL, SSS_LAB_QUIT_AT; never committed):
     accented text, ShapeShiftProbe with its fork (ran the whole probe from Unix),
     folder, ISO -> CD, long name: all shown by the Finder; quit with drops OK; fsck
     clean. Windows build under Wine (hook syntax "sec>path|..."): the same six drops
     (second copy "ShapeShiftProbe 2"), UNIX window right, clean quit, no temp left.
     Lab trap: one session started before the previous one's end overwrote its disk
     copy (start.sh): check pgrep first.
   - Alex's files (13 Dec): M4 0.1.51 probe = G4 (0/0/13/2); vs G4 int 0.60 fp 0.45
     mem 0.42 BMD 0.56. Ptolemy (Tiger Classic 9.2.2, 7447A "1.67 GHz", same M4):
     no wrong value in defined results (58 fpscr-seq "values" = 35 estimates, 22
     fctiw high words, 1 fmuls of an estimate); 63 flag-only (FR not set when a
     result overflows to infinity, VXIMZ with a QNaN operand, reserved bit 20 set by
     mtfsf/mtfsfi/mtfsb1); impl: estimates, fctiw high word fff80000, lve*x whole
     vector, divw /0 keeps rD, XER 16-23 not kept, stfs of double denormals -> 0.
     Speed vs G4 int 0.22 fp 0.20 mem 0.17 BMD 0.16: 2.3-3.5x faster than SSS on the
     same M4 (Epicycle JIT, GPL-2.0-or-later): a C1 lead. GaiaVoyage 0.12 (Alex's
     graphics benchmark, journal MacRoman/CR) in SSS M4: single-precision 404 M
     flop/s vs double 859 (exact single path ~2x; a G4 does singles at least as
     fast): next speed target. SSS reports pclk/bclk 100 MHz (main_unix/main_windows
     CPUClockSpeed default; pref cpuclock MHz); G4 1.5 GHz, Ptolemy 1.67 GHz. M4
     profile: 24 s at 577 s = AppleShare pinging 192.168.1.107 (5 sent, none
     answered, no TCP tried): G4 off, or macOS's Local Network permission (asked).
     Known, not fixed: host names over 31 characters show cut, several alike
     (profiles), and Mac OS opens the first of them.
   - CI: macOS disks refuse names that are not UTF-8 (EILSEQ): the first
     macOS hostdrop run crashed in the test's own writer (fclose(NULL), no
     output: stdout buffered). Tests write through put_try, stdout
     unbuffered; macOS: 123 checks. Title texts built as strings (the volume
     name can be long: 64-byte sprintf buffers before).
   Report: tools/probe/results/2026-12-13-drops-finder-refresh-and-0.1.52.txt.

73. 0.1.53 (13 Dec), from Alex's Mac Pro 0.1.52 runs (DR on, JIT on; 59 min of
   real work, Lunatic Fringe, 960x540; "stable: like a 1.0"): probe 1.3 = G4
   (0/0/13/2), int20M 186 fp4M 95.7 mem6MB 2.11 BMD 74.0 (vs G4 0.86 0.74 1.57
   1.54); profiles clean, all ended by Shut Down (47 skipped faults at address
   0, pc 0e9c8dcc/0e9c8ca0, 1927-1951 s, program unknown: asked).
   - FMA. GaiaVoyage 0.13 on the Mac Pro: single 22, double 17, AltiVec 83 M
     flop/s (G4 2366/2367/11852). glibc fma()/fmaf() without FMA3 (Ivy Bridge)
     = software, ~260 ns (fenv save/restore); lab GLIBC_TUNABLES=glibc.cpu.
     hwcaps=-FMA,-FMA4,-AVX2: fp4M 63 -> 824 ms. mathlib.cpp (x86-64, GCC/
     clang, __SIZEOF_INT128__): mathlib_fma_way chosen once (CPUID 1 ECX bits
     12/27/28 + XGETBV XCR0&6): FMA3 (target("fma") __builtin_fma/fmaf) or
     mathlib_fma_int (exact sum in 128 bits, top at bit 125 + sticky, cut to
     53 bits, rest as 0, 1/4, 1/2, 3/4 ulp in a second double: hi+lo rounds
     in the current mode with the right flags; NaN/Inf or exponent outside
     (-960, 1000) -> libm; zero product: x*y+z behind an asm barrier; exact
     zero: z - z); mathlib_fmaf_rn_int for AltiVec (exact double product,
     two-sum, round-to-odd, one conversion). mathlib-x86_64.hpp dispatches
     mathlib_fmadd/fmsub (double, float) and mathlib_vmaddf
     (MATHLIB_HAVE_VMADDF; generic one in mathlib.hpp = fmaf); vmaddfp and
     vnmsubfp use it. Env SSS_FMA=fma3|int|libm. tools/kprobe/test_fma
     (x86-64 only, links mathlib.o alone): 140 M cases vs libm, results +
     flags, 4 modes; 6 planted mutations caught. bench_kpx fma (lab, integer
     way): fmadd 203 -> 28 ns, fmadds 201 -> 30, vmaddfp 584 -> 26; FMA3
     13/12/20. CI: test_fma; probe, fpjit, fpsingle and the Intel-Mac ops
     probe with SSS_FMA=int. Apple silicon unchanged (hardware fmadd).
   - Light scaling (Mac Pro, Lunatic Fringe 1024x768 -> 1440x1080: 30
     updates/s, drawing 250-306 ms/s on the emulator thread = ~10 ms per
     picture): video_sdl2.cpp light_scale(): bands over up to 3 helper SDL
     threads (SDL_GetCPUCount() - 1; created at the first big update, stopped
     in VideoExit after delete_sdl_video_window), semaphores light_go[i] /
     light_done, LIGHT_SPLIT_PIXELS 120000, >= 8 rows per band; same pixels
     (scale_rect's rows are independent). Lab bench (/tmp/a53/scalebench.cpp,
     2 vCPUs): 9.04 -> 4.42 ms; Screen line "(big updates on N threads)".
   - Settings windows (Alex: remove the old ones): SSS uses only the ImGui
     window (PrefsEditorNewWanted true, "settingswindow" ignored); Linux
     run_prefs_editor: PrefsEditorNew only (-1: stderr + pre_boot_notice,
     start unless fatal); "Older window" button only in Basilisk II; macOS
     "Classic Settings…" menu item gone (Cocoa window kept only as the last
     resort when the new one cannot open, and in PrefsEditorBeforeBoot). The
     GTK editor file is still compiled (shared with Basilisk II).
   - Network tab: "Other computers can connect to Mac OS's File Sharing" =
     redir tcp:5480::548 (PrefsAddString / PrefsRemoveItem), host address
     from a UDP connect to 192.0.2.1 + getsockname (Windows: WSAStartup);
     disabled unless ether slirp. Alex's G4 log-in failed because
     afp://192.168.1.157 (548) reached Linux's own AFP server ("macpro2013",
     lower case = the Linux host name; Mac OS 9's is MacPro2013).
   - Settings window store_text: extfs, seriala, serialb emptied keep ""
     (removal brought back the defaults /dev/ttyS0, /dev/ttyS1 and extfs "/"
     at the next start); "" = none for all three. Lab: boots, "shared
     folder: none".
   - Sound (issue 3: half to full sounded alike): audio_sdl.cpp and
     audio_sdl3.cpp volume = (main x speaker)^2 (half = 32/128, -12 dB).
   - StuffIt in UNIX (Alex: "ne fonctionne pas", asked a warning): lab, his
     own release zip (rebuilt with classic-mac-tools outils/publication.py;
     read-only clone /home/claude/alollini/classic-mac-tools) dropped like
     him, expanded by Expander 5.5 in Unix, then Plume d23.sit in Unix:
     byte-identical forks and Finder info, Plume launches from Unix. Also a
     stored SIT! in Unix's Desktop Folder, BinHex. No warning added (asked
     what failed). Desktop redirect: lab vMServerAdr != 0 (server volume):
     the Finder still moves into Unix's Desktop Folder; not done.
   - Issue 5 (Windows, physical drive): Windows shows "error ... ejecting" and
     "Insert disc" while SSS runs (not with Cat_7's build); questions posted
     with 0.1.53 (docs/issue-replies/v0.1.53/3.md, 5.md); no code change.
   Report: tools/probe/results/2026-12-13-macpro-0.1.52-and-0.1.53.txt.

74. 0.1.54 (13 Dec afternoon), Alex's 13:39 message: GaiaVoyage 0.13 on the G4,
   the Mac Pro (0.1.52, 0.1.53) and the M4 (0.1.53); M4 probe 1.3 = G4 (0/0/13/2;
   int 0.58 fp 0.45 mem 0.41 BMD 0.59 vs G4); profiles clean. GaiaVoyage vs G4,
   Mac Pro 0.1.53: single 0.035, double 0.032, AltiVec mul-add 0.006, bicubic
   0.18, functions 0.25, CRC 0.40, heap sort 0.47; M4: single 0.40, double
   0.43, AltiVec mul-add 0.28, CRC 1.07; Mac OS work (QuickDraw, Mixed Mode,
   memory) faster than the G4 everywhere. 0.1.53's predicted gains were too
   high (said 5-10x, got 3.2-3.9x): admitted in the report.
   - Alex reached his Linux home from the G4 with afp://192.168.1.157 (no
     port) = netatalk on the Mac Pro ("alex's home", Linux name and account).
     Server espacelollini: disabled 16-18 Nov (DDoS thread). Mac Pro: asked to
     purge it (sudo apt purge netatalk). slirp tcp_subr.c tcp_connect:
     redirected ports (not FACCEPTONCE) take only 127/8, 10/8, 172.16/12,
     192.168/16, 169.254/16; else closed before the guest hears of it + event
     "refused a connection from X to port P: not on the local network";
     slirp_redir_anywhere (libslirp.h) = pref "redirfromanywhere" (both
     prefs_items), set in ether_unix/ether_windows slirp_add_redirs.
     tools/slirptest/redir.c (run.sh [ping|redir]; root + ip: 192.0.2.77/32 on
     lo for the outside source; this sandbox has 192.0.2.2 itself); macOS CI.
   - x86-64 JIT gen_fp_exact (ppc-jit.cpp): fadds/fsubs/fmuls/fdivs (double op,
     half-way pattern (low 29 bits 0x10000000) -> handler, cvtsd2ss, plain
     single 0x01000002 <= bits<<1 <= 0xfefffffc, cvtss2sd); fused family with
     FMA3 only (mathlib_fma_how() == 1; SSS_FMA=int keeps the handler): xmm0 =
     fB, xmm1 = fA, xmm2 = fC, raw VEX C4 E2 F1 B9/BB C2 (vfmadd/vfmsub231sd),
     fnm*: sign flipped after rounding (RAX), record c = fB; result stored from
     RAX after the record reads the operands. ppc_fp_jit_record_info: the 8
     singles/fused (fnmadds/fnmsubs decoded with FP=double). xmm1-2 are free
     between instructions (the JIT's F registers are xmm4-7). Lab: singles
     10.5 -> 2.9 ns, fmadd 12.2 -> ~5, fmadd+fdiv+fadd loop 96 -> 52 ms.
     Mac Pro 2013 / mini 2012 (Ivy Bridge): no FMA3, fused unchanged
     (fma_int ~40 cycles; inline would save ~1/3 only). test_fpjit: fmuls,
     fdivs, 8 fused forms, single edge operands; 6 mutations caught; this
     lab VM HAS FMA3 (Xeon 2.1 GHz; kprobe's "Detected CPU features" line
     does not list it); qemu-x86_64 -cpu max runs FMA3 too.
   - Lab: probe 1.3 inside Mac OS on the new engine = G4 (fp 0.44 of G4 time).
   - GaiaVoyage prompt for its thread (French .txt): crash-proof journal, ns per
     instruction (with/without denormals, NJ 1/0), robustness tests.
   Report: tools/probe/results/2026-12-13-gaiavoyage-afp-and-0.1.54.txt.

75. 0.1.55 (13 Dec), Alex's 15:25 message: 68k speed on the Mac mini 2012,
   MacBook Air, Mac Pro 2013; shorter starts (Plume stations start SSS
   often); FMA without FMA3 (answered: no tables, no other core, ~1/3 at
   best; FPU < 1 % of real work); netatalk purge (answered: SSS needs none).
   - Start-up marks (main.cpp boot_mark/boot_mark_s/boot_now_s/boot_user,
     main.h BM_*; Unix/Windows main, emul_op idle_time BM_IDLE,
     PatchAfterStartup BM_DRIVERS) + profile half-second start timeline
     (glue boot_tl_*: idle/68k/PPC/routines/JIT %, disk KB, compiles, hot
     blocks; ends 2 s after the first idle call or at 60 s).
   - Lab (Alex's disk copy, JIT): 8.1-8.4 s to the desktop. Two TIMEOUTS
     (same length with the 4x slower interpreter): USB 1.0 s and AppleTalk
     3.1-3.3 s. USB: ROM 1.6 USB Expert routine ROM+21e7d8 waits until no
     hub busy for 60 ticks (TickCount loop, deadline "addi r30,r31,60" at
     ROM+21e844 and +21e888; 10 s cap). rom_patches.cpp patch_usb_settle:
     both immediates -> 0 if the two byte patterns are found exactly once
     (setting "quickstart", default true; profile line). -1.0 s.
     AppleTalk: the System's 'otdr' 9 (.MPP, 68k) calls OT's
     OTATalkServicesLib GetAppleTalkInfo synchronously (event 0x23010004);
     AppleTalk is brought up on the printer port's LocalTalk ('atlk' 1,
     'ltlk' 10 UnivLtlk + 'ltlk' 0, SheepShaver's old SCC NOP patches apply
     to 9.0.4's ltlk 0) and waits 6 x ~0.56 s (OT timer 501/52/5 ms); no
     AppleTalk packet ever reaches the Ethernet driver (lab netlog: only
     DHCP/ARP at 7.9 s from TCP/IP). Apple System Profiler: active ports
     "Ethernet built-in, LocalTalk (printer) built-in", net 0 node 1.
     AppleTalk active flag = 'atpf' 128 byte (+0x60 0x05 -> 0x00) in
     AppleTalk Preferences (PRAM SPConfig/0x1f alone did nothing). Chooser
     > AppleTalk Inactive: 4.0 s with quick start (cold 4.4; Shift 2.3).
     User's choice (not changed by SSS); profile "AppleTalk took N s"
     (rsrc_patches.cpp check_load_invoc: first 'ltlk' load to the next
     'AINI' load during the start; AtalkLtlkS/AtalkUpS). Host part 0.3 s.
     DR on: no gain at start. Not done: hiding the phantom LocalTalk port.
   - File Manager disk-cache walks native: System 'ptch' -20217 (68k, in the
     System heap; loads before our resource hooks) keeps the cache in one
     list (head $378, ~14k entries of 512-byte blocks with the default
     8 MB; entry +0x14 vRefNum word, +0x24 block, +0x2c file, +0x34 fork,
     +0x30 data) and per-file lists (link at block+0x18, head FCB+0x20,
     "changed" bit 7 of block+0x10). Three loops walk whole lists: range
     (SetEOF, drop blocks [d4,d5] of file d3 fork d6), file (FlushFile/
     Close, vol d0 [file d3]), changed (bclr #7,-8(a4) on the file list).
     Alex's 0.1.24 Quark print (Mac Pro, DR off): 0e3000-0e3600 ~60 of 86 s
     (his 0e354e = the file loop; lab heap offsets differ by 0x2e50).
     rsrc_patches.cpp PatchFileManagerScans (from PatchAfterStartup; SysZone
     $2A6 .. bkLim; each pattern found exactly once): loop head L ->
     EMUL_OP (FMSCAN_RANGE/FILE/DIRTY = 55/56/57; OP_SYSTEM_CRASH now 58,
     its 68k FE7D keeps the ROM's F-line entry; FE7A-FE7C were F-line in
     ROM 1.6), cmpa+beq exit kept, bra.s M, NOPs; FlushCodeCache + _HWPriv 9
     (DR). FileManagerScan(r, kind): same tests in the same order, reads
     only (kind 2 clears bit 7 where it stops, as bclr did); bad pointers or
     4M steps end at the head. Setting "fastcachescan" (default true),
     settings window, profile line. Lab (3,000 calls; 9 MB files > cache):
     FlushFile 813 -> 518 us, SetEOF 550 -> 196 us, mix 582 -> 490; read
     back byte for byte same in 4 configs (native/Mac OS, DR on, 1.25 MB
     cache), fsck clean. Smaller Mac OS disk cache: plain writes 1.5x
     slower, no extra gain: not advised. Lab tool: emul_op OP_IDLE_TIME_2
     hook SSS_LAB_FSTEST=N (Create/Open/Write/FlushFile/SetEOF/Read via
     Execute68kTrap at task level, model compare) - lab only.
   - DR on Intel (nozero engine, JIT threshold 50): 20/20 lab starts clean.
   - Profile: EMUL_OP names in the host-routine list.
   - bench_kpx "call" / "call-interp": bl/blr 3.0 ns JIT (18 interp),
     pointer blrl 3.8 (23.5).
   - Lab tools this round (/tmp/a55lab, never committed): boot.sh (PRISTINE,
     LABHOME, SSS_BIN), oplog/rsrclog/tmlog/netlog/pchist/list378 hooks
     (/tmp/a54app), hfsmap.py, hfslib.py, rsrcdump.py, getres.py,
     whichrsrc.py, cfrg.py, pefexp.py, tbname*.py, disram.py; lab GUI: the
     lab Mac's keyboard layout is French (digits need Shift).
   Report: tools/probe/results/2026-12-13-68k-and-start-0.1.55.txt.

76. 0.1.56 (13 Dec evening), Alex's 18:46/19:08/19:17 messages (Mac Pro 0.1.55
   files, GaiaVoyage sonde 0.15, issues 5 and 6). Probe 1.3 Mac Pro = G4
   (0/0/13/2), int 0.86 fp 0.76 mem 1.15 BMD 1.59 vs G4. Profiles: 175827/
   183841 ended by sonde 0.15's robustness test ("jumped to ffff81fc", stray-
   jump guard; their optimizer dropped TVector stores, fixed in their 0.17);
   184044 110 s boot wait, no disk I/O (start-up alert after the crash ~75 %).
   - Disk cache study (lab hook lab_cache.inc, SSS_LAB_CACHETEST, never
     committed; /tmp/lab56, data.dsk 120 MB HFS+): 9.0.4 default 8160K =
     Custom maximum (32K steps; Apple's alert on Custom). 0.1.55: 512K 3.0 s
     total vs default 4.2 s (host page cache makes Mac OS's cache cheap; its
     68k bookkeeping costs). Profile of random 4 KB reads in a 24 MB file:
     40 % of 68k time in two System-file loops walking a file's SORTED block
     list (link at block+$18, key at link+$0c = block number): "place" (end
     a3 = a4+$20 head, key d5; lab 100e0682) and "find" (end a5, key d2;
     lab 100df604). rsrc_patches.cpp fm_place_dat / fm_find_dat, L word ->
     EMUL_OP FMSCAN_PLACE / FMSCAN_FIND (ops 58/59 = 68k FE7D/FE7E, F-line in
     ROM 1.6 table; OP_SYSTEM_CRASH now 60 = the last: selector+3 in 6 bits,
     static_assert in sheepshaver_glue.cpp); FileManagerScan kinds 3/4 walk to
     the first block with key >= d (unsigned, as bhi) or the end; Mac OS's
     own compares run once after (flags, branches). A/B alternating: 24 MB
     random 1.41-1.50 -> 0.43-0.49 s, 3 MB 0.37-0.46 -> 0.18-0.20; writes/
     deletes unchanged; data same, DR on too, fsck clean. 0.1.56 totals: all
     sizes 3.0-3.5 s (noise ~0.5 s); README: keep the default.
   - AppleTalk (lab, AppleTalk Inactive): LPR print via desktop printer ok
     (lab LPD stub /tmp/a56/py/lpd_stub.py + SSS_LAB_REMAP), AppleShare by IP
     to netatalk 3.1.18 on loopback (10.0.2.2, guest, "cnid scheme = last":
     cnid_metad cannot raise limits in the sandbox) ok, alias of the server
     volume ok at once; File Sharing (server) REFUSED: 9.0.4 "AppleTalk must
     be turned on to use file sharing" (OK turns it on). Boot: active
     (printer port) 9.6/9.8 s, Ethernet 9.9/9.6, inactive 4.2/4.8 (this lab
     disk; the profile's "AppleTalk took" line did not appear on it).
     Lab GUI notes: xdotool key --window W (no focus change) for typing in
     Mac dialogs; AZERTY: digits shift+N, "." = shift+comma; Cmd-W super+z,
     Cmd-M super+semicolon, Cmd-Q super+a; Special menu x 182.
   - slirp hardening (tools/slirptest/frag.c, ASan, CI Linux + macOS):
     slirp_input grows the mbuf for frames > its size (heap overflow, QEMU
     fixed 2009); ip_reass delta before m_cat (CVE-2019-14378 family: old
     code overflows in the "large fragments" case); m_cat grows by the need;
     udp_input drops short packets / ulen < 8; bootp reads options within
     the packet; tcp_dooptions bounds; host_domain DNS POP_DATA runtime
     check + inject_udp_packet_to_guest size bug; tftp ignored (no prefix);
     tcptos: only FTP's emulation kept (snprintf bounded, NUL room); IRC,
     RealAudio, ident, rsh, kshell emulations off; rlogin/rsh plain.
   - UNIX tidy (issue 6): sheepshaver_glue.cpp SortDebugFiles (InitAll,
     before ExtFSInit) moves profiles + "Probe MMDD-HHMMSS.txt" (+ "._")
     into <shared>/debug, never replacing; profiles written there.
     extfs.cpp: Finder items (finder_items[]: 6 folders, 4 files; NOT
     "Desktop", NOT "Icon\r") live in <shared>/.macos (extfs_hide: Windows
     hidden attribute), path via finder_item_path, root listing merges them
     (for_each_mac_entry / nth_mac_entry), root mtime includes .macos;
     move_finder_items_in at ExtFSInit (type must match). Not with "/" nor
     Windows drive mode (enableextfs); Windows RootPath is "" (posix_emu):
     top_path makes "\name". Lab Linux + Wine: migrated, Trash emptied.
   - TickCount: main.h owe_tick (tick threads Unix/Windows, lost ticks, max
     300), emul_op.cpp OP_IRQ adds TicksOwed to Ticks (0x16a) before the
     ROM's addq; TickStats[5]; profile line.
   - Windows CD (issue 5): sys_windows.cpp cd_disc_ready (FILE_READ_ATTRIBUTES
     + IOCTL_STORAGE_CHECK_VERIFY2), cd_open_reading after GetVolumeInformationA
     (SEM_FAILCRITICALERRORS), cd_close_reading at eject / disc gone / no disc
     at start (also closes the tray-lock handle); SysEject retry device name
     fixed (0.1.51's C literal had half its backslashes: the device "\.D:"
     instead of "\\.\D:"); tray lock events. WM_DEVICECHANGE
     handler in video_sdl2.cpp is dead code (never installed). Untested on a
     real drive. Drop title changes under Wine (asked about full screen).
   Report: tools/probe/results/2026-12-13-macpro-0.1.55-cache-appletalk-and-0.1.56.txt.

77. 0.1.57 (14 Dec), Alex's 00:55 message (M4 0.1.56: probe 1.3 = G4 0/0/13/2,
   int 0.59 fp 0.45 mem 0.48 BMD 0.57 vs G4; GaiaVoyage sonde/banc 0.17; profile
   005059). Alex's aim now: less host processor for the same work (power, heat,
   battery): "100 % even at rest = bad". Decisions: AppleTalk start-up NOT to be
   shortened; README rule: AppleTalk inactive except on a Mac whose own files
   others open (File Sharing needs it; a server stays on). RAM questions answered.
   - Idle cost found: M4 desktop at rest, emulator thread 16-17 %, program 24-26 %:
     ~3 work gaps/s x 0.1.8's 50 ms awake (IDLE_SETTLE_US) = ~15 % spinning in
     SynchIdleTime (15,600 idle calls/s, 58 sleeps/s). Lab counters: 99 % of idle
     calls "unsettled" with only ~2.6 gaps/s. Fix emul_op.cpp idle_time(): 2 ms
     awake (IDLE_AWAKE_US), then naps idle_wait_us(n) (n = idle time past 2 ms,
     0.1 ms min, 1 ms max: a Microseconds-timed wait overshoots 1 ms at most),
     full sleep after 50 ms as before. timer.h/timer_unix.cpp idle_wait_us
     (pthread_cond_timedwait, macOS _relative_np; pending wake-up taken),
     timer_windows.cpp (WaitForSingleObject ms, at least 1). Pref "idlenaps"
     (SheepShaver prefs_items.cpp, default true; ImGui System tab, SSS only);
     counters idle_naps (PC_IDLE_NAPS appended before PC_N), profile line
     "... slept, ... napped", timeline column = sleeps + naps.
   - Screen at rest (video_sdl2.cpp, framesync path): refresh_changed set by
     update_display_static_bbox; after 60 comparisons without a change compare
     every 3rd VBL, after 600 every 6th; hot 30 VBLs after any SDL event
     (input_events counted in handle_events) or full_refresh_pending; 1-4 bit
     modes and frameskip > 1 never rest. SSS: pref idlenaps; BII: on (only with
     framesync, which BII lacks: inert there). Counters video_compares_done/
     skipped -> profile "screen compared at N % of Mac OS's VBLs".
   - Windows busy waits (found under Wine, matches Alex's 0.1.48 Windows
     profiles: program 100 %, emulator 53 %): ether_windows.cpp slirp thread with
     no socket did Delay_usec(2 ms) = Sleep(1) + spin (slirp's minimum timeout is
     FAST_TIMO 2 ms): 52 % of a core. Now event slirp_wake (auto-reset, SetEvent
     after slirp_input in ether_thread_write_packets), wait 1 s when
     slirp_is_quiet(), else the timeout. timer_windows.cpp Delay_usec: per-thread
     high-resolution waitable timer (CreateWaitableTimerExW HIGH_RESOLUTION,
     Windows 10 1803+), old sleep+spin loop as fallback (tick thread 8.5 % ->
     0.5 %). idle_resume always ReleaseSemaphore (max 1 = pending wake-up; was
     lost when the emulator was not yet waiting).
   - Lab, desktop at rest, whole program: Linux 22 % -> 4.7 % (emulator 3.8 %,
     redraw 3.5 -> 0.6 %); Wine 71 % (0.1.55: 91 %) -> 11 %. Finder duplicate
     (100 MB file 0.24-0.36 s, 150 files x 150 KB 0.57-0.80 s) and an LPR print
     (Finder Print Window, 6.8-7.1 s to the LPD stub) the same with naps on/off
     (sessions alternated, 6 repeats each).
   - RAM (lab, pristine copy): host RSS after start-up 196-200 MB with ramsize 128,
     256, 512 MB (lazy pages; ~83 MB is libraries). About This Computer, 512 MB:
     Mac OS 32.5 MB (default cache), largest block 475 MB. Default disk cache =
     32K/MB, max 8160K (128 MB: 4096K; 256, 512: 8160K, read in the Memory
     panel). The cache size lives on the disk, not in PRAM (the lab's atinact
     copy kept its custom 1280K with the original nvram). PPC apps take SIZE
     preferred + code (data fork) with VM off. Profile header now prints the
     program's host memory (Linux VmRSS/VmHWM, macOS resident_size(_max),
     Windows K32GetProcessMemoryInfo working set).
   - Profile: longest gap between two ticks Mac OS took after start-up, count >
     200 ms (emul_op.cpp OP_IRQ, not while settings window or our boxes are open).
     GaiaVoyage pass 2: one 638 ms frame whose integer slice was 594 ms by
     Microseconds and 67 ms by TickCount = ~530 ms without ticks taken; cause
     unknown (host pause of the emulator thread, or Mac OS at interrupt level).
   - GaiaVoyage banc 0.17 (M4) vs the G4's 0.15 banc: 4 CRC differences
     (stmw+lmw, dcbz, BlockMoveData 16 B, TextWidth) from tests changed in 0.17
     (bloc_b now zeroed; the first three already differed between two SSS 0.15
     runs): needs a G4 run of 0.17. Toolbox calls 3-7x faster than the G4
     (Microseconds 0.95 vs 6.2 us, Get1Resource 30 vs 219 us); slowest vs G4:
     single denormals (fmadds 25x), vexptefp/vlogefp 13-23x, vpkuhus 14x, vrefp
     8-9x, AltiVec float 3x (arm64 JIT calls the exact handlers).
   - Lab tools (/tmp/a57, never committed): fstart.sh, run57.sh, rep57.sh,
     copytime.sh (wchar of /proc/PID/io), printtime.sh, menupick.sh,
     mdclick.sh, threads.sh (per-thread CPU), ramstart.sh, sync.sh (repo ->
     lab tree /tmp/a56b + hooks), py/sizes.py (SIZE resources), py/dsize.py,
     py/gvcmp2.py; data disk /tmp/lab56/data57-pristine.dsk (400 MB HFS).
     Lab Mac: Apple menu > Control Panels at (95,104), Memory at (248,327);
     Finder File > Print Window... at (105,300); xdotool "key --window" with
     super left a key down once (each click then made a folder): prefer mouse.
   Report: tools/probe/results/2026-12-14-rest-power-memory-0.1.57.txt.

Version: 0.1.57 (2026.12.14.1). Bump in SheepShaver/src/MacOSX/Info.plist.in
(CFBundleShortVersionString, CFBundleVersion) and SSS_VERSION in
SheepShaver/src/include/sss_version.h for every release (CI checks both).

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
Goal (Alex, 30 Nov): every point release ships Debian 13 (.run), Windows 11
x64 and macOS universal, all fixes included.
Automatic (green since 30 Nov; .github/workflows/build.yml, copy in
tools/ci/build.yml): write docs/release-notes/vX.Y.Z.md, bump the version,
push main, then either push tag vX.Y.Z FROM THE M4 (the claude.ai session
cannot push tags or create releases: 403), or Alex, from any browser:
GitHub > Actions > build > Run workflow > tick "publish" > Run (release of
the version in Info.plist.in, from main; never replaces an existing one): GitHub Actions runs the probe gate
(interpreter, JIT, arm64 vs the G4 file), builds the three and the Probe
app (Retro68 container), and publishes the prerelease with all four. Windows: UCRT64, interpreter only
(68k DR since 0.1.49), the ImGui settings window since 0.1.45, the real SDL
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
Never delete or replace an existing release without asking Alex. Exception
he asked for (3 Dec, changed 9 Dec): once a new one is published, the publish
job deletes the other releases EXCEPT the one just before it and those named
in docs/releases-keep.txt (tags kept). That file lists the versions Alex
tested OK on his machines: Claude adds a version there when Alex reports it
good (Alex does nothing). Never run the workflow from an old tag: its own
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
A Mac OS app (1.2) that runs 17,464 single-instruction tests (integer, FPU, AltiVec,
loads/stores; rounding-mode idioms; register aliasing), a BlockMoveData test
and a speed test, and writes a text file. Run it on the real G4 (Classic) and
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
below single range) -> copy the G4; (3) done by software on the G4 (AltiVec
Java-mode denormals, emulated by Tiger in Classic) -> follow the books.

## Roadmap (Alex's rule: universal first, platform-specific last;
## accuracy and robustness before speed; probe must never regress)
A. Accuracy/robustness, universal:
   A1 CI on GitHub: build Mac + Linux, run tools/kprobe (x86-64 + arm64)
      against the G4 file on every push; refuse regressions; build releases.
      Done (0.1.2 + 1 Dec): interp, x86 JIT, arm64 (qemu); Node 24 actions.
   A2 Edge cases toward the G4 (AltiVec float NaN/denormal, NaN priority, mffs).
      Done in 0.1.1 for the interpreter.
   A3 Identical probe files on M4, Intel, Linux (no host FPU habits).
      Done for the interpreter (x86-64 and arm64 byte-identical).
   A4 x86-64 JIT exact: done in 0.1.2 by routing (item 14). Native exact
      fadd/fsub/fmul/fdiv since 0.1.5 (item 22); singles, fmadd left.
   A5 FPSCR exception flags like the G4: done 1 Dec (item 17).
   A6 Bit-exact estimates: all six done (item 16; vexptefp/vlogefp 0.1.7).
   A7 Wider probe: branches, CR logic, strings in probe 1.3 (item 18);
      MathLib and CopyBits checksums (Toolbox calls) left for probe 1.4.
   A8 Robustness (settings checks, clean shutdown). Not disk write
      protection (Alex, 1 Dec): users work on copies; drive checks of item
      10 stay as they are, no more work there (D1 drives-plan dropped).
   Priority (Alex, 30 Nov): A1-A8 first, then B0-B2; C1 evaluated early.
   Alex uses ShapeShiftShaver mostly on Intel (Mac mini 2018, Q4OS Mac
   Pro), the M4 less: Intel probe runs (A3) and the x86 JIT (A4) come first.
B. Speed, universal, measured before/after:
   B0 Built-in sampling profiler (on/off): share of time in Mac OS's 68k
      emulator, in each ROM/system routine, in app code, idle. Decides B1/B3.
      Done in 0.1.5 (item 22): Alex's three slow spots to be profiled.
   Alex's names (1 Dec): "direct-68k" = B3, "fpu-to-fpu" = native exact
      FPU (A4/B), "altivec-to-mmx" = AltiVec as host SIMD (x86 JIT, later
      arm64 NEON).
   B1 Hot Mac OS routines as host code (BlockMove, fills, PackBits, CopyBits
      fast paths, MathLib), each proved bit-identical by the probe.
   B2 Idle detection. B3 study a host-native 68k emulator (Mac OS 9's own 68k
   emulator runs emulated); 0.1.21: the ROM's own DR emulator as setting
   jit68k, experimental (item 40). B4 faster interpreter (dispatch, lazy flags).
   B5 async disk I/O, host cache, extfs metadata cache; libslirp; TLS gateway
   (host does modern/post-quantum crypto, never the guest). B6 display via
   SDL's GPU path. B7 one portable core, CMake for all, work on host threads.
   Speedups go inside ShapeShiftShaver (it patches Mac OS in memory at boot,
   like its drivers), each with an on/off setting: nothing installed on
   Alex's disks, works with any disk. No guest INIT unless unavoidable.
   Not worth it: emulating 2-4 guest CPUs (few apps use MP; months), FPU or
   AltiVec on other host threads (hand-over costs more than the instruction).
C. Platform-specific, only after A and B: C1 arm64 JIT (PocketShaver port;
   started 3 Dec at Alex's request, item 27; on/off = the "jit" setting),
   C2 modern x86-64 JIT, C3 Metal only if SDL's GPU path is not enough,
   C4 signing/notarization, AppImage polish.
D. Optional: RAVE engine + Mac OS 9 OpenGL forwarded to the host GPU (3D).
Also pending: printing "method 7" (LPR to a PostScript printer over slirp).
Milestone 1b1 (Alex, 2 Dec): when emulation matches the G4 100% on results
(CPU, FPU, AltiVec) with real-hardware reliability, version 1b1 and a link
on the Emaculation forum; speed is the second argument. Probe: done in
0.1.7 (0 values, 0 flags; 13 Java-mode cases = Mac OS X software).
Labels job speed: closed (0.1.7/0.1.8). Next (Alex, 2 Dec): network
copies (AppleShare), Photoshop 6, QuarkXPress, Distiller: he profiles each
with 0.1.8; then B1 BlockMove, B3 (ROM DR emulator), probe 1.4, A8, C4-lite.
Offer each fix upstream as a pull request (keeps the fork easy to update).

## How Alex works
- Say why one solution beats another; give confidence levels (percent).
- Full commands with full paths; say whether sudo is needed.
- Keep procedures minimal: he cannot memorize new ones; do the work yourself.
- Reports: short, well-presented .txt files (not .md).
- Code: light, fast, secure; brief comments placed where they help him
  remember the intent. English for this project.
