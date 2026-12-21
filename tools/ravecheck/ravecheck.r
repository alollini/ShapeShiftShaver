/* RaveCheck: memory asked for (the pictures are static data of the program) and version */
#include "Processes.r"

resource 'SIZE' (-1) {
	reserved,
	acceptSuspendResumeEvents,
	reserved,
	canBackground,
	doesActivateOnFGSwitch,
	backgroundAndForeground,
	dontGetFrontClicks,
	ignoreChildDiedEvents,
	is32BitCompatible,
	notHighLevelEventAware,
	onlyLocalHLEvents,
	notStationeryAware,
	dontUseTextEditServices,
	reserved,
	reserved,
	reserved,
	4 * 1024 * 1024,
	3 * 1024 * 1024
};

resource 'vers' (1) {
	0x01, 0x00, release, 0x00, 0,
	"1",
	"RaveCheck 1 - ShapeShiftShaver, 2026"
};
