// disktest: runs the partition and volume checks of SheepShaver/src/disk.cpp
// (the part between its BEGIN/END markers) on image files. Linux or macOS:
//   sh run.sh        (builds, makes test images in /tmp, checks the answers)
#include <cstdio>
#include <cstring>
#include <cstdint>
typedef uint8_t uint8; typedef uint16_t uint16; typedef uint32_t uint32;
typedef uint64_t uint64; typedef int64_t loff_t_; 
#define loff_t loff_t_
#define D(x)
struct disk_drive_info { void *fh; loff_t start_byte; uint32 num_blocks; };
static size_t Sys_read(void *fh, void *buf, loff_t off, size_t len)
{
	FILE *f = (FILE *)fh;
	if (fseeko(f, off, SEEK_SET) != 0) return 0;
	return fread(buf, 1, len, f);
}
static loff_t SysGetFileSize(void *fh) { fseeko((FILE *)fh, 0, SEEK_END); return ftello((FILE *)fh); }
#include "checks.inc"
int main(int argc, char **argv)
{
	for (int i = 1; i < argc; i++) {
		FILE *f = fopen(argv[i], "rb");
		if (!f) { printf("%s: cannot open\n", argv[i]); continue; }
		disk_drive_info info = { f, 0, 0 };
		find_hfs_partition(info);
		const char *risk = volume_write_risk(f, info.start_byte);
		printf("%s start=%lld blocks=%u write=%s%s\n", strrchr(argv[i], '/') + 1,
			(long long)info.start_byte, info.num_blocks, risk ? risk : "ok",
			info.start_byte == 0 && holds_no_disk(f) ? " NO DISK" : "");	// (r84) a file: left alone
		fclose(f);
	}
	return 0;
}
