#pragma once

int audio_player_start(const char * path);
/* Request a non-blocking fade to silence on the playback thread. */
void audio_player_fade_out(unsigned duration_ms);
/* Wait for a requested fade and ALSA drain, or stop immediately without a fade. */
int audio_player_stop(void);
int audio_player_is_running(void);
int audio_player_start_list(const char * list_paths);
