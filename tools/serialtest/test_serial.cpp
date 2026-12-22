// test_serial.cpp - BasiliskII/src/Unix/serial_unix.cpp alone, on a pseudo
// terminal (ShapeShiftShaver r77). No Mac OS needed: this file plays the
// Device Manager. Build and run: sh tools/serialtest/run.sh
// What it checks: a read that gets data, KillIO with nothing arriving, KillIO
// just after the data came (before SerialInterrupt ran), Close with a read
// pending, a zero-length read, a write, and the parity bits.
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "prefs.h"
#include "serial.h"
#include "serial_defs.h"
#include <pthread.h>
#include <pty.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>

uint8 *gZeroPage, *gKernelData;				// the engine that never uses address 0 (not used here)
SERDPort *the_serd_port[2];
static char port_name[128];
const char *PrefsFindString(const char *name, int) { return strcmp(name, "seriala") == 0 ? port_name : NULL; }
void Set_pthread_attr(pthread_attr_t *attr, int) { pthread_attr_init(attr); }
volatile uint32 InterruptFlags = 0;
void SetInterruptFlag(uint32 f) { __atomic_fetch_or(&InterruptFlags, f, __ATOMIC_SEQ_CST); }
void TriggerInterrupt(void) {}

// What the port is set to, as asked: a pseudo terminal itself refuses parity
static struct termios asked;
extern "C" int __real_tcsetattr(int fd, int act, const struct termios *t);
extern "C" int __wrap_tcsetattr(int fd, int act, const struct termios *t) { asked = *t; return __real_tcsetattr(fd, act, t); }

static int bad = 0;
static const char *step = "";
static void check(bool ok, const char *what) { printf("  %s  %s: %s\n", ok ? "ok  " : "BAD ", step, what); if (!ok) bad++; }

// A step that must end within 3 s (the old code waited for ever)
template <class F> static bool in_time(F f)
{
	struct job { F *f; volatile bool done; static void *run(void *p) { job *j = (job *)p; (*j->f)(); j->done = true; return NULL; } };
	static job j; j.f = &f; j.done = false;
	pthread_t t; pthread_create(&t, NULL, job::run, &j);
	for (int i = 0; i < 300 && !j.done; i++) usleep(10000);
	return j.done;
}

int main()
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int master, slave;
	struct termios raw;
	if (openpty(&master, &slave, port_name, NULL, NULL) < 0) { perror("openpty"); return 2; }
	tcgetattr(slave, &raw); cfmakeraw(&raw); tcsetattr(slave, TCSANOW, &raw);
	uint8 *mem = (uint8 *)mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
	const uint32 base = Host2MacAddr(mem), pb = base + 0x100, buf = base + 0x400, dt = base + 0x800, dce = base + 0xc00;

	SerialInit();
	SERDPort *p = the_serd_port[0];
	p->input_dt = dt; p->output_dt = dt + SIZEOF_serdt;
	p->read_pending = p->read_done = p->write_pending = p->write_done = false;
	WriteMacInt32(pb + ioBuffer, buf);
	WriteMacInt32(pb + ioReqCount, 16);

	step = "open";
	check(p->open(baud9600 | data8 | stop10 | noParity) == noErr, "port opened");

	step = "read";
	p->prime_in(pb, dce);
	if (write(master, "hello", 5) != 5) return 2;
	for (int i = 0; i < 200 && !p->read_done; i++) usleep(10000);
	check(p->read_done && ReadMacInt32(pb + ioActCount) == 5 && memcmp(mem + 0x400, "hello", 5) == 0, "5 bytes received");
	p->read_pending = p->read_done = false;		// SerialInterrupt's part

	step = "KillIO, nothing arrives";
	p->prime_in(pb, dce);
	usleep(100000);
	check(in_time([&]{ p->control(pb, dce, 1); }), "comes back");
	if (bad) goto end;							// (the old code: its thread is lost)
	check((int16)ReadMacInt16(pb + ioResult) == abortErr && !p->read_pending, "request ended with abortErr");

	step = "KillIO just after the data";
	WriteMacInt16(pb + ioResult, 1);
	p->prime_in(pb, dce);
	if (write(master, "x", 1) != 1) return 2;
	for (int i = 0; i < 200 && !p->read_done; i++) usleep(10000);
	check(in_time([&]{ p->control(pb, dce, 1); }), "comes back");
	check(!p->read_pending && !p->read_done, "nothing left pending");

	step = "zero-length read";
	WriteMacInt32(pb + ioReqCount, 0);
	p->prime_in(pb, dce);
	for (int i = 0; i < 100 && !p->read_done; i++) usleep(10000);
	check(p->read_done, "ends at once");
	p->read_pending = p->read_done = false;
	WriteMacInt32(pb + ioReqCount, 16);

	step = "write";
	memcpy(mem + 0x400, "0123456789abcdef", 16);
	p->prime_out(pb, dce);
	for (int i = 0; i < 200 && !p->write_done; i++) usleep(10000);
	{
		char got[32]; const int n = read(master, got, sizeof(got));
		check(p->write_done && n == 16 && memcmp(got, "0123456789abcdef", 16) == 0, "16 bytes sent");
	}
	p->write_pending = p->write_done = false;

	step = "parity";
	{
		WriteMacInt16(pb + csParam, baud9600 | data7 | stop10 | evenParity);
		p->control(pb, dce, kSERDConfiguration);
		check((asked.c_cflag & PARENB) && !(asked.c_cflag & PARODD), "7 bits, even: PARENB");
		WriteMacInt16(pb + csParam, baud9600 | data7 | stop10 | oddParity);
		p->control(pb, dce, kSERDConfiguration);
		check((asked.c_cflag & PARENB) && (asked.c_cflag & PARODD), "7 bits, odd: PARENB, PARODD");
		WriteMacInt16(pb + csParam, baud9600 | data8 | stop10 | noParity);
		p->control(pb, dce, kSERDConfiguration);
		check(!(asked.c_cflag & PARENB), "8 bits, none: PARENB off");
	}

	step = "Close, read pending";
	p->prime_in(pb, dce);
	usleep(100000);
	check(in_time([&]{ p->close(); }), "comes back");
end:
	printf("%s\n", bad ? "FAILED" : "all right");
	_exit(bad != 0);
}
