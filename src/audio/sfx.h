#ifndef TRUCKSIM_SFX_H
#define TRUCKSIM_SFX_H

#include <stdbool.h>

void sfx_init(void);
void sfx_update_engine(bool active, float speed_ratio, float load);
void sfx_update_refuel(bool active);
void sfx_set_music_enabled(bool enabled);
void sfx_set_music_driving(bool driving);
void sfx_play_horn(void);
void sfx_play_click(void);
void sfx_play_job_done(void);
void sfx_play_bump(void);
void sfx_poll_audio(void);

#endif /* TRUCKSIM_SFX_H */
