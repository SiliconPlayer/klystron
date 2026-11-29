#include "ksnd.h"
#include "snd/music.h"
#include "snd/cyd.h"
#include "macros.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>


struct KSong_t 
{
	MusSong song;
	CydWavetableEntry wavetable_entries[CYD_WAVE_MAX_ENTRIES];
};


struct KPlayer_t 
{
	CydEngine cyd;
	MusEngine mus;
	bool cyd_registered;
};


enum
{
	KSND_CHANNEL_PATTERN_ROW = 0,
	KSND_CHANNEL_PATTERN_SEQUENCE_POSITION = 1,
	KSND_CHANNEL_PATTERN_NOTE = 2,
	KSND_CHANNEL_PATTERN_NOTE_OFFSET = 3,
	KSND_CHANNEL_PATTERN_VOLUME = 4,
	KSND_CHANNEL_PATTERN_EFFECT = 5,
	KSND_CHANNEL_PATTERN_INSTRUMENT = 6,
	KSND_CHANNEL_PATTERN_VOLUME_COMMAND = 7,
	KSND_CHANNEL_PATTERN_STRIDE = 8,
};


static int ksnd_first_effect_command(const MusStep *step)
{
	if (step == NULL)
	{
		return -1;
	}

	for (int i = 0; i < MUS_MAX_COMMANDS; ++i)
	{
		const int command = step->command[i];
		if (command == MUS_FX_END || command == MUS_FX_NOP || command == 0)
		{
			continue;
		}
		return command;
	}

	return -1;
}


static int ksnd_active_instrument_index(const KPlayer *player, int channel)
{
	if (player == NULL || player->mus.song == NULL || channel < 0 || channel >= MUS_MAX_CHANNELS)
	{
		return MUS_NOTE_NO_INSTRUMENT;
	}

	if (player->mus.song->instrument == NULL || player->mus.song->num_instruments <= 0)
	{
		return MUS_NOTE_NO_INSTRUMENT;
	}

	const MusInstrument *instrument = player->mus.channel[channel].instrument;
	if (instrument == NULL)
	{
		return MUS_NOTE_NO_INSTRUMENT;
	}

	for (int i = 0; i < player->mus.song->num_instruments; ++i)
	{
		if (&player->mus.song->instrument[i] == instrument)
		{
			return i;
		}
	}

	return MUS_NOTE_NO_INSTRUMENT;
}


KLYSAPI KSong* KSND_LoadSong(KPlayer* player, const char *path)
{
	KSong *song = calloc(sizeof(*song), 1);
	
	int i = 0;
	
	for (i = 0; i < CYD_WAVE_MAX_ENTRIES; ++i)
	{
		cyd_wave_entry_init(&song->wavetable_entries[i], NULL, 0, 0, 0, 0, 0);
	}
	
	if (mus_load_song(path, &song->song, song->wavetable_entries))
	{
		if(song->song.use_old_filter)
		{
			player->cyd.flags |= CYD_USE_OLD_FILTER;
			debug("Using old filter!");
		}
		
		else
		{
			player->cyd.flags &= ~CYD_USE_OLD_FILTER;
			debug("Using new filter!");
		}
		
		return song;
	}
	
	else
	{
		free(song);
		return NULL;
	}
}

#ifndef USESDL_RWOPS
static int RWread(struct RWops *context, void *ptr, int size, int maxnum)
{
	const int len = my_min(size * maxnum, context->mem.length - context->mem.ptr);
	memcpy(ptr, (char*)context->mem.base + context->mem.ptr, len);
	
	context->mem.ptr += len;
	
	return len;
}


static int RWclose(struct RWops *context)
{
	free(context);
	return 1;
}
#endif


KLYSAPI KSong* KSND_LoadSongFromMemory(KPlayer* player, void *data, int data_size)
{
#ifndef USESDL_RWOPS
	RWops *ops = calloc(sizeof(*ops), 1);
	ops->read = RWread;
	ops->close = RWclose;
	ops->mem.base = data;
	ops->mem.length = data_size;
#else
	RWops *ops = SDL_RWFromMem(data, data_size);
#endif
	
	KSong *song = calloc(sizeof(*song), 1);
	
	int i = 0;
	for (i = 0; i < CYD_WAVE_MAX_ENTRIES; ++i)
	{
		cyd_wave_entry_init(&song->wavetable_entries[i], NULL, 0, 0, 0, 0, 0);
	}
	
	if (mus_load_song_RW(ops, &song->song, song->wavetable_entries))
	{
		return song;
	}
	
	else
	{
		free(song);
#ifndef USESDL_RWOPS
		RWclose(ops);
#else
		SDL_RWclose(ops);
#endif
		return NULL;
	}
}


KLYSAPI void KSND_FreeSong(KSong *song)
{
	int i = 0;
	for (i = 0; i < CYD_WAVE_MAX_ENTRIES; ++i)
	{
		cyd_wave_entry_init(&song->wavetable_entries[i], NULL, 0, 0, 0, 0, 0);
	}

	mus_free_song(&song->song);
	free(song);
}


KLYSAPI int KSND_GetSongLength(const KSong *song)
{
	return song->song.song_length;
}


KLYSAPI KPlayer* KSND_CreatePlayer(int sample_rate)
{
	KPlayer *player = KSND_CreatePlayerUnregistered(sample_rate);
	
	player->cyd_registered = true;

#ifdef NOSDL_MIXER
	cyd_register(&player->cyd, 4096);
#else
	cyd_register(&player->cyd);
#endif
	
	return player;
}

KLYSAPI KPlayer* KSND_CreatePlayerUnregistered(int sample_rate)
{
	KPlayer *player = calloc(1, sizeof(*player));
	
	player->cyd_registered = false;
	
	cyd_init(&player->cyd, sample_rate, 1);
	mus_init_engine(&player->mus, &player->cyd);
	
	// Each song has its own wavetable array so let's free this
	free(player->cyd.wavetable_entries); 
	player->cyd.wavetable_entries = NULL;
	
	return player;
}


KLYSAPI void KSND_SetPlayerQuality(KPlayer *player, int oversample)
{
	cyd_set_oversampling(&player->cyd, oversample);
}


KLYSAPI void KSND_FreePlayer(KPlayer *player)
{
	KSND_Stop(player);
	
	if (player->cyd_registered) 
		cyd_unregister(&player->cyd);
		
	cyd_deinit(&player->cyd);
	free(player);
}


KLYSAPI void KSND_PlaySong(KPlayer *player, KSong *song, int start_position)
{
	player->cyd.wavetable_entries = song->wavetable_entries;
	cyd_set_callback(&player->cyd, mus_advance_tick, &player->mus, song->song.song_rate);
	mus_set_fx(&player->mus, &song->song);
	
	if (song->song.num_channels > player->cyd.n_channels)
		cyd_reserve_channels(&player->cyd, song->song.num_channels);
	
	mus_set_song(&player->mus, &song->song, start_position);
	cyd_clear_scope_buffer(&player->cyd);
}


KLYSAPI int KSND_FillBuffer(KPlayer *player, short int *buffer, int buffer_length)
{
#ifdef NOSDL_MIXER
	cyd_output_buffer_stereo(&player->cyd, (void*)buffer, buffer_length);
#else
	cyd_output_buffer_stereo(0, buffer, buffer_length, &player->cyd);
#endif

	return player->cyd.samples_output;
}


KLYSAPI void KSND_Stop(KPlayer *player)
{
	mus_set_song(&player->mus, NULL, 0);
	cyd_set_callback(&player->cyd, NULL, NULL, 1);
	player->cyd.wavetable_entries = NULL;
	cyd_clear_scope_buffer(&player->cyd);
}


KLYSAPI void KSND_Pause(KPlayer *player, int state)
{
	cyd_pause(&player->cyd, state);
}


KLYSAPI int KSND_GetPlayPosition(KPlayer *player)
{
	int song_position = 0;
	
	mus_poll_status(&player->mus, &song_position, NULL, NULL, NULL, NULL, NULL, NULL);
	
	return song_position;
}


KLYSAPI void KSND_SetVolume(KPlayer *player, int volume)
{
	cyd_lock(&player->cyd, 1);
	player->mus.volume = volume;
	cyd_lock(&player->cyd, 0);
}

KLYSAPI void KSND_SetChannelMute(KPlayer *player, int channel, int muted)
{
	if (player == NULL || player->mus.song == NULL)
		return;

	const int n_channels = player->mus.song->num_channels;
	if (channel < 0 || channel >= n_channels)
		return;

	mus_set_channel_volume(&player->mus, channel, muted ? 0 : MAX_VOLUME);
}


KLYSAPI void KSND_GetVUMeters(KPlayer *player, int *dest, int n_channels)
{
	int temp[MUS_MAX_CHANNELS];
	mus_poll_status(&player->mus, NULL, NULL, NULL, NULL, temp, NULL, NULL);
	memcpy(dest, temp, sizeof(dest[0]) * n_channels);
}

KLYSAPI int KSND_GetChannelScopeSamples(KPlayer *player, float *scope, int samples_per_channel, int n_channels)
{
	if (player == NULL || scope == NULL || samples_per_channel <= 0)
		return 0;
	if (player->cyd.scope_buffer == NULL || player->cyd.scope_buffer_samples <= 0)
		return 0;

	const int available_channels = player->mus.song != NULL ? player->mus.song->num_channels : player->cyd.n_channels;
	const int channels = my_min(my_min(available_channels, player->cyd.n_channels), n_channels);
	if (channels <= 0)
		return 0;

	const int copied_samples = my_min(samples_per_channel, player->cyd.scope_buffer_samples);
	const int pad_offset = samples_per_channel - copied_samples;
	memset(scope, 0, sizeof(*scope) * (size_t) samples_per_channel * (size_t) channels);

	cyd_lock(&player->cyd, 1);
	const int start =
			(player->cyd.scope_write_position - copied_samples + player->cyd.scope_buffer_samples) %
			player->cyd.scope_buffer_samples;
	for (int channel = 0; channel < channels; ++channel)
	{
		const float *channel_scope = player->cyd.scope_buffer + (size_t) channel * (size_t) player->cyd.scope_buffer_samples;
		float *dest = scope + (size_t) channel * (size_t) samples_per_channel;
		for (int i = 0; i < copied_samples; ++i)
		{
			const int source_index = (start + i) % player->cyd.scope_buffer_samples;
			dest[pad_offset + i] = channel_scope[source_index];
		}
	}
	cyd_lock(&player->cyd, 0);

	return channels;
}

KLYSAPI int KSND_GetChannelPatternState(KPlayer *player, int *state, int stride, int n_channels)
{
	if (player == NULL || state == NULL || stride < KSND_CHANNEL_PATTERN_STRIDE || n_channels <= 0)
	{
		return 0;
	}

	const int channels = my_min(my_min(player->cyd.n_channels, MUS_MAX_CHANNELS), n_channels);
	if (channels <= 0)
	{
		return 0;
	}

	cyd_lock(&player->cyd, 1);

	for (int i = 0; i < channels; ++i)
	{
		int *dest = state + i * stride;
		MusTrackStatus *track = &player->mus.song_track[i];
		const int active_instrument = ksnd_active_instrument_index(player, i);

		dest[KSND_CHANNEL_PATTERN_ROW] = -1;
		dest[KSND_CHANNEL_PATTERN_SEQUENCE_POSITION] = track->sequence_position;
		dest[KSND_CHANNEL_PATTERN_NOTE] = MUS_NOTE_NONE;
		dest[KSND_CHANNEL_PATTERN_NOTE_OFFSET] = track->note_offset;
		dest[KSND_CHANNEL_PATTERN_VOLUME] = my_min(track->volume, MAX_VOLUME);
		dest[KSND_CHANNEL_PATTERN_EFFECT] = -1;
		dest[KSND_CHANNEL_PATTERN_INSTRUMENT] = active_instrument;
		dest[KSND_CHANNEL_PATTERN_VOLUME_COMMAND] = -1;

		if (track->pattern != NULL &&
			track->pattern->step != NULL &&
			track->pattern_step < track->pattern->num_steps)
		{
			const MusStep *step = &track->pattern->step[track->pattern_step];
			dest[KSND_CHANNEL_PATTERN_ROW] = track->pattern_step;
			dest[KSND_CHANNEL_PATTERN_NOTE] = step->note;
			if (step->volume <= MAX_VOLUME) {
				dest[KSND_CHANNEL_PATTERN_VOLUME_COMMAND] = (int)step->volume;
			}
			dest[KSND_CHANNEL_PATTERN_EFFECT] = ksnd_first_effect_command(step);
			if (step->instrument != MUS_NOTE_NO_INSTRUMENT)
			{
				dest[KSND_CHANNEL_PATTERN_INSTRUMENT] = step->instrument;
			}
		}
	}

	cyd_lock(&player->cyd, 0);
	return channels;
}


KLYSAPI const KSongInfo * KSND_GetSongInfo(KSong *song, KSongInfo *data)
{
	static KSongInfo buffer;

	if (data == NULL)
		data = &buffer;

	data->song_title = song->song.title;
	data->n_instruments = song->song.num_instruments;
	data->n_channels = song->song.num_channels;
	data->song_message = song->song.song_message;
	
	for (int i = 0; i < data->n_instruments; ++i)
		data->instrument_name[i] = song->song.instrument[i].name;
		
	return data;
}


KLYSAPI void KSND_SetLooping(KPlayer *player, int looping)
{
	if (looping)
		player->mus.flags |= MUS_NO_REPEAT;
	else
		player->mus.flags &= ~MUS_NO_REPEAT;
}


KLYSAPI int KSND_GetPlayTime(KSong *song, int position)
{
	return mus_get_playtime_at(&song->song, position);
}
