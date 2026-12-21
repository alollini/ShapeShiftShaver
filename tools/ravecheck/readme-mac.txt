RaveCheck 1 - ShapeShiftShaver's test of 3D (RAVE) engines

What it does
  It draws 18 small scenes with every RAVE engine Mac OS offers for the
  screen, reads the points back from the screen, compares each engine with
  Apple's own software engine and checks 32 points against what RAVE's
  documentation gives. Then it quits by itself (about 15 seconds; any key
  stops it).

What it needs
  Mac OS 9 with the "QuickDraw 3D RAVE" extension. The screen in thousands
  or millions of colours. In ShapeShiftShaver: the line "raveaccel true" in
  the settings file, or only Apple's engine is there.

How to use it
  Keep RaveCheck in a folder where it may write (the shared "Unix" disk is
  a good place: the results are then on your computer too). Double-click
  it. Do not move the mouse over its picture while it works.

What it writes, next to itself
  RaveCheck.txt     the result, plain text
  01-gouraud-e1.ppm ... one picture per scene and engine (e1 = engine 1)

Reading RaveCheck.txt
  ENGINE lines      the engines found
  EXPECT ... ok     a checked point is right (DIFFERENT: it is not)
  COMPARE           how far an engine's picture is from Apple's
  Apple's software engine does no blending: its two DIFFERENT lines
  (texa32, texdecal) are expected.

Please send RaveCheck.txt, and the pictures if a line of engine
"ShapeShiftShaver OpenGL" says DIFFERENT.

At its end RaveCheck leaves one draw context and one texture undeleted, on
purpose: an engine must cope with a program that ends that way.
