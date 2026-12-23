// Test of the CD player (BasiliskII/src/bincue.cpp, r79): an audio CD in a
// drive (open_cdda, a drive made up here: slow to start, scratched, taken
// out) and a .cue image, sample for sample; what Mac OS is told meanwhile.
// The sound output is SDL's "dummy", and the samples are asked for from here.
#include "sysdeps.h"
#include "my_sdl.h"
#include "bincue.h"
#include <string>
#include <vector>
#include <atomic>
#include <dirent.h>

using std::string;
using std::vector;

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

enum { PLAYING = 0x11, PAUSED = 0x12, DONE = 0x13, ERR = 0x14, IDLE = 0x15 };
static const int SECTOR = 2352, BLOCK = 4096;

// What the disc holds at a byte of a sector: never 0 (0 = the player's silence)
static uint8 on_disc(uint32 lba, int at)
{
	const uint8 v = (uint8)(lba * 31 + at * 7 + (lba >> 8) * 13 + (at >> 8));
	return v ? v : 1;
}

struct Drive {
	std::atomic<int> reads, closed, bad;
	std::atomic<bool> out;
	int first_ms, each_ms, scratch_from, scratch_to;	// scratch_to not included
	uint32 last;										// sectors on the disc
};

static bool drive_read(void *d, uint32 lba, uint32 count, uint8 *buf)
{
	Drive *v = (Drive *)d;
	SDL_Delay(v->reads++ == 0 ? v->first_ms : v->each_ms);
	if (v->out || count > 27 || lba + count > v->last)	// 27 sectors: 64 KB, Windows's most
		return false;
	for (uint32 i = 0; i < count; i++) {
		if ((int)(lba + i) >= v->scratch_from && (int)(lba + i) < v->scratch_to) {
			memset(buf, 0x55, count * SECTOR);			// what a drive leaves is not to be played
			return false;
		}
		for (int k = 0; k < SECTOR; k++)
			buf[i * SECTOR + k] = on_disc(lba + i, k);
	}
	return true;
}

static void drive_close(void *d, int bad)
{
	((Drive *)d)->closed++;
	((Drive *)d)->bad = bad;
}

static void drive(Drive &d, uint32 last)
{
	d.reads = d.closed = d.bad = 0;
	d.out = false;
	d.first_ms = 0; d.each_ms = 0;
	d.scratch_from = d.scratch_to = -1;
	d.last = last;
}

// Table of contents, as SysCDReadTOC gives it: starts in frames (150 = the
// program's start), data tracks marked with a minus sign, the last is the lead-out
static vector<uint8> toc(const vector<int> &starts)
{
	vector<uint8> t(804, 0);
	const int n = (int)starts.size() - 1;
	t[0] = (n * 8 + 10) >> 8; t[1] = n * 8 + 10;
	t[2] = 1; t[3] = n;
	for (int i = 0; i <= n; i++) {
		uint8 *p = &t[4 + i * 8];
		const int f = abs(starts[i]);
		p[1] = 0x10 | (starts[i] < 0 ? 4 : 0);
		p[2] = i == n ? 0xaa : i + 1;
		p[5] = f / 4500; p[6] = f / 75 % 60; p[7] = f % 75;
	}
	return t;
}

static bool play(void *cd, int from, int to)
{
	return CDPlay_bincue(cd, from / 4500, from / 75 % 60, from % 75, to / 4500, to / 75 % 60, to % 75);
}

static int status(void *cd, int *track = NULL, int *abs = NULL, int *rel = NULL)
{
	uint8 p[16];
	memset(p, 0xee, sizeof(p));
	if (!GetPosition_bincue(cd, p))
		return -1;
	if (track) *track = p[6];
	if (abs) *abs = (p[9] * 60 + p[10]) * 75 + p[11];
	if (rel) *rel = (p[13] * 60 + p[14]) * 75 + p[15];
	return p[1];
}

// The sound's thread: one block
static void block(vector<uint8> &all, int vol = 128)
{
	uint8 b[BLOCK];
	memset(b, 0, sizeof(b));
	MixAudio_bincue(b, sizeof(b), vol);
	all.insert(all.end(), b, b + sizeof(b));
}

// Plays until it stops (or blocks_max blocks), at the drive's pace
static vector<uint8> listen(void *cd, int blocks_max = 1 << 30)
{
	vector<uint8> all;
	for (int i = 0; i < blocks_max && status(cd) == PLAYING; i++) {
		block(all);
		if (i % 4 == 0)
			SDL_Delay(1);
	}
	return all;
}

// The samples heard, silence taken out, are the disc's from "from" on (frames
// from the disc's start, 150 = program); returns how many bytes were right
static size_t matches(const vector<uint8> &heard, int from, size_t &wrong, int skip_from = -1, int skip_to = -1)
{
	size_t at = 0;
	wrong = 0;
	for (size_t i = 0; i < heard.size(); i++) {
		if (!heard[i])
			continue;
		uint32 lba = from - 150 + at / SECTOR;
		if ((int)lba == skip_from) {
			at += (skip_to - skip_from) * SECTOR;
			lba = skip_to;
		}
		if (heard[i] != on_disc(lba, at % SECTOR))
			wrong++;
		at++;
	}
	return at;
}

static int open_files(void)
{
	int n = 0;
	if (DIR *d = opendir("/proc/self/fd")) {
		while (readdir(d)) n++;
		closedir(d);
	}
	return n;
}

static void silent(void *, uint8 *s, int n) { memset(s, 0, n); }

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
	SDL_Init(SDL_INIT_AUDIO);
	SDL_AudioSpec sp;
	memset(&sp, 0, sizeof(sp));
	sp.freq = 44100; sp.format = AUDIO_S16LSB; sp.channels = 2; sp.samples = 1024; sp.callback = silent;
	CHECK(SDL_OpenAudio(&sp, NULL) == 0);			// (never started: it gives SDL_MixAudio its format)

	Drive d;
	const vector<int> album = { 150, 150 + 200, 150 + 500, 150 + 900 };	// three songs, 12 s
	size_t wrong, n;
	int tr, ab, re;

	// No sound output yet: nobody plays, and the drive is given back
	drive(d, 900);
	InitBinCue();
	CHECK(open_cdda(&toc(album)[0], drive_read, drive_close, &d) == NULL && d.closed == 1);
	OpenAudio_bincue(44100, AUDIO_S16LSB, 2, 0);

	// 1. The whole disc, from a drive that needs 0.3 s to start: all of it, once, in order
	drive(d, 900);
	d.first_ms = 300; d.each_ms = 3;
	void *cd = open_cdda(&toc(album)[0], drive_read, drive_close, &d);
	CHECK(cd != NULL);
	SDL_Delay(20);
	CHECK(d.reads == 0);								// not a turn before Play
	CHECK(status(cd) == IDLE || status(cd) == 0);
	CHECK(play(cd, 150, 1050));
	vector<uint8> h = listen(cd);
	n = matches(h, 150, wrong);
	CHECK(wrong == 0 && n == 900u * SECTOR);
	CHECK(status(cd, &tr, &ab, &re) == DONE && tr == 3 && ab == 1049 && re == 399);	// its last sector, not the lead-out
	// ... and at the pace of a sound card, from a slow drive (0.1 s for each third
	// of a second of sound): silent while it starts, and never after
	CDStop_bincue(cd);
	d.each_ms = 100;
	CHECK(play(cd, 650, 800));
	h.clear();
	const uint32 t0 = SDL_GetTicks();
	for (int i = 0; status(cd) == PLAYING && i < 400; i++) {
		block(h);
		while ((SDL_GetTicks() - t0) * 176.4 < h.size())
			SDL_Delay(1);
	}
	n = matches(h, 650, wrong);
	size_t start = 0;
	while (start < h.size() && !h[start])
		start++;
	CHECK(wrong == 0 && n == 150u * SECTOR);
	size_t end = h.size();
	while (end > start && !h[end - 1])
		end--;
	const size_t gap = end - start - n;				// silence between the first and the last sample heard
	CHECK(gap == 0);
	printf("slow drive: heard after %.2f s, %u bytes of silence after that\n", start / 176400.0, (unsigned)gap);
	d.each_ms = 3;

	// 2. One song, its position, pause and go on: nothing lost, nothing twice
	CHECK(play(cd, 350, 650));
	h = listen(cd, 100);
	CHECK(status(cd, &tr, &ab, &re) == PLAYING && tr == 2 && ab == re + 350 && re > 0);
	CHECK(CDPause_bincue(cd) && status(cd) == PAUSED);
	vector<uint8> q;
	block(q); block(q);
	CHECK(matches(q, 150, wrong) == 0);					// nothing heard
	const int held = ab;
	CHECK(status(cd, &tr, &ab) == PAUSED && ab == held);
	CHECK(CDResume_bincue(cd) && status(cd) == PLAYING);
	q = listen(cd);
	h.insert(h.end(), q.begin(), q.end());
	n = matches(h, 350, wrong);
	CHECK(wrong == 0 && n == 300u * SECTOR && status(cd, &tr, &ab) == DONE && tr == 2 && ab == 649);

	// 3. Another song while one plays; the first sector of a song is that song's
	CHECK(play(cd, 150, 350));
	listen(cd, 30);
	CHECK(play(cd, 650, 1050) && status(cd, &tr, &ab, &re) == PLAYING && tr == 3 && re == 0);
	h = listen(cd);
	n = matches(h, 650, wrong);
	CHECK(wrong == 0 && n == 400u * SECTOR);

	// 4. A few sectors further (still held), and back
	CHECK(play(cd, 150, 1050));
	listen(cd, 60);
	CHECK(play(cd, 200, 300));
	n = matches(listen(cd), 200, wrong);
	CHECK(wrong == 0 && n == 100u * SECTOR);

	// 5. Before the first song, beyond the end, a stop beyond the end
	CHECK(play(cd, 0, 200));
	n = matches(listen(cd), 150, wrong);
	CHECK(wrong == 0 && n == 50u * SECTOR);
	CHECK(!play(cd, 1050, 1100) && !play(cd, 5000, 6000));
	CHECK(play(cd, 1000, 9000));
	n = matches(listen(cd), 1000, wrong);
	CHECK(wrong == 0 && n == 50u * SECTOR && status(cd) == DONE);

	// 6. Volume: the disc's own, and Mac OS's
	CHECK(play(cd, 150, 1050));
	listen(cd, 40);
	q.clear(); block(q, 0);
	CHECK(matches(q, 150, wrong) == 0);
	CDSetVol_bincue(cd, 0, 0);
	q.clear(); block(q, 128);
	CHECK(matches(q, 150, wrong) == 0);
	uint8 l = 9, r = 9;
	CDGetVol_bincue(cd, &l, &r);
	CHECK(l == 0 && r == 0);
	CDSetVol_bincue(cd, 255, 255);
	CDGetVol_bincue(cd, &l, &r);
	CHECK(l == 255 && r == 255);
	q.clear(); block(q, 128);
	CHECK(matches(q, 150, wrong) > 0);

	// 7. Fast forward and back, to the ends
	CHECK(CDScan_bincue(cd, 0, 2, 0, false));
	q = listen(cd, 4000);
	CHECK(status(cd) == DONE && matches(q, 150, wrong) > 0);
	CHECK(CDScan_bincue(cd, 0, 12, 0, true));
	q = listen(cd, 4000);
	CHECK(status(cd) == DONE && matches(q, 150, wrong) > 0);
	CHECK(!CDScan_bincue(cd, 9, 0, 0, false));

	// 8. The sound output opened again (another rate asked by Mac OS) while playing
	CHECK(play(cd, 350, 650));
	h = listen(cd, 50);
	CloseAudio_bincue();
	block(h);
	OpenAudio_bincue(44100, AUDIO_S16LSB, 2, 0);
	q = listen(cd);
	h.insert(h.end(), q.begin(), q.end());
	n = matches(h, 350, wrong);
	CHECK(wrong == 0 && n == 300u * SECTOR);
	close_bincue(cd);
	CHECK(d.closed == 1 && d.bad == 0);

	// 9. A scratch: silence for its sectors, everything else heard; counted
	drive(d, 900);
	d.scratch_from = 101; d.scratch_to = 103;
	cd = open_cdda(&toc(album)[0], drive_read, drive_close, &d);
	CHECK(play(cd, 150, 1050));
	h = listen(cd);
	n = matches(h, 150, wrong, 101, 103);
	CHECK(wrong == 0 && n == 900u * SECTOR && status(cd) == DONE);
	close_bincue(cd);
	CHECK(d.bad == 2);

	// 10. The disc cannot be read: said so in a moment, and tried again at the next Play
	drive(d, 900);
	d.out = true;
	cd = open_cdda(&toc(album)[0], drive_read, drive_close, &d);
	CHECK(play(cd, 150, 1050));
	h = listen(cd, 5000);
	CHECK(status(cd) == ERR && matches(h, 150, wrong) == 0);
	d.out = false;
	CHECK(play(cd, 150, 250));
	n = matches(listen(cd), 150, wrong);
	CHECK(wrong == 0 && n == 100u * SECTOR);

	// 11. Closed while playing, the drive in the middle of a slow reading
	d.each_ms = 200;
	CHECK(play(cd, 650, 1050));
	block(h);
	SDL_Delay(20);
	CHECK(cdda_reading(cd));
	close_bincue(cd);
	CHECK(d.closed == 1);
	block(h);											// the sound's thread goes on without it
	CHECK(!HaveAudioToMix_bincue());

	// 12. A data track first (many games): refused, its songs played
	drive(d, 900);
	cd = open_cdda(&toc({ -150, 350, 650, 1050 })[0], drive_read, drive_close, &d);
	CHECK(!play(cd, 150, 350) && play(cd, 350, 650));
	n = matches(listen(cd), 350, wrong);
	CHECK(wrong == 0 && n == 300u * SECTOR);
	close_bincue(cd);
	// data only, an empty table, nonsense: no player, the drive given back each time
	drive(d, 900);
	CHECK(open_cdda(&toc({ -150, 1050 })[0], drive_read, drive_close, &d) == NULL && d.closed == 1);
	CHECK(open_cdda(&vector<uint8>(804, 0)[0], drive_read, drive_close, &d) == NULL && d.closed == 2);
	CHECK(open_cdda(&vector<uint8>(804, 0xff)[0], drive_read, drive_close, &d) == NULL && d.closed == 3);
	CHECK(open_cdda(&toc({ 150, 700, 400 })[0], drive_read, drive_close, &d) == NULL && d.closed == 4);

	// 13. A .cue image (its counting starts at 0, not 150): words before FILE and unknown ones
	const string T = argc > 1 ? argv[1] : ".";
	const string bin = T + "/disc.bin", cue = T + "/disc.CUE";
	FILE *f = fopen(bin.c_str(), "wb");
	CHECK(f != NULL);
	for (int lba = 0; lba < 900; lba++)
		for (int k = 0; k < SECTOR; k++)
			fputc(on_disc(lba, k), f);
	fclose(f);
	f = fopen(cue.c_str(), "wb");
	fprintf(f, "REM GENRE Test\r\nPERFORMER \"Nobody\"\r\nTITLE \"Three songs\"\r\nFILE \"disc.bin\" BINARY\r\n"
			"  TRACK 01 AUDIO\r\n    TITLE \"One\"\r\n    FLAGS DCP\r\n    INDEX 01 00:00:00\r\n"
			"  TRACK 02 AUDIO\r\n    INDEX 01 00:02:50\r\n  TRACK 03 AUDIO\r\n    INDEX 01 00:06:50\r\n");
	fclose(f);
	const int files = open_files();
	cd = open_bincue(cue.c_str());
	CHECK(cd != NULL);
	uint8 t[804];
	CHECK(readtoc_bincue(cd, t) && t[2] == 1 && t[3] == 3 && t[4 + 2 * 8 + 6] == 6 && t[4 + 2 * 8 + 7] == 50);
	CHECK(play(cd, 200, 500) && status(cd, &tr, NULL, &re) == PLAYING && tr == 2 && re == 0);
	n = matches(listen(cd), 350, wrong);				// (matches() counts 150 for the start)
	CHECK(wrong == 0 && n == 300u * SECTOR);
	CHECK(play(cd, 0, 900));
	n = matches(listen(cd), 150, wrong);
	CHECK(wrong == 0 && n == 900u * SECTOR && status(cd, &tr, &ab) == DONE && tr == 3 && ab == 899);
	CHECK(!play(cd, 900, 1000));
	close_bincue(cd);
	CHECK(open_files() == files);
	CHECK(open_bincue(bin.c_str()) == NULL && open_bincue((T + "/none.cue").c_str()) == NULL && open_bincue("") == NULL);
	f = fopen(cue.c_str(), "wb");						// silence that is not in the file (PREGAP): 2 s before song 2
	fprintf(f, "FILE \"disc.bin\" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nPREGAP 00:02:00\nINDEX 01 00:06:00\n");
	fclose(f);
	cd = open_bincue(cue.c_str());
	CHECK(cd && readtoc_bincue(cd, t) && t[4 + 2 * 8 + 2] == 0xaa && t[4 + 2 * 8 + 6] == 14 && t[4 + 2 * 8 + 7] == 0);
	CHECK(play(cd, 0, 1050));
	h = listen(cd);
	n = matches(h, 150, wrong);
	CHECK(wrong == 0 && n == 900u * SECTOR && h.size() >= 1050u * SECTOR && h.size() < 1050u * SECTOR + 2 * BLOCK);
	close_bincue(cd);
	f = fopen(cue.c_str(), "wb");						// a sheet for a file that is too short
	fprintf(f, "FILE \"disc.bin\" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 01 60:00:00\n");
	fclose(f);
	CHECK(open_bincue(cue.c_str()) == NULL && open_files() == files);

	SDL_CloseAudio();
	ExitBinCue();
	close_bincue(NULL);
	SDL_Quit();
	printf("cdaudio: %d checks, %d failure(s)\n", checks, fails);
	return fails != 0;
}
