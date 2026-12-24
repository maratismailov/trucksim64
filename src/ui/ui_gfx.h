#ifndef TRUCKSIM_UI_GFX_H
#define TRUCKSIM_UI_GFX_H

#include <ultra64.h>
#include <stdint.h>

void ui_begin(Gfx **gp);
void ui_fill_rect(Gfx **gp, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b);
void ui_text_printf(Gfx **gp, int x, int y_baseline, const char *fmt, ...);

#endif /* TRUCKSIM_UI_GFX_H */
