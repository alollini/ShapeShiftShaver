/* alertcheck.c - AlertCheck (r81, lab only): a stop alert as a game shows it when its start fails.
 * Name ending in A: the alert alone; B: DrawSprocket started, InputSprocket has the mouse (Unreal). */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <OSUtils.h>
#include <Multiverse.h>
#include <string.h>
static Ptr sym(ConstStr63Param lib, const char *name)
{
	Str255 n, err; Ptr a = 0, m; SymClass c; ConnectionID id = 0;
	n[0] = strlen(name); memcpy(n + 1, name, n[0]);
	if (GetSharedLibrary(lib, 'pwpc', 1, &id, &m, err) != noErr || FindSymbol(id, n, &a, &c) != noErr) return 0;
	return a;
}
#define F(lib, ret, name, args) ret (*name) args = (ret (*) args)sym((ConstStr63Param)lib, #name)
int main(void)
{
	ConstStr255Param me = (ConstStr255Param)0x910;
	F("\pAppearanceLib", short, StandardAlert, (short, ConstStr255Param, ConstStr255Param, void *, short *));
	EventRecord ev; short item = 0; unsigned long nd = 0; void *dev[16];
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor();
	WaitNextEvent(everyEvent, &ev, 30, 0);
	if (me[me[0]] == 'b') {
		F("\pDrawSprocketLib", long, DSpStartup, (void));
		F("\pInputSprocketLib", long, ISpStartup, (void));
		F("\pInputSprocketLib", long, ISpDevices_ExtractByClass, (OSType, unsigned long, unsigned long *, void **));
		F("\pInputSprocketLib", long, ISpDevices_Activate, (unsigned long, void **));
		if (DSpStartup) DSpStartup();
		if (ISpStartup && !ISpStartup() && !ISpDevices_ExtractByClass('mous', 16, &nd, dev) && nd) ISpDevices_Activate(nd, dev);
	}
	if (StandardAlert) StandardAlert(0, "\pUnable to find DrawSprocket context:", "\p", 0, &item); else SysBeep(1);
	return 0;
}
