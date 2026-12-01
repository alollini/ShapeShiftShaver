// Standalone build of the compact-copy tool, for tests (run.sh).
// The same code runs inside the app: ShapeShiftShaver --compact-disk IN [OUT]
#include "dsk_compact.h"
int main(int argc, char **argv) { return dskc::run(argc - 1, argv + 1); }
