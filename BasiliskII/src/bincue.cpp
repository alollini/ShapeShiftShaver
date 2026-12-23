/*
 *  Copyright (C) 2002-2010  The DOSBox Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

/* Geoffrey Brown 2010
 * Includes ideas from dosbox src/dos/cdrom_image.cpp 
 *
 * Limitations:	1) cue files must reference single bin file
 *              2) only supports raw mode1 data and audio
 *              3) no support for audio flags
 *              4) requires SDL audio or OS X core audio
 *              5) limited cue file keyword support
 *
 * Creating cue/bin files:
 * 	cdrdao read-cd --read-raw --paranoia 3 foo.toc
 *  toc2cue foo.toc
 */

#include "sysdeps.h"
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <libgen.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

#include <algorithm>
#include <list>

#ifdef OSX_CORE_AUDIO
#include "../MacOSX/MacOSX_sound_if.h"
static int bincue_core_audio_callback(void);
#endif

#ifdef USE_SDL_AUDIO
#include "my_sdl.h"
#endif

#ifdef WIN32
#define bzero(b,len) (memset((b), '\0', (len)), (void) 0)  
#define bcopy(b1,b2,len) (memmove((b2), (b1), (len)), (void) 0)
#endif

#include "bincue.h"
#define DEBUG 0
#include "debug.h"

#define MAXTRACK 100
#define MAXLINE 512
#define CD_FRAMES 75
//#define RAW_SECTOR_SIZE		2352
//#define COOKED_SECTOR_SIZE	2048

// Bits of Track Control Field -- These are standard for scsi cd players

#define PREMPHASIS 0x1
#define COPY	   0x2
#define DATA	   0x4
#define AUDIO	   0
#define FOURTRACK  0x8

// Audio status -- These are standard for scsi cd players

#define CDROM_AUDIO_INVALID    0x00
#define CDROM_AUDIO_PLAY       0x11
#define CDROM_AUDIO_PAUSED     0x12
#define CDROM_AUDIO_COMPLETED  0x13
#define CDROM_AUDIO_ERROR      0x14
#define CDROM_AUDIO_NO_STATUS  0x15

typedef unsigned char uint8;

// cuefiles can be challenging as some information is
// implied.  For example, there may a pregap (also postgap)
// of silence that must be generated.  Here we implement
// only the pregap.

typedef struct {
	int number;
	unsigned int start;	// Track start in frames
	unsigned int length;	// Track length in frames
	loff_t fileoffset;		// Track frame start within file
	unsigned int pregap;	// Silence in frames to generate
	unsigned int postgap;	// Silence in frames to generate at end
	unsigned char tcf;		// Track control field
} Track;

typedef struct {
	char *binfile;			// Binary file name
	unsigned int length;	// file length in frames
	int binfh;				// binary file handle
	int tcnt;				// number of tracks
	Track tracks[MAXTRACK]; // Track management
	int raw_sector_size;	// Raw bytes to read per sector
	int cooked_sector_size; // Actual data bytes per sector (depends on Mode)
	int header_size;		// Number of bytes used in header
	int big_endian_audio;   // Expect raw audio samples in big-endian format
} CueSheet;

#if defined(USE_SDL_AUDIO) && !SDL_VERSION_ATLEAST(3, 0, 0)
#define HAVE_CDDA 1
struct CDReader;				// sound read from a drive (r79), below
#endif

typedef struct CDPlayer {
	CueSheet *cs;				// cue sheet to play from
	int audiofh;				// file handle for audio data
#ifdef HAVE_CDDA
	CDReader *reader;			// a real disc: its sectors come from here, not from audiofh
#endif
	unsigned int audioposition; // current position from audiostart (bytes)
	unsigned int audiostart;	// start position if playing (frame)
	unsigned int audioend;		// end position if playing (frames)
	unsigned int silence;		// pregap (silence) bytes
	unsigned char audiostatus;	// See defines above for status
	uint8 volume_left;			// CD player volume (left)
	uint8 volume_right;			// CD player volume (right)
	uint8 volume_mono;			// CD player single-channel volume
	loff_t fileoffset;			// offset from file beginning to audiostart
	bool audio_enabled;			// audio initialized for this player?
	bool scanning;				// is there currently scanning in progress
	int reverse;                // for scanning, 0=forward, 1=reverse
#ifdef OSX_CORE_AUDIO
	OSXsoundOutput soundoutput;
#endif
#ifdef USE_SDL_AUDIO
	SDL_AudioStream *stream;
#endif
} CDPlayer;

// Minute,Second,Frame data type

typedef struct {
	int m, s, f; // note size matters since we scan for %d !
} MSF;

// Parser State

static unsigned int totalPregap;
static unsigned int prestart;

// Current audio output settings

struct OutputSettings {
	int freq;
	int format; // SDL format
	int channels;
};

static bool have_current_output_settings = false;
static OutputSettings current_output_settings;

// Audio System Variables

static uint8 silence_byte;

// CD Player state; multiple players supported through list

static std::list<CDPlayer*> players;
CDPlayer* currently_playing = NULL;

#if SDL_VERSION_ATLEAST(3, 0, 0)
static SDL_Mutex *player_lock;
#else
static SDL_mutex *player_lock;
#endif
#define LOCK_PLAYER		SDL_LockMutex(player_lock)
#define UNLOCK_PLAYER	SDL_UnlockMutex(player_lock)

void InitBinCue() {
	player_lock = SDL_CreateMutex();
}

void ExitBinCue() {
	SDL_DestroyMutex(player_lock);
	player_lock = NULL;			// the discs are closed after the sound (r79)
}

CDPlayer* CSToPlayer(CueSheet* cs)
{
	for (std::list<CDPlayer*>::iterator it = players.begin(); it != players.end(); ++it)
		if (cs == (*it)->cs) // look for cuesheet matching existing player
			return *it;
	return NULL; // if no player with the cuesheet found, return null player
}

static void FramesToMSF(unsigned int frames, MSF *msf)
{
	msf->m = frames/(60 * CD_FRAMES);
	frames = frames%(60 * CD_FRAMES);
	msf->s = frames/CD_FRAMES;
	msf->f = frames%CD_FRAMES;
}

static int MSFToFrames(MSF msf)
{
	return (msf.m * 60 * CD_FRAMES) + (msf.s * CD_FRAMES) + msf.f;
}


static int PositionToTrack(CueSheet *cs, unsigned int position)
{
	int i;
	MSF msf;

	FramesToMSF(position, &msf);

	// (r79: "<", not "<=": the first sector of a track belongs to it, not to
	// the one before; after a data track, the first song could not be played)
	for (i = 0; i < cs->tcnt; i++) {
		if ((position >= cs->tracks[i].start) &&
			(position < (cs->tracks[i].start + cs->tracks[i].length)))
			break;
	}
	return i;
}

static bool AddTrack(CueSheet *cs)
{
	int skip = prestart;
	Track *prev;
	Track *curr = &(cs->tracks[cs->tcnt]);

	prestart = 0;

	if (skip > 0) {
		if (skip > curr->start) {
			D(bug("AddTrack: prestart > start\n"));
			return false;
		}
	}

	curr->fileoffset = curr->start * cs->raw_sector_size;

	// now we patch up the indicated time

	curr->start += totalPregap;

	// curr->pregap is supposed to be part of this track, but it
	// must be generated as silence

	totalPregap += curr->pregap;

	if (cs->tcnt == 0) {
		if (curr->number != 1) {
			D(bug("AddTrack: number != 1\n"));
			return false;
		}
		cs->tcnt++;
		return true;
	}

	prev = &(cs->tracks[cs->tcnt - 1]);

	if (prev->start < skip)
		prev->length = skip - prev->start - curr->pregap;
	else
		prev->length = curr->start - prev->start - curr->pregap;

	// error checks

	if (curr->number <= 1) {
		D(bug("Bad track number %d\n", curr->number));
		return false;
	}
	if ((prev->number + 1 != curr->number) && (curr->number != 0xAA)) {
		D(bug("Bad track number %d\n", curr->number));
		return false;
	}
	if (curr->start < prev->start + prev->length) {
		D(bug("unexpected start %d\n", curr->start));
		return false;
	}

	cs->tcnt++;
	return true;
}

static bool ParseCueSheet(FILE *fh, CueSheet *cs, const char *cuefile)
{
	bool seen1st = false;
	char line[MAXLINE];
	char *keyword;
	
	totalPregap = 0;
	prestart = 0;
	
	// Use Audio CD settings by default, otherwise data mode will be specified
	cs->raw_sector_size = 2352;
	cs->cooked_sector_size = 2352;
	cs->header_size = 0;
	cs->big_endian_audio = false;

	while (fgets(line, MAXLINE, fh) != NULL) {
		Track *curr = &cs->tracks[cs->tcnt];

		// extract keyword

		if (NULL != (keyword = strtok(line, " \t\n\t"))) {
			if (!strcmp("FILE", keyword)) {
				char *filename;
				char *filetype;

				if (cs->binfile) {
					D(bug("More than one FILE token\n"));
					goto fail;	
				}	
				filename = strtok(NULL, "\"\t\n\r");
				filetype = strtok(NULL, " \"\t\n\r");
				if (filename == NULL || filetype == NULL)	// malformed line (0.1.58)
					goto fail;
				if (strcmp("BINARY", filetype) && strcmp("MOTOROLA", filetype)) {
					D(bug("Not binary file %s\n", filetype));
					goto fail;
				}
				else {
					if (!strcmp("MOTOROLA", filetype))
						cs->big_endian_audio = true;
					char *tmp = strdup(cuefile);
					char *b = dirname(tmp);
					size_t binfile_len = strlen(b) + strlen(filename) + 2;
					cs->binfile = (char *) malloc(binfile_len);
					snprintf(cs->binfile, binfile_len, "%s/%s", b, filename);
					free(tmp);
				}
			} else if (!strcmp("TRACK", keyword)) {
				char *field;
				int i_track;

				if (!cs->binfile)
					goto fail;
				if (seen1st) {
					// 0.1.58: at most MAXTRACK tracks (a longer sheet ran past
					// tracks[]); AddTrack moves to the next entry
					if (cs->tcnt + 1 >= MAXTRACK || !AddTrack(cs)){
						D(bug("AddTrack failed \n"));
						goto fail;
					}
					curr = &cs->tracks[cs->tcnt];
				}

				seen1st = true;

				// parse track number

				field = strtok(NULL, " \t\n\r");
				if (field == NULL || 1 != sscanf(field, "%d", &i_track)) {
					D(bug("Expected  track number\n"));
					goto fail;		
				}
				curr->number = i_track;

				// parse track type and update sector size for data discs if applicable

				field = strtok(NULL, " \t\n\r");
				if (field == NULL)
					goto fail;
				if (!strcmp("MODE1/2352", field)) { // red-book CD-ROM standard
					curr->tcf = DATA;
					cs->raw_sector_size = 2352;
					cs->cooked_sector_size = 2048;
					cs->header_size = 16; // remaining 288 bytes for error detection
				} else if (!strcmp("MODE2/2352", field)) { // yellow-book CD-ROM standard
					curr->tcf = DATA;
					cs->raw_sector_size = 2352;
					cs->cooked_sector_size = 2336; // no error bytes at end
					cs->header_size = 16;
				} else if (!strcmp("MODE1/2048", field)) { // pure data CD-ROM
					curr->tcf = DATA;
					cs->raw_sector_size = 2048;
					cs->cooked_sector_size = 2048;
					cs->header_size = 0; // no header or error bytes
				} else if (!strcmp("AUDIO", field)) {
					curr->tcf = AUDIO;
				} else {
					D(bug("Unexpected track type %s", field));
					goto fail;
				}

			} else if (!strcmp("INDEX", keyword)) {
				char *field;
				int i_index;
				MSF msf;

				// parse INDEX number

				field = strtok(NULL, " \t\n\r");
				if (field == NULL || 1 != sscanf(field, "%d", &i_index)) {
					D(bug("Expected index number"));
					goto fail;
				}

				// parse INDEX start

				field = strtok(NULL, " \t\n\r");
				if (field == NULL || 3 != sscanf(field, "%d:%d:%d", 
								 &msf.m, &msf.s, &msf.f)) {
					D(bug("Expected index start frame\n"));
					goto fail;
				}

				if (i_index == 1)
					curr->start = MSFToFrames(msf);
				else if (i_index == 0)
					prestart = MSFToFrames(msf);
			} else if (!strcmp("PREGAP", keyword)) {
				MSF msf;
				char *field = strtok(NULL, " \t\n\r");
				if (field == NULL || 3 != sscanf(field, "%d:%d:%d", 
								 &msf.m, &msf.s, &msf.f)) {
					D(bug("Expected pregap frame\n"));
					goto fail;	
				}
				curr->pregap = MSFToFrames(msf);

			} else if (!strcmp("POSTGAP", keyword)) {
				MSF msf;
				char *field = strtok(NULL, " \t\n\r");
				if (field == NULL || 3 != sscanf(field, "%d:%d:%d",
								&msf.m, &msf.s, &msf.f)) {
					D(bug("Expected postgap frame\n"));
					goto fail;
				}
				curr->postgap = MSFToFrames(msf);
				
			}
			// Everything else is ignored, before FILE too (r79): REM, CATALOG,
			// TITLE, PERFORMER, FLAGS, ISRC... Many sheets begin with them
		}
	}

	// Add the final track. 0.1.58: a sheet with no TRACK, or a bad last one,
	// failed here unnoticed and LoadCueSheet then used tracks[-1]
	if (!seen1st || !AddTrack(cs))
		goto fail;
	return true;
  fail:
	return false;
}

static bool LoadCueSheet(const char *cuefile, CueSheet *cs)
{
	FILE *fh = NULL;
	int binfh = -1;
	struct stat buf;
	Track *tlast = NULL;

	if (cs) {
		bzero(cs, sizeof(*cs));
		if (!(fh = fopen(cuefile, "r")))
			return false;

		if (!ParseCueSheet(fh, cs, cuefile)) goto fail;

		// Open bin file and find length
		#ifdef WIN32
			binfh = open(cs->binfile,O_RDONLY|O_BINARY);
		#else
			binfh = open(cs->binfile,O_RDONLY);
		#endif
		if (binfh < 0) {
			D(bug("Can't read bin file %s\n", cs->binfile));
			goto fail;
		}

		if (fstat(binfh, &buf)) {
			D(bug("fstat returned error\n"));
			goto fail;
		}

		// compute length of final track


		tlast = &cs->tracks[cs->tcnt - 1];
		if (buf.st_size/cs->raw_sector_size + totalPregap < tlast->start) {	// (r79: tested an unsigned "< 0")
			D(bug("Binary file too short \n"));
 		  	goto fail;	
   	    }
		tlast->length = buf.st_size/cs->raw_sector_size
						- tlast->start + totalPregap;

		// save bin file length and pointer

		cs->length = buf.st_size/cs->raw_sector_size;
		cs->binfh = binfh;

		fclose(fh);
		return true;

	  fail:
		if (binfh >= 0)
			close(binfh);	
		fclose(fh);
		free(cs->binfile);
		return false;

    }
	return false;
}

#ifdef USE_SDL_AUDIO
	static void OpenPlayerStream(CDPlayer * player);
	static void ClosePlayerStream(CDPlayer * player);
#endif
#ifdef HAVE_CDDA
	static int cdda_fetch(CDReader *r, loff_t offset, uint8 *buf, int len);
	static void cdda_retry(CDReader *r);
	static void cdda_close(CDReader *r);
#endif


static CDPlayer *new_player(CueSheet *cs)
{
	CDPlayer *player = (CDPlayer *) calloc(1, sizeof(CDPlayer));	// (r79: malloc left its position unset)
	if (!player)
		return NULL;
	player->cs = cs;
	player->audiofh = -1;
	player->volume_left = player->volume_right = player->volume_mono = 128;		// full: see MixAudio_bincue
#ifdef OSX_CORE_AUDIO
	player->audio_enabled = true;
#endif
	if (player->audio_enabled)
		player->audiostatus = CDROM_AUDIO_NO_STATUS;
	else
		player->audiostatus = CDROM_AUDIO_INVALID;
	return player;
}

static void add_player(CDPlayer *player)		// known to the sound output from here on
{
#ifdef USE_SDL_AUDIO
	OpenPlayerStream(player);
#endif
	LOCK_PLAYER;
	players.push_back(player);
	UNLOCK_PLAYER;
}

void *open_bincue(const char *name)
{
	// Cue sheets only (r79: every file was looked into, a drive too, which
	// made its disc turn)
	const size_t len = strlen(name);
	if (len < 5 || name[len - 4] != '.' || tolower((uint8)name[len - 3]) != 'c'
		|| tolower((uint8)name[len - 2]) != 'u' || tolower((uint8)name[len - 1]) != 'e')
		return NULL;
	CueSheet *cs = (CueSheet *) malloc(sizeof(CueSheet));
	if (!cs) {
		D(bug("malloc failed\n"));
		return NULL;
	}
	if (LoadCueSheet(name, cs)) {
		CDPlayer *player = new_player(cs);
		if (player) {
			player->audiofh = dup(cs->binfh);
			add_player(player);
			return cs;
		}
		close(cs->binfh);
		free(cs->binfile);
	}
	free(cs);
	return NULL;
}

void close_bincue(void *fh)
{
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);

	if (cs && player) {
		if (player == currently_playing) {
			CDStop_bincue(fh);
			assert(currently_playing == NULL);
		}

		// r79: under the lock, or the sound's thread may still be reading it;
		// and its two files closed
		LOCK_PLAYER;
		players.remove(player);
#ifdef USE_SDL_AUDIO
		ClosePlayerStream(player);
#endif
		UNLOCK_PLAYER;
#ifdef HAVE_CDDA
		if (player->reader)
			cdda_close(player->reader);
#endif
		if (player->audiofh >= 0)
			close(player->audiofh);
		if (cs->binfh >= 0)
			close(cs->binfh);
		free(cs->binfile);
		free(cs);
		free(player);
	}
}

/*
 * File read (cooked)
 * Data are stored in raw sectors of which only COOKED_SECTOR_SIZE
 * bytes are valid -- the remaining include header bytes at the beginning
 * of each raw sector and RAW_SECTOR_SIZE - COOKED_SECTOR_SIZE - bytes
 * at the end for error correction
 *
 * The actual number of bytes used for header, raw, cooked, error depend
 * on mode specified in the cuesheet
 *
 * We assume that a read request can land in the middle of
 * sector.  We compute the byte address of that sector (sec)
 * and the offset of the first byte we want within that sector (secoff)
 *
 * Reading is performed one raw sector at a time, extracting as many
 * valid bytes as possible from that raw sector (available)
 */

size_t read_bincue(void *fh, void *b, loff_t offset, size_t len)
{
	CueSheet *cs = (CueSheet *) fh;
	
	size_t bytes_read = 0;						// bytes read so far
	unsigned char *buf = (unsigned char *) b;	// target buffer
	unsigned char secbuf[cs->raw_sector_size];		// temporary buffer

	off_t sec = ((offset/cs->cooked_sector_size) * cs->raw_sector_size);
	off_t secoff = offset % cs->cooked_sector_size;

	// sec contains location (in bytes) of next raw sector to read
	// secoff contains offset within that sector at which to start
	// reading since we can request a read that starts in the middle
	// of a sector

	if (cs == NULL || lseek(cs->binfh, sec, SEEK_SET) < 0) {
		return -1;
	}
	while (len) {

		// bytes available in next raw sector or len (bytes)
		// we want whichever is less

		size_t available = cs->cooked_sector_size - secoff;
		available = (available > len) ? len : available;

		// read the next raw sector

		if (read(cs->binfh, secbuf, cs->raw_sector_size) != cs->raw_sector_size) {
			return bytes_read;
		}

		// copy cooked sector bytes (skip header if needed, typically 16 bytes)
		// we want out of those available

		bcopy(&secbuf[cs->header_size+secoff], &buf[bytes_read], available);

		// next sector we start at the beginning

		secoff = 0;

		// increment running count decrement request

		bytes_read += available;
		len -= available;
	}
	return bytes_read;
}

loff_t size_bincue(void *fh)
{
	if (fh) {
		return ((CueSheet *)fh)->length * ((CueSheet *)fh)->cooked_sector_size;
	}
	return 0;
}

bool readtoc_bincue(void *fh, unsigned char *toc)
{
	CueSheet *cs = (CueSheet *) fh;
	if (cs) {

		MSF msf;
		unsigned char *p = toc + 2;
		*p++ = cs->tracks[0].number;
		*p++ = cs->tracks[cs->tcnt - 1].number;
		for (int i = 0; i < cs->tcnt; i++) {

			FramesToMSF(cs->tracks[i].start, &msf);
			*p++ = 0;
			*p++ = 0x10 | cs->tracks[i].tcf;
			*p++ = cs->tracks[i].number;
			*p++ = 0;
			*p++ = 0;
			*p++ = msf.m;
			*p++ = msf.s;
			*p++ = msf.f;
		}
		const Track *last = &cs->tracks[cs->tcnt - 1];
		FramesToMSF(last->start + last->length, &msf);	// (r79: the file's length, too short with a PREGAP)
		*p++ = 0;
		*p++ = 0x14;
		*p++ = 0xAA;
		*p++ = 0;
		*p++ = 0;
		*p++ = msf.m;
		*p++ = msf.s;
		*p++ = msf.f;

		int toc_size = p - toc;
		*toc++ = toc_size >> 8;
		*toc++ = toc_size & 0xff;
		return true;
	}
	return false;
}

bool GetPosition_bincue(void *fh, uint8 *pos)
{
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {
		MSF abs, rel;
		int fpos = player->audioposition / cs->raw_sector_size + player->audiostart;
		// At the end: the last sector played, as a drive says (r79: the lead-out;
		// AppleCD Audio Player then showed track 00 and could not play any more)
		if (player->audioend > player->audiostart && fpos >= (int)player->audioend)
			fpos = player->audioend - 1;
		int trackno = PositionToTrack(cs, fpos);

		if (!(player->audio_enabled))
			return false;

		FramesToMSF(fpos, &abs);
		if (trackno < cs->tcnt) {
			// compute position relative to start of frame

			unsigned int position = fpos - cs->tracks[trackno].start;

			FramesToMSF(position, &rel);
		}
		else
			FramesToMSF(0, &rel);

		*pos++ = 0;
		*pos++ = player->audiostatus;
		*pos++ = 0;
		*pos++ = 12; // Sub-Q data length
		*pos++ = 0;
		*pos++ = 0x10 | (trackno < cs->tcnt ? cs->tracks[trackno].tcf : 0);	// (r79: left out at the
									// disc's end, and all that follows came one place too early)
		*pos++ = (trackno < cs->tcnt) ? cs->tracks[trackno].number : 0xAA;
		*pos++ = 1;  // track index
		*pos++ = 0;
		*pos++ = abs.m;
		*pos++ = abs.s;
		*pos++ = abs.f;
		*pos++ = 0;
		*pos++ = rel.m;
		*pos++ = rel.s;
		*pos++ = rel.f;
//		*pos++ = 0;
//		D(bug("CDROM position %02d:%02d:%02d track %02d\n", abs.m, abs.s, abs.f, trackno));
		return true;
	}
	else
		return false;
}

void CDPause_playing(CDPlayer* player) {
	if (currently_playing && currently_playing != player) {
		currently_playing->audiostatus = CDROM_AUDIO_PAUSED;
		currently_playing = NULL;
	}
}

bool CDPause_bincue(void *fh)
{
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {
		// Pause another player if needed
		CDPause_playing(player);

		player->scanning = false;
		// doesn't matter if it was playing, just ensure it's now paused
		player->audiostatus = CDROM_AUDIO_PAUSED;
		currently_playing = NULL;
		return true;
	}
	return false;
}

bool CDStop_bincue(void *fh)
{
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {
		// Pause another player if needed
		CDPause_playing(player);
		
#ifdef OSX_CORE_AUDIO
		player->soundoutput.stop();
#endif
		if (player->audiostatus != CDROM_AUDIO_INVALID)
			player->audiostatus = CDROM_AUDIO_NO_STATUS;

		currently_playing = NULL;
		return true;
	}
	return false;
}

bool CDResume_bincue(void *fh)
{
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {
		// Pause another player if needed
		CDPause_playing(player);
		player->scanning = false;

		// doesn't matter if it was paused, just ensure this one plays now
		player->audiostatus = CDROM_AUDIO_PLAY;
		currently_playing = player;
		return true;
	}
	return false;
}

bool static PreparePlayOrScanAudio(CDPlayer *player) {
	if (player->audio_enabled) {
#ifdef HAVE_CDDA
		if (player->reader)
			cdda_retry(player->reader);
#endif
		player->audiostatus = CDROM_AUDIO_PLAY;
#ifdef OSX_CORE_AUDIO
		D(bug("starting os x sound\n"));
		player->soundoutput.setCallback(bincue_core_audio_callback);
		// should be from current track !
		player->soundoutput.start(16, 2, 44100);
#endif
		currently_playing = player;
		return true;
	} else {
		D(bug("play but player audio not enabled\n"));
		return false;
	}
}

bool CDPlay_bincue(void *fh, uint8 start_m, uint8 start_s, uint8 start_f,
				   uint8 end_m, uint8 end_s, uint8 end_f)
{
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	bool result = false;
	if (cs && player) {
		LOCK_PLAYER;

		// Pause another player if needed
		CDPause_playing(player);
		player->scanning = false;

		int track;
		MSF msf;

		player->audiostatus = CDROM_AUDIO_NO_STATUS;

		int cur_position_frames = (player->audioposition / cs->raw_sector_size) + player->audiostart;

		player->audiostart = MSFToFrames((MSF){start_m, start_s, start_f});
		player->audioend   = MSFToFrames((MSF){end_m, end_s, end_f});
		if (player->audiostart < cs->tracks[0].start)	// before the first track: from its start
			player->audiostart = cs->tracks[0].start;
		const Track *last = &cs->tracks[cs->tcnt - 1];
		if (player->audioend > last->start + last->length)	// nothing to read there
			player->audioend = last->start + last->length;

		track = PositionToTrack(player->cs, player->audiostart);

		int cur_track = PositionToTrack(player->cs, cur_position_frames);
		MSF cur_msf;
		FramesToMSF(cur_position_frames, &cur_msf);
		D(bug("Track position check: requested play start %d m %d s %d f == track %d, current pos %d m %d s %d f == track %d\n",
			start_m, start_s, start_f, track, cur_msf.m, cur_msf.s, cur_msf.f, cur_track));

		if (track < player->cs->tcnt) {
			player->audioposition = 0;

			// here we need to compute silence

			if (player->audiostart - player->cs->tracks[track].start >
				player->cs->tracks[track].pregap)
				player->silence = 0;
			else
				player->silence = (player->cs->tracks[track].pregap -
								   player->audiostart +
								   player->cs->tracks[track].start) * cs->raw_sector_size;

			player->fileoffset = player->cs->tracks[track].fileoffset;

			D(bug("file offset %d\n", (unsigned int) player->fileoffset));

			// fix up file offset if beyond the silence bytes

			if (!player->silence) // not at the beginning
				player->fileoffset += (player->audiostart -
									   player->cs->tracks[track].start -
									   player->cs->tracks[track].pregap) * cs->raw_sector_size;

			FramesToMSF(player->cs->tracks[track].start, &msf);
			D(bug("CDPlay_bincue track %02d start %02d:%02d:%02d silence %d",
				player->cs->tracks[track].number, msf.m, msf.s, msf.f,
				player->silence/cs->raw_sector_size));
			D(bug(" Stop %02u:%02u:%02u\n", end_m, end_s, end_f));
		}
		else
			D(bug("CDPlay_bincue: play beyond last track !\n"));

		if (track >= cs->tcnt) {
			// (r79: played what follows tracks[])
		} else if (cs->tracks[track].tcf != AUDIO) {
			D(bug("CDPlay_bincue: not playing data track %d!\n", track));
		} else if (PreparePlayOrScanAudio(player)) {
			result = true;
		}
		UNLOCK_PLAYER;
	}
	return result;
}

bool CDScan_bincue(void *fh, uint8 start_m, uint8 start_s, uint8 start_f, bool reverse) {
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {
		int goto_frame = MSFToFrames((MSF){start_m, start_s, start_f});

		int scan_starting_track = PositionToTrack(cs, goto_frame);
		if (scan_starting_track >= cs->tcnt || cs->tracks[scan_starting_track].tcf != AUDIO) {
			D(bug(" scan starting from non-audio track\n"));
			return false;
		}

		/* Figure out the bounds of this audio region */
		int first_audio_track = scan_starting_track;
		int last_audio_track = scan_starting_track;

		for (int track = scan_starting_track - 1; track >= 0               && cs->tracks[track].tcf == AUDIO; track--)
			first_audio_track--;
		for (int track = scan_starting_track + 1; track < player->cs->tcnt && cs->tracks[track].tcf == AUDIO; track++)
			last_audio_track++;

		LOCK_PLAYER;				// (r79)
		player->audiostart = cs->tracks[first_audio_track].start;
		player->fileoffset = cs->tracks[first_audio_track].fileoffset;
		player->audioend = cs->tracks[last_audio_track].start + cs->tracks[last_audio_track].length;

		player->silence = 0;

		player->audioposition = (goto_frame - player->audiostart) * player->cs->raw_sector_size;
		player->reverse = reverse;
		player->scanning = true;

		const bool ok = PreparePlayOrScanAudio(player);
		UNLOCK_PLAYER;
		return ok;
	}
    return false;
}

void CDSetVol_bincue(void* fh, uint8 left, uint8 right) {
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {
		// Convert from classic Mac's 0-255 to 0-128;
		// calculate mono mix as well in place of panning
		player->volume_left = (left*128)/255;
		player->volume_right = (right*128)/255;
		player->volume_mono = (player->volume_left + player->volume_right)/2; // use avg
	}
}

void CDGetVol_bincue(void* fh, uint8* left, uint8* right) {
	CueSheet *cs = (CueSheet *) fh;
	CDPlayer *player = CSToPlayer(cs);
	
	if (cs && player) {		// Convert from 0-128 to 0-255 scale
		*left = (player->volume_left*255)/128;
		*right = (player->volume_right*255)/128;
	}
}

#ifdef HAVE_CDDA
/*
 *  An audio CD in the computer's drive (r79, issue 14). SheepShaver asked the
 *  drive itself to play, through an audio cable that no computer has had for
 *  twenty years: nothing was heard. Its sectors are read as data instead, and
 *  go the way of a .cue image's. A drive needs 1 to 3 seconds to start and a
 *  tenth of one to go elsewhere: a thread reads ahead, 2 seconds at most, and
 *  the sound's thread never waits for it. A sector that cannot be read
 *  (scratch) is silence. LBA: sectors from the start of the disc's program.
 */

static const int CDDA_SECTOR = 2352;
static const int CDDA_RING = 150;				// sectors held: 2 s, 345 KB, while a disc is played
static const int CDDA_CHUNK = 25;				// read at once (under the 64 KB Windows allows)

struct CDReader {
	cdda_read_func read;
	cdda_close_func close;
	void *drive;
	SDL_Thread *thread;
	SDL_mutex *lock;
	SDL_cond *wake;
	uint8 *ring;								// sector n is at n % CDDA_RING
	int first, count;							// held: first to first + count - 1
	int end;									// the disc ends here
	uint32 place;								// another number each time another place is asked
	bool filling;								// nothing given until a first piece is there
	bool quit, failed, reading;
	int bad;									// sectors that could not be read, for the profile
};

static int SDLCALL cdda_thread(void *arg)
{
	CDReader *r = (CDReader *)arg;
	uint8 *tmp = (uint8 *)malloc(CDDA_CHUNK * CDDA_SECTOR);
	int failures = 0;
	SDL_LockMutex(r->lock);
	while (tmp && !r->quit) {
		const int next = r->first + r->count;
		const int n = std::min(CDDA_CHUNK, r->end - next);
		if (r->first < 0 || r->failed || n <= 0 || r->count + n > CDDA_RING) {
			SDL_CondWait(r->wake, r->lock);
			continue;
		}
		const uint32 place = r->place;
		r->reading = true;
		SDL_UnlockMutex(r->lock);
		int good = n;
		if (!r->read(r->drive, next, n, tmp)) {	// sector by sector, then
			memset(tmp, 0, n * CDDA_SECTOR);
			good = 0;
			for (int i = 0; i < n && !r->quit && r->place == place && (i < 3 || good); i++)
				if (r->read(r->drive, next + i, 1, tmp + i * CDDA_SECTOR))
					good++;
				else
					memset(tmp + i * CDDA_SECTOR, 0, CDDA_SECTOR);
		}
		SDL_LockMutex(r->lock);
		r->reading = false;
		if (r->place != place)
			continue;							// another place was asked meanwhile
		r->bad += n - good;
		failures = good ? 0 : failures + 1;
		if (failures == 3) {					// the disc is out, or not read at all
			r->failed = true;
			failures = 0;
			continue;
		}
		for (int i = 0; i < n; i++)
			memcpy(r->ring + (next + i) % CDDA_RING * CDDA_SECTOR, tmp + i * CDDA_SECTOR, CDDA_SECTOR);
		r->count += n;
	}
	SDL_UnlockMutex(r->lock);
	free(tmp);
	return 0;
}

// For the sound's thread: up to len bytes from there on, those already read;
// -1: the disc cannot be read
static int cdda_fetch(CDReader *r, loff_t offset, uint8 *buf, int len)
{
	const int sector = (int)(offset / CDDA_SECTOR), in = (int)(offset % CDDA_SECTOR);
	SDL_LockMutex(r->lock);
	if (sector < r->first || sector > r->first + r->count) {
		r->first = sector;						// another place
		r->count = 0;
		r->place++;
		r->filling = true;
		r->failed = false;
	} else {
		r->count -= sector - r->first;			// what has been played makes room
		r->first = sector;
	}
	if (r->filling && (r->count >= CDDA_CHUNK || sector + r->count >= r->end))
		r->filling = false;
	int n = -1;
	if (!r->failed) {
		n = r->filling ? 0 : std::max(0, std::min(len, r->count * CDDA_SECTOR - in));
		if (n < len)
			r->filling = true;
		for (int done = 0; done < n; ) {
			const int at = (sector + (in + done) / CDDA_SECTOR) % CDDA_RING, from = (in + done) % CDDA_SECTOR;
			const int k = std::min(n - done, CDDA_SECTOR - from);
			memcpy(buf + done, r->ring + at * CDDA_SECTOR + from, k);
			done += k;
		}
	}
	SDL_CondSignal(r->wake);
	SDL_UnlockMutex(r->lock);
	return n;
}

// Play again after a disc that could not be read: it is tried again
static void cdda_retry(CDReader *r)
{
	SDL_LockMutex(r->lock);
	if (r->failed) {
		r->failed = false;
		r->first = -1;							// the silence put for what was not read is forgotten
		r->count = 0;
	}
	SDL_UnlockMutex(r->lock);
}

// The drive is being read right now: a question put to it would wait
bool cdda_reading(void *fh)
{
	CDPlayer *player = CSToPlayer((CueSheet *)fh);
	if (!player || !player->reader)
		return false;
	SDL_LockMutex(player->reader->lock);		// (held for the time of a copy, never while reading)
	const bool now = player->reader->reading;
	SDL_UnlockMutex(player->reader->lock);
	return now;
}

static void cdda_close(CDReader *r)
{
	if (r->thread) {
		SDL_LockMutex(r->lock);
		r->quit = true;
		SDL_CondSignal(r->wake);
		SDL_UnlockMutex(r->lock);
		SDL_WaitThread(r->thread, NULL);
	}
	r->close(r->drive, r->bad);
	if (r->wake) SDL_DestroyCond(r->wake);
	if (r->lock) SDL_DestroyMutex(r->lock);
	free(r->ring);
	free(r);
}

// The disc's table of contents (as SysCDReadTOC gives it) and how to read its
// sectors -> a player, as open_bincue(); NULL: no audio track, or no sound
// output. drive is closed with the player, or here when there is none
void *open_cdda(const uint8 *toc, cdda_read_func read, cdda_close_func close_drive, void *drive)
{
	CueSheet *cs = (CueSheet *)calloc(1, sizeof(CueSheet));
	CDReader *r = (CDReader *)calloc(1, sizeof(CDReader));
	CDPlayer *player = cs && r ? new_player(cs) : NULL;
	bool audio = false;
	if (player) {
		cs->binfh = -1;
		cs->raw_sector_size = cs->cooked_sector_size = CDDA_SECTOR;
		const uint8 *p = toc + 4;
		for (int i = 0; i < 100 && !cs->length; i++, p += 8) {
			const unsigned int start = MSFToFrames((MSF){p[5], p[6], p[7]});
			if (cs->tcnt)
				cs->tracks[cs->tcnt - 1].length = start - cs->tracks[cs->tcnt - 1].start;
			if (p[2] == 0xaa)					// lead-out
				cs->length = start;
			else if (start < 150 || (cs->tcnt && start < cs->tracks[cs->tcnt - 1].start) || cs->tcnt >= 99)
				break;							// not a table of contents
			else {
				Track *t = &cs->tracks[cs->tcnt++];
				t->number = p[2];
				t->start = start;
				t->fileoffset = (loff_t)(start - 150) * CDDA_SECTOR;	// the program starts at 00:02:00
				t->tcf = p[1] & DATA;
				audio |= t->tcf == AUDIO;
			}
		}
		if (cs->tcnt && cs->length < cs->tracks[cs->tcnt - 1].start)
			cs->length = 0;
	}
	if (r) {
		r->read = read;
		r->close = close_drive;
		r->drive = drive;
	}
	if (audio && cs->length && have_current_output_settings) {
		r->first = -1;							// nothing is read before Play
		r->filling = true;
		r->lock = SDL_CreateMutex();
		r->wake = SDL_CreateCond();
		r->ring = (uint8 *)malloc(CDDA_RING * CDDA_SECTOR);
		r->end = cs->length - 150;
		if (r->lock && r->wake && r->ring)
			r->thread = SDL_CreateThread(cdda_thread, "CD audio", r);
		if (r->thread) {
			player->reader = r;
			add_player(player);
			return cs;
		}
	}
	if (r)
		cdda_close(r);
	else
		close_drive(drive, 0);
	free(player);
	free(cs);
	return NULL;
}
#else
void *open_cdda(const uint8 *, cdda_read_func, cdda_close_func close_drive, void *drive)
{
	close_drive(drive, 0);
	return NULL;
}

bool cdda_reading(void *) { return false; }
#endif


static uint8 *fill_buffer(int stream_len, CDPlayer* player)
{
	static uint8 *buf = 0;
	static int bufsize = 0;
	int offset = 0;

	if (bufsize < stream_len) {
		free(buf);
		buf = (uint8 *) malloc(stream_len);
		if (buf) {
			bufsize = stream_len;
		}
		else {
			D(bug("malloc failed \n"));
			return NULL;
		}
	}

	memset(buf, silence_byte, stream_len);
		
	if (player->audiostatus == CDROM_AUDIO_PLAY) {
		int remaining_silence = player->silence - player->audioposition;

		int current_read_bytes_limit = -1;
		int full_read_bytes_limit = -1;
		int jump_bytes_after = 0;

		if (player->scanning) {
			/* In a scan we alternate playing frames and jumping frames */

			/* These values are from the "ATA Packet Interface for CD-ROMs"
			   SCAN command's "Request to the implementer" */
			int play_frames = 6;
			int jump_frames = player->reverse? -150 : 190;

			/* For testing, use some big values so you can tell what's going on: */
			/*
			int play_frames = 75*2;
			int jump_frames = player->reverse? -75*5 : 75*5;
			*/

			/* Let's call one block of frames to play and one gap in the direction we're seeking a cycle */
			int cycle_size_frames = std::abs(play_frames + jump_frames);

			full_read_bytes_limit = play_frames * player->cs->raw_sector_size;
			jump_bytes_after = jump_frames * player->cs->raw_sector_size;

			/* Let's make the cycles aligned to audiostart for convenience.
			   Handle where we are in the cycle */
			int cycle_size_bytes = cycle_size_frames * player->cs->raw_sector_size;
			int cycle_bytes_offset = player->audioposition % cycle_size_bytes;
			if (cycle_bytes_offset < full_read_bytes_limit) {
				// in a play block
				current_read_bytes_limit = full_read_bytes_limit - cycle_bytes_offset;
			} else {
				// currently in a gap, move to the start of the next play block
				int delta = - cycle_bytes_offset + full_read_bytes_limit + jump_bytes_after;
				if ((int)player->audioposition + delta < 0) {
					player->audiostatus = CDROM_AUDIO_COMPLETED;
					return buf;
				}
				player->audioposition += delta;
				current_read_bytes_limit = full_read_bytes_limit;
			}
		}

		int available;
		do {
			if (player->audiostart + player->audioposition/player->cs->raw_sector_size >= player->audioend) {
				player->audiostatus = CDROM_AUDIO_COMPLETED;
				return buf;
			}

			if (remaining_silence >= stream_len) {
				player->audioposition += stream_len;
				return buf;
			}

			if (remaining_silence > 0) {
				offset += remaining_silence;
				player->audioposition += remaining_silence;
			}

			available = ((player->audioend - player->audiostart) *
						player->cs->raw_sector_size) - player->audioposition;
			if (available > (stream_len - offset))
				available = stream_len - offset;

			bool hit_read_limit = false;
			if (current_read_bytes_limit != -1) {
				if (available >= current_read_bytes_limit) {
					available = current_read_bytes_limit;
					hit_read_limit = true;
				}
			}
			current_read_bytes_limit = full_read_bytes_limit;

			if (available < 0) {
				player->audioposition += available; // correct end !;
				available = 0;
			}

			ssize_t ret = 0;
#ifdef HAVE_CDDA
			if (player->reader) {
				ret = cdda_fetch(player->reader, player->fileoffset + player->audioposition - player->silence, &buf[offset], available);
				if (ret < 0) {
					player->audiostatus = CDROM_AUDIO_ERROR;
					return buf;
				}
				if (ret < available) {	// not read yet (the disc starts, or another place
					player->audioposition += ret;	// was asked): silence, and nothing is skipped
					return buf;
				}
			} else
#endif
			if (lseek(player->audiofh,
					  player->fileoffset + player->audioposition - player->silence,
						  SEEK_SET) < 0)
				return NULL;
			else
				ret = read(player->audiofh, &buf[offset], available);
			if (ret >= 0) {
				player->audioposition += ret;
				offset += ret;
				available -= ret;
			}

			if ((int)player->audioposition + jump_bytes_after < 0) {
				player->audiostatus = CDROM_AUDIO_COMPLETED;
				return buf;
			}
			if (hit_read_limit)
				player->audioposition += jump_bytes_after;
		} while (player->scanning && offset < stream_len);

		while (offset < stream_len) {
			buf[offset++] = silence_byte;
			if (available-- > 0){
				player->audioposition++;
			}
		}
	}
	return buf;
}


#ifdef USE_SDL_AUDIO

bool HaveAudioToMix_bincue() {
	return currently_playing != NULL;
}

// main_vol: Mac OS's own volume (0-128), which acts on the CD's sound too, as in
// a real Mac (r79: only its value when the program started did; and Mute did not)
void MixAudio_bincue(uint8 *stream, int dest_stream_len, int main_vol)
{
	if (!dest_stream_len) return;

	LOCK_PLAYER;
	CDPlayer *player = currently_playing;		// (r79: read under the lock; it may be closed meanwhile)
	if (player && player->stream) {
		OutputSettings & o = current_output_settings;

		/** How many bytes do we need in terms of source data (CD audio)? */
		int source_channels_sample = 44100 * 2 * 2;
#if SDL_VERSION_ATLEAST(3, 0, 0)
		int dest_format_bytes = SDL_AUDIO_BYTESIZE((SDL_AudioFormat) o.format);
#else
		int dest_format_bytes = o.format == AUDIO_U8 ? 1 : 2;
#endif
		int dest_channels_sample = o.freq * o.channels * dest_format_bytes;
		int src_stream_len = (int)((uint64) dest_stream_len * source_channels_sample / dest_channels_sample);

		if (player->audiostatus == CDROM_AUDIO_PLAY) {
			//D(bug("MixAudio cd playing, player=0x%p\n", player));
			uint8 *buf = fill_buffer(src_stream_len, player);
#if SDL_VERSION_ATLEAST(3, 0, 0)
			if (buf)
				SDL_PutAudioStreamData(player->stream, buf, src_stream_len);
			int avail = SDL_GetAudioStreamAvailable(player->stream);
			if (avail >= dest_stream_len) {
				//D(bug("have bytes avail %d stream len %d\n", avail, dest_stream_len));
				uint8 converted[dest_stream_len];
				SDL_GetAudioStreamData(player->stream, converted, dest_stream_len);
				float volume = (float)player->volume_mono/128 * main_vol/128;
				// Apply 60% volume while scanning (ff/reverse)
				if (player->scanning) volume *= 0.6;
				SDL_MixAudio(stream, converted, (SDL_AudioFormat) o.format, dest_stream_len, volume);
			}
#else
			if (buf)
				SDL_AudioStreamPut(player->stream, buf, src_stream_len);
			int avail = SDL_AudioStreamAvailable(player->stream);
			if (avail >= dest_stream_len) {
				//D(bug("have bytes avail %d stream len %d\n", avail, dest_stream_len));
				uint8 converted[dest_stream_len];
				SDL_AudioStreamGet(player->stream, converted, dest_stream_len);
				int volume = player->volume_mono * main_vol / 128;
				// Apply 60% volume while scanning (ff/reverse)
				if (player->scanning) volume = volume * 3 / 5;
				SDL_MixAudio(stream, converted, dest_stream_len, volume);
			}
#endif
		}
	}
	UNLOCK_PLAYER;
}

static void OpenPlayerStream(CDPlayer * player) {
	if (!have_current_output_settings) {
		player->stream = NULL;
		return;
	}
	OutputSettings & o = current_output_settings;

	// audio stream handles converting cd audio to destination output
	D(bug("Opening player stream\n"))
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_AudioSpec src = { player->cs->big_endian_audio? SDL_AUDIO_S16BE : SDL_AUDIO_S16LE, 2, 44100 };
	SDL_AudioSpec dst = { (SDL_AudioFormat)o.format, o.channels, o.freq };
	player->stream = SDL_CreateAudioStream(&src, &dst);
#else
	player->stream = SDL_NewAudioStream(player->cs->big_endian_audio? AUDIO_S16MSB : AUDIO_S16LSB, 2, 44100,
										o.format, o.channels, o.freq);
#endif
	if (player->stream == NULL) {
		D(bug("Failed to open CD player audio stream using SDL!\n"));
	}
	else {
		player->audio_enabled = true;
	}
}

static void ClosePlayerStream(CDPlayer * player)
{
#if !SDL_VERSION_ATLEAST(3, 0, 0)
#define SDL_DestroyAudioStream	SDL_FreeAudioStream
#endif
	if (player->stream) // if audiostream has been opened, free it as well
		SDL_DestroyAudioStream(player->stream);
	player->stream = NULL;
}

void OpenAudio_bincue(int freq, int format, int channels, uint8 silence)
{
	LOCK_PLAYER;					// (r79)
	// save output audio params
	current_output_settings = (OutputSettings){freq, format, channels};
	have_current_output_settings = true;
#if SDL_VERSION_ATLEAST(3, 0, 0)
	D(bug("OpenAudio_bincue freq %d format %s channels %d\n",
		current_output_settings.freq, SDL_GetAudioFormatName((SDL_AudioFormat)current_output_settings.format),
		current_output_settings.channels));
#else
	D(bug("OpenAudio_bincue freq %d format %d channels %d\n",
		current_output_settings.freq, current_output_settings.format,
		current_output_settings.channels));
#endif
	// setup silence at init
	silence_byte = silence;

	// init players for these settings
	for (std::list<CDPlayer*>::iterator it = players.begin(); it != players.end(); ++it)
	{
		CDPlayer *player = *it;
		OpenPlayerStream(player);
	}
	UNLOCK_PLAYER;
}

void CloseAudio_bincue() {
	LOCK_PLAYER;					// (r79: the sound's thread may be in one of these streams)
	have_current_output_settings = false;
	for (std::list<CDPlayer*>::iterator it = players.begin(); it != players.end(); ++it)
	{
		CDPlayer *player = *it;
		ClosePlayerStream(player);
	}
	UNLOCK_PLAYER;
}
#endif

#ifdef OSX_CORE_AUDIO
static int bincue_core_audio_callback(void)
{
	for (std::list<CDPlayer*>::iterator it = players.begin(); it != players.end(); ++it)
	{
		CDPlayer *player = *it;
		
		int frames = player->soundoutput.bufferSizeFrames();
		uint8 *buf = fill_buffer(frames*4);

		//  D(bug("Audio request %d\n", stream_len));

		player->soundoutput.sendAudioBuffer((void *) buf, (buf ? frames : 0));

		return 1;
	}
}
#endif
