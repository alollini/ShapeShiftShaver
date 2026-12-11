/* win_acp.c - CI check on Windows: with ShapeShiftShaver's manifest
 * (SheepShaver/src/Windows/SheepShaver.manifest) the process code page is
 * UTF-8, so the narrow file calls the shared folder uses take UTF-8 names:
 * "Icon" + U+F00D (the custom icon file) and an accented name. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

int main(void)
{
	UINT acp = GetACP();
	printf("code page %u\n", acp);
	if (acp != 65001)
		return 1;
	const char *names[2] = {"Icon\xef\x80\x8d", "\xc3\xa9t\xc3\xa9 \xef\x80\xa2 2026"};	/* "Icon\r", "ete / 2026" */
	const wchar_t *want[2] = {L"Icon\xf00d", L"\x00e9t\x00e9 \xf022 2026"};
	for (int i = 0; i < 2; i++) {
		FILE *f = fopen(names[i], "wb");			/* narrow C runtime call */
		if (!f) { printf("fopen %d failed\n", i); return 1; }
		fclose(f);
		WIN32_FIND_DATAW fd;
		HANDLE h = FindFirstFileW(want[i], &fd);	/* the name as Windows stores it */
		if (h == INVALID_HANDLE_VALUE) { printf("name %d not stored as UTF-16 of the UTF-8\n", i); return 1; }
		FindClose(h);
		WIN32_FIND_DATAA fa;						/* and the narrow listing gives UTF-8 back */
		h = FindFirstFileA(names[i], &fa);
		if (h == INVALID_HANDLE_VALUE || strcmp(fa.cFileName, names[i]) != 0) { printf("narrow listing %d differs\n", i); return 1; }
		FindClose(h);
		DeleteFileW(want[i]);
	}
	printf("UTF-8 names OK\n");
	return 0;
}
