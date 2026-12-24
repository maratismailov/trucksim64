#include "ui_gfx.h"
#include "../platform.h"
#include "../render/renderer.h"
#include "gen_assets.h"
#include <stdarg.h>
#include <stdio.h>

typedef enum {
    UI_MODE_NONE = 0,
    UI_MODE_FILL,
    UI_MODE_TEXT,
} UiMode;

static UiMode g_ui_mode = UI_MODE_NONE;

void ui_begin(Gfx **gp) {
    Gfx *glistp = *gp;
    g_ui_mode = UI_MODE_NONE;

    gDPPipeSync(glistp++);
    gSPClearGeometryMode(glistp++, G_ZBUFFER | G_FOG | G_LIGHTING | G_CULL_BOTH);
    gDPSetScissor(glistp++, G_SC_NON_INTERLACE, 0, 0, SCREEN_W, SCREEN_H);
    gDPSetTexturePersp(glistp++, G_TP_NONE);
    gDPSetTextureFilter(glistp++, G_TF_POINT);
    gDPSetTextureLUT(glistp++, G_TT_NONE);

    *gp = glistp;
}

void ui_fill_rect(Gfx **gp, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    if (w <= 0 || h <= 0) return;

    int x0 = x;
    int y0 = y;
    int x1 = x + w - 1;
    int y1 = y + h - 1;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= SCREEN_W) x1 = SCREEN_W - 1;
    if (y1 >= SCREEN_H) y1 = SCREEN_H - 1;
    if (x1 < x0 || y1 < y0) return;

    Gfx *glistp = *gp;

    if (g_ui_mode != UI_MODE_FILL) {
        gDPPipeSync(glistp++);
        gDPSetCycleType(glistp++, G_CYC_FILL);
        gDPSetRenderMode(glistp++, G_RM_NOOP, G_RM_NOOP2);
        g_ui_mode = UI_MODE_FILL;
    } else {
        gDPPipeSync(glistp++);
    }

    u16 c16 = GPACK_RGBA5551(r, g, b, 1);
    gDPSetFillColor(glistp++, ((u32)c16 << 16) | (u32)c16);
    gDPFillRectangle(glistp++, x0, y0, x1, y1);

    *gp = glistp;
}

void ui_text_printf(Gfx **gp, int x, int y_baseline, const char *fmt, ...) {
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    Gfx *glistp = *gp;

    if (g_ui_mode != UI_MODE_TEXT) {
        gDPPipeSync(glistp++);
        gDPSetCycleType(glistp++, G_CYC_1CYCLE);
        gDPSetRenderMode(glistp++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
        gDPSetCombineMode(glistp++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(glistp++, 0, 0, 240, 246, 252, 255);
        gDPSetTexturePersp(glistp++, G_TP_NONE);
        gDPSetTextureFilter(glistp++, G_TF_POINT);
        gDPSetTextureLUT(glistp++, G_TT_NONE);
        gDPLoadTextureBlock_4b(
            glistp++, phys_addr(tex_font_ia4),
            G_IM_FMT_IA, 128, 48, 0,
            G_TX_CLAMP, G_TX_CLAMP,
            G_TX_NOMASK, G_TX_NOMASK,
            G_TX_NOLOD, G_TX_NOLOD
        );
        g_ui_mode = UI_MODE_TEXT;
    }

    /* Convert baseline Y (matching libdragon rdpq_text_printf) to top-left glyph Y */
    int cy = y_baseline - 7;
    if (cy < 0 || cy + 8 > SCREEN_H) {
        *gp = glistp;
        return;
    }

    int cx = x;
    for (const char *p = buf; *p != '\0'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == ' ') {
            cx += 7;
            continue;
        }
        if (ch < 0x20u || ch > 0x7Fu) {
            ch = '?';
        }
        if (cx >= 0 && cx + 8 <= SCREEN_W) {
            int idx = (int)(ch - 0x20u);
            int s   = (idx & 15) * 8;
            int t   = (idx >> 4) * 8;
            gSPTextureRectangle(
                glistp++,
                cx << 2, cy << 2,
                (cx + 8) << 2, (cy + 8) << 2,
                G_TX_RENDERTILE,
                s << 5, t << 5,
                1 << 10, 1 << 10
            );
        }
        cx += 7;
    }

    *gp = glistp;
}
