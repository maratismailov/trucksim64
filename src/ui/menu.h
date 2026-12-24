#ifndef TRUCKSIM_MENU_H
#define TRUCKSIM_MENU_H

#include <ultra64.h>
#include "../game.h"

void menu_draw_title(Gfx **gp, const GameState *g);
void menu_draw_garage(Gfx **gp, const GameState *g);
void menu_draw_pause(Gfx **gp, const GameState *g);
void menu_draw_summary(Gfx **gp, const GameState *g);

#endif /* TRUCKSIM_MENU_H */
