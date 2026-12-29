/*
 *  test.c - one emulator at a time on a disk image (disk_lock.h, r89)
 *
 *  Each "emulator" is a program of its own: this one, started again with what
 *  to do. Built as C, as Ptolemy-Ports builds it, and as C++, as we do.
 *  Run: sh tools/disklock/run.sh
 */
#include "disk_lock.h"
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

static int bad, checks;
static void check(int ok, const char *what)
{
	checks++;
	bad += !ok;
	printf("%s  %s\n", ok ? "ok   " : "WRONG", what);
}

static const char *me;

/* Another emulator: takes the image, says what it got, keeps it until killed */
static pid_t other(const char *how, const char *image, char *got)
{
	int p[2];
	if (pipe(p) < 0)
		exit(2);
	const pid_t pid = fork();
	if (pid == 0) {
		dup2(p[1], 1);
		close(p[0]);
		close(p[1]);
		execl(me, me, how, image, (char *)NULL);
		_exit(127);
	}
	close(p[1]);
	*got = '?';
	if (read(p[0], got, 1) != 1)
		*got = '?';
	close(p[0]);
	return pid;
}
static void end(pid_t pid)
{
	kill(pid, SIGKILL);				/* a crash: nothing cleaned up */
	waitpid(pid, NULL, 0);
}
/* What a second emulator gets while the first (how1) has the image */
static char second(const char *how1, const char *how2, const char *image1, const char *image2)
{
	char g1, g2;
	const pid_t a = other(how1, image1, &g1), b = other(how2, image2, &g2);
	end(b);
	end(a);
	return g1 == 'Y' ? g2 : '!';
}

int main(int argc, char **argv)
{
	me = argv[0];
	if (argc == 3) {				/* the other emulator: "w"/"r" by the path, "W"/"R" its own open file */
		const int ro = argv[1][0] == 'r' || argv[1][0] == 'R';
		int fd;
		if (argv[1][0] == 'w' || argv[1][0] == 'r')
			fd = disk_lock_path(argv[2], ro);
#ifdef O_EXLOCK
		else if (argv[1][0] == 'X')	/* SheepShaver on macOS */
			fd = open(argv[2], O_RDWR | O_EXLOCK | O_NONBLOCK);
#endif
		else if ((fd = open(argv[2], (ro ? O_RDONLY : O_RDWR) | O_CLOEXEC)) >= 0 && disk_lock(fd, ro) < 0)
			fd = -2;
		if (argv[1][1] == 'c' && fork() == 0) {	/* and a program started from it, that lives on */
			close(1);
			execl("/bin/sleep", "sleep", "5", (char *)NULL);
			_exit(127);
		} else if (argv[1][1] == 'c')
			usleep(300000);			/* it is started: before, it is still this program's copy */
		if (write(1, fd >= 0 ? "Y" : "n", 1) != 1)
			return 1;
		for (;;)
			pause();
	}
	if (argc != 2)
		return 2;

	char image[1024], hard[1100], soft[1100], bundle[1100], token[1200], got;
	snprintf(image, sizeof(image), "%s/disk.dsk", argv[1]);
	snprintf(hard, sizeof(hard), "%s/hard.dsk", argv[1]);
	snprintf(soft, sizeof(soft), "%s/soft.dsk", argv[1]);
	snprintf(bundle, sizeof(bundle), "%s/disk.sparsebundle", argv[1]);
	snprintf(token, sizeof(token), "%s/token", bundle);
	close(open(image, O_CREAT | O_WRONLY, 0600));
	mkdir(bundle, 0700);
	close(open(token, O_CREAT | O_WRONLY, 0600));
	if (link(image, hard) < 0 || symlink(image, soft) < 0)
		return 2;

	const char *w[] = {"w", "W"}, *r[] = {"r", "R"};
	int i, j, ok = 1;
	for (i = 0; i < 2; i++) for (j = 0; j < 2; j++) ok &= second(w[i], w[j], image, image) == 'n';
	check(ok, "two writers: the second is refused (either routine, either order)");
	for (ok = 1, i = 0; i < 2; i++) for (j = 0; j < 2; j++) ok &= second(w[i], r[j], image, image) == 'n';
	check(ok, "a reader is refused while one writes");
	for (ok = 1, i = 0; i < 2; i++) for (j = 0; j < 2; j++) ok &= second(r[i], w[j], image, image) == 'n';
	check(ok, "a writer is refused while one reads");
	for (ok = 1, i = 0; i < 2; i++) for (j = 0; j < 2; j++) ok &= second(r[i], r[j], image, image) == 'Y';
	check(ok, "two readers share it");
	check(second("w", "W", image, hard) == 'n', "the same image by another name (hard link): refused");
	check(second("w", "W", soft, image) == 'n', "the same image by a symbolic link: refused");
	check(second("w", "w", bundle, bundle) == 'n', "a .sparsebundle: refused");
	check(second("w", "W", bundle, token) == 'n', "a .sparsebundle, by its token as ShapeShiftShaver opens it: refused");
	check(second("w", "w", image, bundle) == 'Y', "another image: free");
	end(other("w", image, &got));
	const int fd = disk_lock_path(image, 0);
	check(got == 'Y' && fd >= 0, "after a crash the image is free at once");
	const int again = disk_lock_path(image, 0);
	check(again == -2, "the same program twice on one image: refused");
	close(fd);
	end(other("wc", image, &got));
	const int after = disk_lock_path(image, 0);
	check(got == 'Y' && after >= 0, "a program started from the emulator does not keep the lock");
	close(after);
	check(disk_lock_path("/nowhere/x.dsk", 0) == -1, "no such file: said as such, not as a disk in use");
#ifdef O_EXLOCK
	check(second("X", "w", image, image) == 'n' && second("w", "X", image, image) == 'n',
	      "SheepShaver's lock on macOS (O_EXLOCK) and ours exclude each other");
#endif
	printf("%d checks, %d wrong\n", checks, bad);
	return bad != 0;
}
