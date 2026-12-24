#ifndef TRUCKSIM_RENDERER_H
#define TRUCKSIM_RENDERER_H

#include <ultra64.h>
#include "../game.h"

#define SCREEN_W    320
#define SCREEN_H    240
#define FB_COUNT    2
#define WORLD_SCALE 16.0f /* 1 meter = 16 int16 units */
#define CAM_NEAR_M  4.0f
#define CAM_FAR_M   300.0f

void renderer_init(void);
void renderer_draw_frame(const GameState *g);

#endif /* TRUCKSIM_RENDERER_H */
