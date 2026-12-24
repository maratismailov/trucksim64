#ifndef TRUCKSIM_HUD_H
#define TRUCKSIM_HUD_H

#include <ultra64.h>
#include "../game.h"

void hud_init(void);
void hud_draw(Gfx **gp, const GameState *g);

#endif /* TRUCKSIM_HUD_H */
