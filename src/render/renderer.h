#ifndef TRUCKSIM_RENDERER_H
#define TRUCKSIM_RENDERER_H

#include <libdragon.h>
#include <t3d/t3d.h>
#include "../game.h"

#define FB_COUNT     3
#define WORLD_SCALE 16.0f // 1 meter = 16 tiny3d int16 units (matches --base-scale=16)

void renderer_init(void);
void renderer_draw_frame(const GameState *g);

#endif // TRUCKSIM_RENDERER_H
