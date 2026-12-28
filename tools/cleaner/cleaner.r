/* System Folder Cleaner: memory, version, about box */
#include "Processes.r"
#include "Dialogs.r"
#include "MacTypes.r"
#include "Finder.r"
#include "icon.r"

resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground, doesActivateOnFGSwitch, backgroundAndForeground,
	dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware, onlyLocalHLEvents,
	notStationeryAware, dontUseTextEditServices, reserved, reserved, reserved,
	700 * 1024, 500 * 1024
};

resource 'vers' (1) { 0x01, 0x00, release, 0x00, 0, "1", "1, ShapeShiftShaver, Espace Lollini, 2026" };

data 'SSfc' (0) { "\0x17System Folder Cleaner 1" };				/* the program's signature, and its icon */
resource 'FREF' (128) { 'APPL', 0, "" };
resource 'BNDL' (128) { 'SSfc', 0, { 'ICN#', { 0, 128 }, 'FREF', { 0, 128 } } };

resource 'ALRT' (128) { { 80, 80, 236, 480 }, 128, { OK, visible, silent, OK, visible, silent, OK, visible, silent, OK, visible, silent }, alertPositionMainScreen };
resource 'DITL' (128) { {
	{ 122, 306, 142, 386 }, Button { enabled, "OK" };
	{ 14, 20, 112, 386 }, StaticText { disabled,
		"System Folder Cleaner 1\r\rFor Mac OS in ShapeShiftShaver, Basilisk II and Classic. It deletes nothing.\r"
		"Alexandre Lollini, 2026, with Claude. Free software, GNU GPL 2 or later." }
} };
