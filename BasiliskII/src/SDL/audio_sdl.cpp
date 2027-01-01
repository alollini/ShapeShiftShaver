/*
 *  audio_sdl.cpp - Audio support, SDL implementation
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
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
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "sysdeps.h"

#include <math.h>			// mix_tick

#include "my_sdl.h"
#if !SDL_VERSION_ATLEAST(3, 0, 0)

#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "user_strings.h"
#include "audio.h"
#include "audio_defs.h"

#define DEBUG 0
#include "debug.h"

#if defined(BINCUE)
#include "bincue.h"
#endif


#define MAC_MAX_VOLUME 0x0100

// The currently selected audio parameters (indices in audio_sample_rates[] etc. vectors)
static int audio_sample_rate_index = 0;
static int audio_sample_size_index = 0;
static int audio_channel_count_index = 0;

// Global variables
static SDL_sem *audio_irq_done_sem = NULL;			// Signal from interrupt to streaming thread: data block read
static volatile bool audio_quitting = false;		// AudioExit: the stream thread asks Mac OS no more (0.1.51)
static uint8 silence_byte;							// Byte value to use to fill sound buffers with silence
static bool stream_u8 = false;						// stream format: 8-bit unsigned, else 16-bit big-endian
static uint8 *audio_mix_buf = NULL;
static int main_volume = MAC_MAX_VOLUME;
static int speaker_volume = MAC_MAX_VOLUME;
static bool main_mute = false;
static bool speaker_mute = false;

// The sound output volume kept from one start to the next, as a real Mac's
// PRAM keeps it (0.1.67, issue 10: the Sound control panel's output volume
// was back at its maximum at every start). Mac OS reads it from the output
// device and does not set it at start, so it is ours to keep: 9 bytes of the
// PRAM file where Mac OS never reads nor writes (VOL_AT; its XPRAM is
// 0x1300-0x13ff), saved with it, gone with a PRAM reset.
#ifdef SHEEPSHAVER
#include "xpram.h"
enum { VOL_AT = 0x1200 };
static void volume_keep(void)
{
	uint8 *v = XPRAM + VOL_AT;
	memcpy(v, "SSv1", 4);
	v[4] = main_volume >> 8; v[5] = main_volume;
	v[6] = speaker_volume >> 8; v[7] = speaker_volume;
	v[8] = (main_mute ? 1 : 0) | (speaker_mute ? 2 : 0);
}
static void volume_kept(void)			// at start: back as they were, if ever kept
{
	const uint8 *v = XPRAM + VOL_AT;
	if (memcmp(v, "SSv1", 4))
		return;
	const int m = (v[4] << 8) | v[5], sp = (v[6] << 8) | v[7];
	if (m > MAC_MAX_VOLUME || sp > MAC_MAX_VOLUME)
		return;							// not ours: leave the defaults
	main_volume = m; speaker_volume = sp;
	main_mute = (v[8] & 1) != 0; speaker_mute = (v[8] & 2) != 0;
}
#else
static inline void volume_keep(void) { }
static inline void volume_kept(void) { }
#endif

// Prototypes
static void stream_func(void *arg, uint8 *stream, int stream_len);
static int get_audio_volume();


/*
 *  Initialization
 */

// Set AudioStatus to reflect current audio stream format
static void set_audio_status_format(void)
{
	AudioStatus.sample_rate = audio_sample_rates[audio_sample_rate_index];
	AudioStatus.sample_size = audio_sample_sizes[audio_sample_size_index];
	AudioStatus.channels = audio_channel_counts[audio_channel_count_index];
}

// Init SDL audio system
static bool open_sdl_audio(void)
{
	// SDL supports a variety of twisted little audio formats, all different
	if (audio_sample_sizes.empty()) {
		audio_sample_rates.push_back(11025 << 16);
		audio_sample_rates.push_back(22050 << 16);
		audio_sample_rates.push_back(44100 << 16);
		audio_sample_sizes.push_back(8);
		audio_sample_sizes.push_back(16);
		audio_channel_counts.push_back(1);
		audio_channel_counts.push_back(2);

		// Default to highest supported values
		audio_sample_rate_index = audio_sample_rates.size() - 1;
		audio_sample_size_index = audio_sample_sizes.size() - 1;
		audio_channel_count_index = audio_channel_counts.size() - 1;
	}

	SDL_AudioSpec audio_spec;
	memset(&audio_spec, 0, sizeof(audio_spec));
	audio_spec.freq = audio_sample_rates[audio_sample_rate_index] >> 16;
	audio_spec.format = (audio_sample_sizes[audio_sample_size_index] == 8) ? AUDIO_U8 : AUDIO_S16MSB;
	audio_spec.channels = audio_channel_counts[audio_channel_count_index];
	audio_spec.samples = 4096 >> PrefsFindInt32("sound_buffer");
	audio_spec.callback = stream_func;
	audio_spec.userdata = NULL;

	// Open the audio device, forcing the desired format
	if (SDL_OpenAudio(&audio_spec, NULL) < 0) {
		fprintf(stderr, "WARNING: Cannot open audio: %s\n", SDL_GetError());
		snprintf(audio_host_status, 96, "FAILED (%s)", SDL_GetError());
		return false;
	}
	
#if SDL_VERSION_ATLEAST(2,0,0)
	// HACK: workaround a bug in SDL pre-2.0.6 (reported via https://bugzilla.libsdl.org/show_bug.cgi?id=3710 )
	// whereby SDL does not update audio_spec.size
	if (audio_spec.size == 0) {
		audio_spec.size = (SDL_AUDIO_BITSIZE(audio_spec.format) / 8) * audio_spec.channels * audio_spec.samples;
	}
#endif

#if defined(BINCUE)
	OpenAudio_bincue(audio_spec.freq, audio_spec.format, audio_spec.channels, audio_spec.silence);
#endif

#if SDL_VERSION_ATLEAST(2,0,0)
	const char * driver_name = SDL_GetCurrentAudioDriver();
#else
	char driver_name[32];
	SDL_AudioDriverName(driver_name, sizeof(driver_name) - 1);
#endif
	printf("Using SDL/%s audio output\n", driver_name ? driver_name : "");
	snprintf(audio_host_status, 96, "%s %d Hz %d-bit %s", driver_name ? driver_name : "SDL",
			 audio_spec.freq, (int)SDL_AUDIO_BITSIZE(audio_spec.format), audio_spec.channels == 2 ? "stereo" : "mono");
	silence_byte = audio_spec.silence;
	stream_u8 = audio_sample_sizes[audio_sample_size_index] == 8;	// the format asked for above (forced)
	SDL_PauseAudio(0);

	// Sound buffer size = 4096 frames
	audio_frames_per_block = audio_spec.samples;
	audio_mix_buf = (uint8*)malloc(audio_spec.size);
	return true;
}

static bool open_audio(void)
{
	// Try to open SDL audio
	if (!open_sdl_audio()) {
		WarningAlert(GetString(STR_NO_AUDIO_WARN));
		return false;
	}

	// Device opened, set AudioStatus
	set_audio_status_format();

	// Everything went fine
	audio_open = true;
	return true;
}

void AudioInit(void)
{
	// Init audio status and feature flags
	AudioStatus.sample_rate = 44100 << 16;
	AudioStatus.sample_size = 16;
	AudioStatus.channels = 2;
	AudioStatus.mixer = 0;
	AudioStatus.num_sources = 0;
	audio_component_flags = cmpWantsRegisterMessage | kStereoOut | k16BitOut;
	volume_kept();

	// Sound disabled in prefs? Then do nothing
	if (PrefsFindBool("nosound")) {
		strcpy(audio_host_status, "off (setting nosound)");
		return;
	}

	// Init semaphore
	audio_irq_done_sem = SDL_CreateSemaphore(0);
#ifdef BINCUE
	InitBinCue();
#endif
	// Open and initialize audio device
	open_audio();
}


/*
 *  Deinitialization
 */

static void close_audio(void)
{
	// Close audio device
#if defined(BINCUE)
	CloseAudio_bincue();
#endif
	SDL_CloseAudio();
	free(audio_mix_buf);
	audio_mix_buf = NULL;
	audio_open = false;
}

void AudioExit(void)
{
	// The stream thread waits for Mac OS no more, and one waiting now goes on
	audio_quitting = true;
	if (audio_irq_done_sem)
		SDL_SemPost(audio_irq_done_sem);

	// Close audio device
	close_audio();
#ifdef BINCUE
	ExitBinCue();
#endif
	// Delete semaphore
	if (audio_irq_done_sem)
		SDL_DestroySemaphore(audio_irq_done_sem);
}


/*
 *  First source added, start audio stream
 */

void audio_enter_stream()
{
}


/*
 *  Last source removed, stop audio stream
 */

void audio_exit_stream()
{
}


/*
 *  Volume, applied here in the stream's own format (0.1.51)
 *
 *  SDL_MixAudio mixes in "the format of the opened device". sdl2-compat (SDL3
 *  under SDL2's names: MSYS2's "SDL2" since 2025, our Windows build until
 *  0.1.50) takes the HARDWARE format there (float on Windows) for our 16-bit
 *  big-endian data: every sound was harsh noise (GitHub issue #3). Same
 *  arithmetic as SDL2's mixer into silence: sample * vol / 128.
 */

static void copy_with_volume(uint8 *dst, const uint8 *src, int len, int vol)
{
	if (vol >= SDL_MIX_MAXVOLUME) {
		memcpy(dst, src, len);
		return;
	}
	if (vol <= 0)
		return;		// dst already holds silence
	if (stream_u8) {
		for (int i = 0; i < len; i++)
			dst[i] = (uint8)(((int)src[i] - 128) * vol / SDL_MIX_MAXVOLUME + 128);
	} else {
		for (int i = 0; i + 1 < len; i += 2) {
			int s = (int16)((src[i] << 8) | src[i + 1]) * vol / SDL_MIX_MAXVOLUME;
			dst[i] = (uint8)(s >> 8);
			dst[i + 1] = (uint8)s;
		}
	}
}


/*
 *  Streaming function
 */

// The sound to play lies in the Mac's memory, where Mac OS says. After a
// program's crash it may say anything, and a fault on this thread ends the
// whole emulator on macOS: nothing outside the RAM is read (r77)
static inline bool in_mac_ram(uint32 a, uint32 n)
{
#ifdef SHEEPSHAVER
	a -= RAMBase;
#endif
	return a < RAMSize && n <= RAMSize - a;
}

// The tick of the sound keys (r95): 50 ms of a soft note at the volume just set,
// mixed over what Mac OS plays; nothing of Mac OS in it
static volatile int tick_left = 0;		// its frames still to play
enum { TICK_FRAMES = 2205 };

void audio_tick(void)
{
	tick_left = main_mute ? 0 : TICK_FRAMES;
}

static void mix_tick(uint8 *stream, int len)
{
	const int ch = AudioStatus.channels, n = len / (ch * (stream_u8 ? 1 : 2));
	const int vol = get_audio_volume();
	int left = tick_left;
	for (int i = 0; i < n && left > 0; i++, left--) {
		const float in = (TICK_FRAMES - left) / (float)TICK_FRAMES, hz = 6.2832f * 880 / (AudioStatus.sample_rate >> 16);
		const int v = (int)(sinf((TICK_FRAMES - left) * hz) * (1 - in) * (1 - in) * 14000) * vol / SDL_MIX_MAXVOLUME;
		for (int c = 0; c < ch; c++) {
			if (stream_u8) {
				uint8 &b = stream[i * ch + c];
				b = (uint8)SDL_max(0, SDL_min(255, b + (v >> 8)));
			} else {
				uint8 *b = stream + 2 * (i * ch + c);
				const int s = SDL_max(-32768, SDL_min(32767, (int16)(b[0] << 8 | b[1]) + v));
				b[0] = (uint8)(s >> 8); b[1] = (uint8)s;
			}
		}
	}
	tick_left = left;
}

static void stream_func(void *arg, uint8 *stream, int stream_len)
{
	if (AudioStatus.num_sources && !audio_quitting) {
		// Trigger audio interrupt to get new buffer (answers that came after
		// a wait gave up are dropped first: each wait is for its own block)
		D(bug("stream: triggering irq\n"));
		while (SDL_SemTryWait(audio_irq_done_sem) == 0)
			;
		SetInterruptFlag(INTFLAG_AUDIO);
		TriggerInterrupt();
		D(bug("stream: waiting for ack\n"));
		// Not for ever (0.1.51): Mac OS paused (a message box, the settings
		// window) or quitting never answers. Quitting while a sound played
		// hung: SDL_CloseAudio waits for this thread, which waited for an
		// emulator that had stopped. Silence for this block instead.
		if (SDL_SemWaitTimeout(audio_irq_done_sem, 500) != 0)
			goto silence;
		D(bug("stream: ack received\n"));

		// Get size of audio data
		uint32 apple_stream_info = ReadMacInt32(audio_data + adatStreamInfo);
		if (in_mac_ram(apple_stream_info, scd_reserved + 4) && apple_stream_info && !main_mute && !speaker_mute) {
			const uint64 all = (uint64)ReadMacInt32(apple_stream_info + scd_sampleCount) * (AudioStatus.sample_size >> 3) * AudioStatus.channels;
			const int work_size = all < (uint64)stream_len ? (int)all : stream_len;
			D(bug("stream: work_size %d\n", work_size));
			if (work_size == 0)
				goto silence;

			// Send data to audio device
			bool dbl = AudioStatus.channels == 2 &&
				ReadMacInt16(apple_stream_info + scd_numChannels) == 1 &&
				ReadMacInt16(apple_stream_info + scd_sampleSize) == 8;
			const uint32 from = ReadMacInt32(apple_stream_info + scd_buffer);
			if (!in_mac_ram(from, dbl ? work_size / 2 : work_size))
				goto silence;
			uint8 *src = Mac2HostAddr(from);
			if (dbl) {
				for (int i = 0; i < work_size; i += 2)
					audio_mix_buf[i] = audio_mix_buf[i + 1] = src[i >> 1];
				src = audio_mix_buf;
			}
			memset((uint8 *)stream, silence_byte, stream_len);
			copy_with_volume(stream, src, work_size, get_audio_volume());

			D(bug("stream: data written\n"));

		} else
			goto silence;

	} else {

		// Audio not active, play silence
		silence: memset(stream, silence_byte, stream_len);
	}
	
#if defined(BINCUE)
	MixAudio_bincue(stream, stream_len, main_mute || speaker_mute ? 0 : get_audio_volume());
#endif
	if (tick_left > 0)
		mix_tick(stream, stream_len);
	
}


/*
 *  MacOS audio interrupt, read next data block
 */

void AudioInterrupt(void)
{
	D(bug("AudioInterrupt\n"));

	// Get data from apple mixer
	if (AudioStatus.mixer) {
		M68kRegisters r;
		r.a[0] = audio_data + adatStreamInfo;
		r.a[1] = AudioStatus.mixer;
		Execute68k(audio_data + adatGetSourceData, &r);
		D(bug(" GetSourceData() returns %08lx\n", r.d[0]));
	} else
		WriteMacInt32(audio_data + adatStreamInfo, 0);

	// Signal stream function
	SDL_SemPost(audio_irq_done_sem);
	D(bug("AudioInterrupt done\n"));
}


/*
 *  Set sampling parameters
 *  "index" is an index into the audio_sample_rates[] etc. vectors
 *  It is guaranteed that AudioStatus.num_sources == 0
 */

bool audio_set_sample_rate(int index)
{
	close_audio();
	audio_sample_rate_index = index;
	return open_audio();
}

bool audio_set_sample_size(int index)
{
	close_audio();
	audio_sample_size_index = index;
	return open_audio();
}

bool audio_set_channels(int index)
{
	close_audio();
	audio_channel_count_index = index;
	return open_audio();
}


/*
 *  Get/set volume controls (volume values received/returned have the left channel
 *  volume in the upper 16 bits and the right channel volume in the lower 16 bits;
 *  both volumes are 8.8 fixed point values with 0x0100 meaning "maximum volume"))
 */

bool audio_get_main_mute(void)
{
	return main_mute;
}

uint32 audio_get_main_volume(void)
{
	uint32 chan = main_volume;
	return (chan << 16) + chan;
}

bool audio_get_speaker_mute(void)
{
	return speaker_mute;
}

uint32 audio_get_speaker_volume(void)
{
	uint32 chan = speaker_volume;
	return (chan << 16) + chan;
}

void audio_set_main_mute(bool mute)
{
	main_mute = mute;
	volume_keep();
}

void audio_set_main_volume(uint32 vol)
{
	// We only have one-channel volume right now.
	main_volume = ((vol >> 16) + (vol & 0xffff)) / 2;
	if (main_volume > MAC_MAX_VOLUME)
		main_volume = MAC_MAX_VOLUME;
	volume_keep();
}

void audio_set_speaker_mute(bool mute)
{
	speaker_mute = mute;
	volume_keep();
}

void audio_set_speaker_volume(uint32 vol)
{
	// We only have one-channel volume right now.
	speaker_volume = ((vol >> 16) + (vol & 0xffff)) / 2;
	if (speaker_volume > MAC_MAX_VOLUME)
		speaker_volume = MAC_MAX_VOLUME;
	volume_keep();
}

// Mac OS's volume slider (0.1.53): its value squared, so that each step
// sounds like about the same change (sound chips step in decibels; half the
// slider = -12 dB). It was the plain value (half = -6 dB): from half to
// full the sound hardly changed (GitHub issue 3)
static int get_audio_volume() {
	const uint64 v = (uint64)main_volume * speaker_volume;		// 0..0x10000
	return (int)((v * v * SDL_MIX_MAXVOLUME + ((uint64)1 << 31)) >> 32);
}

#if SDL_VERSION_ATLEAST(2,0,0)
#include "startup_sound.h"

static int play_startup(void *arg) {
	SDL_AudioSpec wav_spec;
	Uint8 *wav_buffer;
	Uint32 wav_length;
	const std::string wav = startup_sound_path();
	if (!wav.empty() && SDL_LoadWAV(wav.c_str(), &wav_spec, &wav_buffer, &wav_length)) {
		SDL_AudioSpec obtained;
		SDL_AudioDeviceID deviceId = SDL_OpenAudioDevice(NULL, 0, &wav_spec, &obtained, 0);
		if (deviceId) {
			// 0.25 s of silence first: a sound device that is just waking up
			// (USB DAC, display speakers) may drop its first moments, which
			// cut the attack of the chime once on the M4 (4 Dec)
			const Uint32 lead = (wav_spec.freq / 4) * wav_spec.channels * (SDL_AUDIO_BITSIZE(wav_spec.format) / 8);
			if (Uint8 *quiet = (Uint8 *)malloc(lead)) {
				memset(quiet, obtained.silence, lead);
				SDL_QueueAudio(deviceId, quiet, lead);
				free(quiet);
			}
			SDL_QueueAudio(deviceId, wav_buffer, wav_length);
			SDL_PauseAudioDevice(deviceId, 0);
			while (SDL_GetQueuedAudioSize(deviceId)) SDL_Delay(10);
			SDL_Delay(500);
			SDL_CloseAudioDevice(deviceId);
		}
		else printf("play_startup: Audio driver failed to initialize\n");
		SDL_FreeWAV(wav_buffer);
	}
	return 0;
}

void PlayStartupSound() {
	SDL_CreateThread(play_startup, "", NULL);
}
#else
void PlayStartupSound() {
    // Not implemented
}
#endif
#endif	// SDL_VERSION_ATLEAST

