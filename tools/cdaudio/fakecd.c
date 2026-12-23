/* A drive with an audio CD for a computer that has none (Linux, lab only):
 *   gcc -shared -fPIC -o fakecd.so fakecd.c -ldl
 *   FAKECD=disc.bin FAKECD_TRACKS="0 750 1500" LD_PRELOAD=./fakecd.so ShapeShiftShaver
 * (settings: cdrom /dev/cdrom). disc.bin: sectors of 2352 bytes; the numbers:
 * each song's first sector. It answers as the kernel's sr driver does: the
 * table of contents, 0.8 s to start turning, 0.15 s to go elsewhere, one
 * request at a time, EIO for data, "play" accepted and never heard, no eject
 * while a second handle holds the drive. Under Wine too (the Windows
 * version): dosdevices/d:: a link to disc.bin, "d:"="cdrom" in the registry's
 * HKLM\\Software\\Wine\\Drives, and FAKECD_WIN=1 (Windows ejects anyway). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/cdrom.h>
#include <linux/fs.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define DEV "/dev/cdrom"
static int out;									/* the tray is open */
static unsigned at = ~0u;						/* where its head is */
static pthread_mutex_t drive = PTHREAD_MUTEX_INITIALIZER;
#define REAL(name) ((__typeof__(&name))dlsym(RTLD_NEXT, #name))

static int mine(int fd)							/* a handle on disc.bin, however it came */
{
	static struct stat d; struct stat st;
	if (!d.st_ino && (!getenv("FAKECD") || REAL(stat)(getenv("FAKECD"), &d))) return 0;
	return !REAL(fstat)(fd, &st) && st.st_ino == d.st_ino && st.st_dev == d.st_dev;
}

static int handles(void) { int n = 0, fd; for (fd = 0; fd < 1024; fd++) n += mine(fd); return n; }

static int open_it(int flags) { return REAL(open)(getenv("FAKECD"), O_RDONLY | (flags & O_CLOEXEC)); }

int open(const char *p, int flags, ...)
{
	va_list a; va_start(a, flags); int mode = flags & O_CREAT ? va_arg(a, int) : 0; va_end(a);
	return strcmp(p, DEV) ? REAL(open)(p, flags, mode) : open_it(flags);
}

int open64(const char *p, int flags, ...)
{
	va_list a; va_start(a, flags); int mode = flags & O_CREAT ? va_arg(a, int) : 0; va_end(a);
	return strcmp(p, DEV) ? REAL(open64)(p, flags, mode) : open_it(flags);
}

/* (what the compiler's checks make of open and read) */
int __open_2(const char *p, int flags) { return open(p, flags); }
int __open64_2(const char *p, int flags) { return open64(p, flags); }

ssize_t read(int fd, void *b, size_t n)
{
	if (mine(fd)) { errno = EIO; return -1; }		/* no data on an audio CD */
	return REAL(read)(fd, b, n);
}

ssize_t __read_chk(int fd, void *b, size_t n, size_t room) { return n > room ? (abort(), 0) : read(fd, b, n); }

int fstat(int fd, struct stat *st)
{
	int r = REAL(fstat)(fd, st);
	if (!r && mine(fd)) { st->st_mode = S_IFBLK | 0660; st->st_rdev = makedev(11, 0); }
	return r;
}

int stat(const char *p, struct stat *st)
{
	if (strcmp(p, DEV)) return REAL(stat)(p, st);
	memset(st, 0, sizeof(*st)); st->st_mode = S_IFBLK | 0660; st->st_rdev = makedev(11, 0);
	return 0;
}
int fstat64(int fd, struct stat64 *st) { return fstat(fd, (struct stat *)st); }
int stat64(const char *p, struct stat64 *st) { return stat(p, (struct stat *)st); }

static int starts[100], tracks;
static unsigned sectors(void) { struct stat st; REAL(stat)(getenv("FAKECD"), &st); return st.st_size / 2352; }

int ioctl(int fd, unsigned long req, ...)
{
	va_list a; va_start(a, req); void *arg = va_arg(a, void *); va_end(a);
	if (!mine(fd)) return REAL(ioctl)(fd, req, arg);
	if (!tracks) {
		char *s = strdup(getenv("FAKECD_TRACKS") ? getenv("FAKECD_TRACKS") : "0"), *t;
		for (t = strtok(s, " "); t && tracks < 99; t = strtok(NULL, " ")) starts[tracks++] = atoi(t);
	}
	pthread_mutex_lock(&drive);						/* one request at a time */
	int r = 0;
	if (out && req != CDROM_GET_CAPABILITY && req != CDROM_DRIVE_STATUS && req != CDROM_LOCKDOOR) { errno = ENOMEDIUM; r = -1; }
	else switch (req) {
	case CDROM_GET_CAPABILITY: r = CDC_DRIVE_STATUS | CDC_MEDIA_CHANGED | CDC_PLAY_AUDIO | CDC_LOCK; break;
	case CDROM_DRIVE_STATUS: r = out ? CDS_TRAY_OPEN : CDS_DISC_OK; break;
	case CDROM_MEDIA_CHANGED: r = 0; break;
	case CDROMREADTOCHDR: { struct cdrom_tochdr *h = arg; h->cdth_trk0 = 1; h->cdth_trk1 = tracks; break; }
	case CDROMREADTOCENTRY: {
		struct cdrom_tocentry *e = arg; int n = e->cdte_track;
		unsigned lba = (n == CDROM_LEADOUT ? sectors() : (unsigned)starts[n - 1]) + 150;
		e->cdte_adr = 1; e->cdte_ctrl = 0;
		e->cdte_addr.msf.minute = lba / 4500; e->cdte_addr.msf.second = lba / 75 % 60; e->cdte_addr.msf.frame = lba % 75;
		break; }
	case CDROMSUBCHNL: { struct cdrom_subchnl *c = arg; memset(c, 0, sizeof(*c)); c->cdsc_audiostatus = CDROM_AUDIO_NO_STATUS; break; }
	case CDROMREADAUDIO: {
		struct cdrom_read_audio *q = arg; const unsigned lba = q->addr.lba, n = q->nframes;
		if (q->addr_format != CDROM_LBA || n < 1 || n > CD_FRAMES) { errno = EINVAL; r = -1; break; }
		usleep(at == ~0u ? 800000 : at == lba ? 15000 : 150000);
		at = lba + n;
		if (pread(fd, q->buf, n * 2352, (off_t)lba * 2352) != (ssize_t)(n * 2352)) { errno = EIO; r = -1; }
		break; }
	case CDROMEJECT:
		if (handles() > 1 && !getenv("FAKECD_WIN")) { errno = EBUSY; r = -1; } else out = 1;
		fprintf(stderr, "fakecd: eject, %d handle(s): %s\n", handles(), r ? "refused (EBUSY)" : "done");
		break;
	case BLKGETSIZE: *(long *)arg = sectors() * 4; break;
	default: break;									/* play, pause, volume...: accepted, never heard */
	}
	pthread_mutex_unlock(&drive);
	return r;
}
