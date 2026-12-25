/* Intel Macs: ports/nohv.c, for the Intel half of the program only (Xcode
   compiles each file for both; its flags: SheepShaver_Xcode8.xcodeproj) */
#ifdef __x86_64__
#include "../ports/nohv.c"
#include <sys/sysctl.h>
int pp_rosetta(void)						/* PP's is in its Objective-C file */
{
	int r = 0;
	size_t n = sizeof(r);
	return sysctlbyname("sysctl.proc_translated", &r, &n, NULL, 0) == 0 && r == 1;
}
#endif
