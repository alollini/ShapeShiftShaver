// win_files.cpp - the shared folder's file calls on Windows (posix_emu.cpp,
// extfs_windows.cpp) in a scratch folder: the answers a Unix host gives, which
// extfs.cpp turns into the Mac's. Build and run: tools/extfs_ad/run_win.sh
// (MSYS2, or Linux with MinGW and Wine)

#include <string>		// (before posix_emu.h: it would take back "rename" and "remove")
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "extfs.h"
#include "extfs_defs.h"
#include "posix_emu.h"

uint8 test_mem[65536];
static char root[MAX_PATH_LENGTH];

// What the layer asks of the rest of the program
const char *extfs_root_path(void) { return ""; }
const char *PrefsFindString(const char *name, int) { return strcmp(name, "extfs") ? NULL : root; }
bool PrefsFindBool(const char *) { return false; }
int32 PrefsFindInt32(const char *) { return 0; }
void PrefsReplaceString(const char *, const char *, int) {}
void PrefsRemoveItem(const char *, int) {}
const char *GetString(int) { return "Unix"; }
void ErrorAlert(const char *t) { printf("error alert: %s\n", t); }
void WarningAlert(const char *t) { printf("warning alert: %s\n", t); }
void ErrorAlert(const wchar_t *) {}
void WarningAlert(const wchar_t *) {}
uint32 TimeToMacTime(time_t t) { return (uint32)t + 2082844800u; }
time_t MacTimeToTime(uint32 t) { return (time_t)t - 2082844800u; }

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s (errno %d)\n", __LINE__, #c, errno); } } while (0)

static bool there(const char *p) { struct stat st; return stat(p, &st) == 0; }
static bool make(const char *p, const char *text)
{
	int fd = open(p, O_WRONLY | O_CREAT | O_EXCL, 0666);
	if (fd < 0) return false;
	const bool ok = write(fd, text, strlen(text)) == (int)strlen(text);
	return close(fd) == 0 && ok;
}
static std::string text_of(const char *p)
{
	char b[256];
	int fd = open(p, O_RDONLY), n = fd < 0 ? 0 : read(fd, b, sizeof(b));
	if (fd >= 0) close(fd);
	return std::string(b, n > 0 ? n : 0);
}
static std::string host(const char *p) { return std::string(root) + p; }

static DWORD WINAPI let_go(void *h) { Sleep(60); CloseHandle((HANDLE)h); return 0; }
static HANDLE hold(const char *p)	// as an antivirus does, for 60 ms
{
	HANDLE h = CreateFileA(host(p).c_str(), GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	return h == INVALID_HANDLE_VALUE ? NULL : CreateThread(NULL, 0, let_go, h, 0, NULL);
}

int main(int argc, char **argv)
{
	// a scratch folder in the temporary folder
	char tmp[MAX_PATH];
	GetTempPathA(sizeof(tmp), tmp);
	snprintf(root, sizeof(root), "%ssss-files-%llu", tmp, (unsigned long long)time(NULL));
	extfs_init();
	// Wine has neither the read-only mark for its root user nor, always, the UTF-8 code page
	const bool wine = GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") != NULL;
	const bool utf8 = GetACP() == 65001;
	CHECK(utf8 || wine);
	struct stat st;
	CHECK(stat("", &st) == 0 && S_ISDIR(st.st_mode) && access("", W_OK) == 0);

	// what is not there; no folder made on the way
	CHECK(open("\\a", O_RDONLY) < 0 && errno == ENOENT);
	CHECK(open("\\no\\a", O_WRONLY | O_CREAT, 0666) < 0 && errno == ENOENT && !there("\\no"));
	CHECK(mkdir("\\no\\b", 0777) < 0 && errno == ENOENT && !there("\\no"));
	CHECK(remove("\\a") < 0 && errno == ENOENT);
	CHECK(rename("\\a", "\\b") < 0 && errno == ENOENT);

	// files
	CHECK(make("\\a", "first") && text_of("\\a") == "first");
	CHECK(!make("\\a", "second") && errno == EEXIST && text_of("\\a") == "first");
	CHECK(stat("\\A", &st) == 0 && st.st_size == 5 && !S_ISDIR(st.st_mode));		// (no case)
	int fd = open("\\a", O_RDWR | O_CREAT, 0666);			// kept as it is...
	CHECK(fd >= 0 && fstat(fd, &st) == 0 && st.st_size == 5);
	close(fd);
	fd = open("\\a", O_RDWR | O_CREAT | O_TRUNC, 0666);		// ... or emptied; read and written
	char b[4] = {0};
	CHECK(fd >= 0 && write(fd, "x\ny", 3) == 3 && lseek(fd, 0, SEEK_SET) == 0 && read(fd, b, 4) == 3 && !strcmp(b, "x\ny"));

	// an open file is renamed and moved, and goes on being written
	CHECK(mkdir("\\dir", 0777) == 0 && mkdir("\\dir", 0777) < 0 && errno == EEXIST);
	CHECK(rename("\\a", "\\b") == 0 && !there("\\a") && rename("\\b", "\\dir\\c") == 0);
	CHECK(write(fd, "z", 1) == 1);
	close(fd);
	CHECK(text_of("\\dir\\c") == "x\nyz");
	CHECK(rename("\\dir\\c", "\\dir\\C") == 0 && text_of("\\dir\\c") == "x\nyz");	// only the case

	// a rename replaces a file in one step (the "._" files are written so)
	CHECK(make("\\new", "new") && make("\\old", "old") && rename("\\new", "\\old") == 0 && text_of("\\old") == "new" && !there("\\new"));

	// a folder that is not empty stays, with what it holds
	CHECK(mkdir("\\dir\\sub", 0777) == 0 && make("\\dir\\sub\\f", "f"));
	CHECK(remove("\\dir") < 0 && errno == ENOTEMPTY && text_of("\\dir\\sub\\f") == "f" && there("\\dir\\c"));
	CHECK(!extfs_remove("\\dir") && errno == ENOTEMPTY && text_of("\\dir\\sub\\f") == "f");
	CHECK(remove("\\dir\\sub\\f") == 0 && remove("\\dir\\sub") == 0 && !there("\\dir\\sub"));

	// the read-only mark: a file is locked, a folder (Documents has it) is not
	CHECK(chmod("\\old", 0444) == 0 && stat("\\old", &st) == 0 && !(st.st_mode & 0222) && access("\\old", W_OK) < 0 && errno == EACCES);
	CHECK((wine || (open("\\old", O_RDWR) < 0 && errno == EACCES)) && chmod("\\old", 0666) == 0 && access("\\old", W_OK) == 0);
	SetFileAttributesA(host("\\dir").c_str(), FILE_ATTRIBUTE_READONLY);
	CHECK(stat("\\dir", &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 0222) && access("\\dir", W_OK) == 0 && make("\\dir\\d", "d"));
	CHECK(remove("\\dir\\d") == 0 && remove("\\dir\\c") == 0 && remove("\\dir") == 0 && !there("\\dir"));

	// dates, of a folder too
	CHECK(mkdir("\\dated", 0777) == 0);
	struct my_utimbuf ub = { 900000000, 1000000000 };
	CHECK(utime("\\dated", &ub) == 0 && stat("\\dated", &st) == 0 && st.st_mtime == 1000000000);
	CHECK(utime("\\old", &ub) == 0 && stat("\\old", &st) == 0 && st.st_mtime == 1000000000 && st.st_atime == 900000000);
	CHECK(remove("\\dated") == 0);

	// a file of 5 GB (nothing written: only its length)
	HANDLE h = CreateFileA(host("\\big").c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	DWORD n;
	DeviceIoControl(h, 0x900c4 /* FSCTL_SET_SPARSE */, NULL, 0, NULL, 0, &n, NULL);
	LARGE_INTEGER five;
	five.QuadPart = 5LL << 30;
	const bool grown = SetFilePointerEx(h, five, NULL, FILE_BEGIN) && SetEndOfFile(h);
	CloseHandle(h);
	off_t size = 0;
	fd = open("\\big", O_RDONLY);
	if (grown)
		CHECK(stat("\\big", &st) == 0 && st.st_size == five.QuadPart && extfs_fsize(fd, size) && size == 0x7fffffff);
	close(fd);
	CHECK(remove("\\big") == 0);

	// a file held for a moment by another program
	CHECK(make("\\held", "h"));
	HANDLE t = hold("\\held");
	CHECK(t && rename("\\held", "\\held2") == 0);
	WaitForSingleObject(t, INFINITE);
	t = hold("\\held2");
	CHECK(t && remove("\\held2") == 0 && !there("\\held2"));
	WaitForSingleObject(t, INFINITE);

	// a path longer than the buffers names nothing (it was written past their end)
	std::string deep;
	while (deep.size() < MAX_PATH_LENGTH - 4) deep += "\\folder";
	for (size_t l = MAX_PATH_LENGTH - 60; l < MAX_PATH_LENGTH; l++) {
		const std::string p = deep.substr(0, l);
		CHECK(!there(p.c_str()) && opendir(p.c_str()) == NULL && remove(p.c_str()) < 0);
	}

	// the folder's listing, its names as they are
	const char *accents = utf8 ? "\\\xc3\xa9t\xc3\xa9" : "\\e";		// "ete" with its accents
	CHECK(make(accents, "e") && mkdir("\\zone", 0777) == 0);
	std::string all;
	DIR *d = opendir("");
	for (struct dirent *de; d && (de = readdir(d)) != NULL; ) all += std::string(de->d_name) + "|";
	closedir(d);
	CHECK(all.find("old|") != std::string::npos && all.find(std::string(accents + 1) + "|") != std::string::npos && all.find("zone|") != std::string::npos && all[0] != '.');
	CHECK(remove(accents) == 0 && remove("\\zone") == 0 && remove("\\old") == 0);

	// "._" files that serve nothing any more, from the shared folder's top (r78)
	{
		const char *aside = "\\.macos\\Lost companions";
		CHECK(make("\\gone", "x") && make("\\here", "x") && mkdir("\\.macos", 0777) == 0);
		int f = open_rfork("\\gone", O_RDWR);
		CHECK(f >= 0 && extfs_write(f, (void *)"0123456789", 10) == 10);
		close_rfork("\\gone", f);
		f = open_rfork("\\here", O_RDWR);
		CHECK(f >= 0 && extfs_write(f, (void *)"0123456789", 10) == 10);
		close_rfork("\\here", f);
		CHECK(there("\\._gone") && there("\\._here") && DeleteFileA(host("\\gone").c_str()));
		extfs_tidy("", aside);
		CHECK(there("\\._gone") && !there(aside));
		extfs_tidy("", aside, time(NULL) + 8 * 86400);
		CHECK(!there("\\._gone") && there("\\._here") && there("\\.macos\\Lost companions\\gone.appledouble"));
		CHECK(remove("\\.macos\\Lost companions\\gone.appledouble") == 0 && remove(aside) == 0 && remove("\\.macos") == 0);
		CHECK(remove("\\._here") == 0 && remove("\\here") == 0);
	}

	extfs_exit();
	CHECK(RemoveDirectoryA(root));		// nothing left behind
	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
