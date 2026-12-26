RaveCheck - the same small scenes drawn by every RAVE engine
===========================================================

What for (ShapeShiftShaver r72): with the setting raveaccel on,
ShapeShiftShaver offers Mac OS 9 a RAVE engine of its own, drawn by the
host's graphics card. RaveCheck is its oracle, as ShapeShift Probe is the
processor's: a Mac OS 9 program that draws 20 scenes (plain triangles,
depth, textures of five kinds, light on textures, blending, lines, points,
strips and fans, a bitmap) with each engine Mac OS lists for the main
screen, reads the points back from the screen's memory, and
- compares every engine with Apple's software engine, scene by scene;
- checks 34 points against what RAVE's documentation gives;
- draws a plain picture in memory: its colours must be exact (MEMORY);
- counts the greys of a dark slope on the screen (LEVELS: bands).
It writes RaveCheck.txt (plain ASCII) and each picture as a .ppm file next
to itself, then quits by itself (15 seconds; a key stops it). At its end it
leaves one draw context and one texture undeleted, on purpose: an engine
must let them go when a program ends that way.

It runs on any Mac OS 9 with the RAVE extension, in ShapeShiftShaver or on
a real Mac. On a real Mac whose card has a RAVE engine it gives what that
card draws: the reference we do not have yet (docs/manual.txt, 17a).

Reading RaveCheck.txt
  ENGINE n : name ; vendor, id, revision ; what it says it can do
  SCENE name ; engine n ; drawn ; sum ...       (or: not drawn)
  EXPECT name ; engine n ; point x,y ; got r g b ; wanted r g b ; ok
                                                  (or: DIFFERENT)
  COMPARE name ; engine n against Apple Software ; points more than 8
          apart ; more than 32 ; largest ; mean
ShapeShiftShaver's "3D brightness" (r82: 145 % by default) is undone before
the comparison: Gestalt 'SSSi' tells it (version 3).
Known and right: Apple's software engine has no blending (texa32,
texdecal: DIFFERENT for it), no smooth filter (tex32best), one size of
point; its textures sit one row away from OpenGL's at each texel border.

Build (Linux, Retro68; no file of Apple's is needed: the few RAVE
structures are described in ravecheck.c)
  mkdir build && cd build
  cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
  make                      -> RaveCheck.bin (MacBinary), RaveCheck.dsk
Lab: python3 tools/lab/mb2extfs.py build/RaveCheck.bin <shared folder>

Not built by CI and not in the releases yet (r72: a lab tool).
