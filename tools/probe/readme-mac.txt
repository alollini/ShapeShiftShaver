ShapeShift Probe 1.4
====================
Tests the PowerPC processor (21,684 tiny tests: integer, FPU, AltiVec,
branches, strings), Mac OS's BlockMoveData, and speed. Writes one text file
with the results. Changes nothing on the Mac, no installation, no network.
Takes a few seconds on a real G4, up to a few minutes in an emulator.

ON THE REAL MAC MINI G4 (Tiger + Classic)
  1. Copy ShapeShiftProbe.bin to the G4, double-click it: StuffIt Expander
     makes the application "ShapeShiftProbe".
  2. Double-click ShapeShiftProbe (Classic starts if needed).
  3. When the window says "Done", press Return.
     The file "Probe MMDD-HHMMSS.txt" is next to the application.

IN SHAPESHIFTSHAVER (Mac, Linux, Windows)
  1. Put ShapeShiftProbe.bin in the shared folder (the "Unix" disk).
  2. In Mac OS 9: double-click it, then double-click ShapeShiftProbe.
  3. When it says "Done", press Return. The result file is written next to
     the application AND directly in the shared folder on the host.
  Windows testers: please attach the file to a new issue on
  github.com/alollini/ShapeShiftShaver (title "Windows probe").

Optional, very useful: the same in SheepShaver 2.5, booted from a COPY of
a disk image. It shows which bugs ShapeShiftShaver fixed.

New in 1.4 (the first 19,668 tests are unchanged, so 1.3 files still
compare): edge cases of AltiVec (sums across elements that overflow on the
way but not in the end, fused multiply-add where rounding twice would
differ, every operand being the destination), and the FPU with its
exceptions ENABLED (FPSCR VE OE UE ZE XE), which programs rarely do but
GaiaVoyage's probe found ShapeShiftShaver wrong on. That group runs last.
One run on the G4 makes 1.4 the new reference.

New in 1.3 (the first 17,464 tests are unchanged, so 1.2 files still
compare): sweeps of vexptefp and vlogefp, runs of FPU instructions for the
status flags (FPSCR), condition-register logic, branches and loops, and
string loads/stores. One run on the G4 makes it the new reference.

If the window stops during "vec-java": that group tests a rare processor
mode on purpose; everything before it is already saved in the file.
