#ifndef TRUCKSIM_SCENE_H
#define TRUCKSIM_SCENE_H

#include "../game.h"

void scene_init(void);
void scene_draw(int frame_idx, const GameState *g, const float cam_pos[3]);

#endif // TRUCKSIM_SCENE_H
