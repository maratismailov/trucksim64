#include "renderer.h"
#include "road_mesh.h"
#include "scene.h"
#include "../platform.h"
#include "../audio/sfx.h"
#include "../ui/ui_gfx.h"
#include "../ui/hud.h"
#include "../ui/menu.h"
#include <math.h>
#include <string.h>

#define DL_MAX_CMDS  8192
#define FIFO_U64_LEN 0x2000 /* 64 KB */

/* 64-byte aligned framebuffers and Z-buffer in RDRAM (.bss) */
static u16 g_cfb[FB_COUNT][SCREEN_W * SCREEN_H] __attribute__((aligned(64)));
static u16 g_zbuf[SCREEN_W * SCREEN_H]          __attribute__((aligned(64)));

/* Double-buffered F3DEX2 display lists & camera matrices */
static Gfx g_dl_buf[FB_COUNT][DL_MAX_CMDS] __attribute__((aligned(16)));
static Mtx g_proj_mtx[FB_COUNT]            __attribute__((aligned(16)));
static Mtx g_view_mtx[FB_COUNT]            __attribute__((aligned(16)));
static Mtx g_ident_mtx                     __attribute__((aligned(16)));

/* RDP FIFO, RSP DRAM matrix stack & RSP yield buffers */
static u64 g_rdp_fifo[FIFO_U64_LEN]                __attribute__((aligned(16)));
static u64 g_dram_stack[SP_DRAM_STACK_SIZE64]      __attribute__((aligned(16)));
static u64 g_rsp_yield[OS_YIELD_DATA_SIZE / 8]     __attribute__((aligned(16)));

static OSTask g_gfx_task;
static int    g_frame_idx   = 0;
static bool   g_first_frame = true;

static const Vp g_viewport __attribute__((aligned(8))) = {{
    { SCREEN_W * 2, SCREEN_H * 2, G_MAXZ / 2, 0 },
    { SCREEN_W * 2, SCREEN_H * 2, G_MAXZ / 2, 0 },
}};

void renderer_init(void) {
    memset(g_cfb, 0, sizeof(g_cfb));
    memset(g_zbuf, 0, sizeof(g_zbuf));
    osWritebackDCacheAll();
    guMtxIdent(&g_ident_mtx);

    /* Bind an initialized black framebuffer and unblank VI BEFORE the first F3DEX2 task
     * so GLideN64 sees valid VI_ORIGIN / VI_V_START registers from frame 0. */
    osViSwapBuffer(g_cfb[0]);
    osViBlack(FALSE);

    g_frame_idx   = 1 % FB_COUNT;
    g_first_frame = false;

    road_mesh_init();
    scene_init();
    hud_init();
}

static void compute_camera(const GameState *g, float cam_pos[3], float cam_target[3]) {
    const TruckState *t = &g->truck;

    if (g->screen == SCREEN_GARAGE) {
        /* Gentle orbital showcase shifted slightly right so left menu stays clear */
        float a = g->garage_cam_angle;
        float radius = 15.5f;
        cam_pos[0] = t->world_pos[0] + sinf(a) * radius;
        cam_pos[1] = t->world_pos[1] + 6.8f;
        cam_pos[2] = t->world_pos[2] + cosf(a) * radius - 3.5f;

        cam_target[0] = t->world_pos[0] + 2.8f;
        cam_target[1] = t->world_pos[1] + 1.8f;
        cam_target[2] = t->world_pos[2] - 2.5f;
        return;
    }

    float fwd[3], right[3];
    float road_yaw = t->world_yaw, road_pitch = t->world_pitch;
    road_eval_local(&g->road, t->seg_idx, t->seg_t, 0.0f, NULL, fwd, right, &road_yaw, &road_pitch);

    float cam_yaw = road_yaw + t->cab_yaw_rel * 0.25f;
    float sy = sinf(cam_yaw);
    float cy = cosf(cam_yaw);

    float back_dist = (g->camera_mode == CAM_TOP_DOWN) ? 13.5f : 15.5f;
    float height    = (g->camera_mode == CAM_TOP_DOWN) ? 24.0f : 11.8f;
    float look_fwd  = (g->camera_mode == CAM_TOP_DOWN) ?  8.5f : 17.0f;

    cam_pos[0] = t->world_pos[0] - sy * back_dist;
    cam_pos[1] = t->world_pos[1] + height;
    cam_pos[2] = t->world_pos[2] - cy * back_dist;

    cam_target[0] = t->world_pos[0] + sy * look_fwd;
    cam_target[1] = t->world_pos[1] + 2.0f + sinf(road_pitch) * look_fwd * 0.6f;
    cam_target[2] = t->world_pos[2] + cy * look_fwd;
}

void renderer_draw_frame(const GameState *g) {
    int f = g_frame_idx;
    g_frame_idx = (g_frame_idx + 1) % FB_COUNT;

    float cam_m[3], tgt_m[3];
    compute_camera(g, cam_m, tgt_m);

    float fov_deg = (g->camera_mode == CAM_TOP_DOWN && g->screen != SCREEN_GARAGE) ? 56.0f : 62.0f;
    u16 persp_norm = 0xFFFF;
    guPerspective(
        &g_proj_mtx[f], &persp_norm,
        fov_deg, (float)SCREEN_W / (float)SCREEN_H,
        CAM_NEAR_M * WORLD_SCALE, CAM_FAR_M * WORLD_SCALE, 1.0f
    );
    guLookAt(
        &g_view_mtx[f],
        cam_m[0] * WORLD_SCALE, cam_m[1] * WORLD_SCALE, cam_m[2] * WORLD_SCALE,
        tgt_m[0] * WORLD_SCALE, tgt_m[1] * WORLD_SCALE, tgt_m[2] * WORLD_SCALE,
        0.0f, 1.0f, 0.0f
    );

    Gfx *glistp = g_dl_buf[f];
    u16 *cfb    = g_cfb[f];

    /* 0. Standard F3DEX2 RSP/RDP frame initialization */
    gSPSegment(glistp++, 0, 0x00000000);
    gSPViewport(glistp++, phys_addr(&g_viewport));
    gSPClearGeometryMode(glistp++, 0xFFFFFFFF);
    gSPTexture(glistp++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);

    gDPPipeSync(glistp++);
    gDPSetScissor(glistp++, G_SC_NON_INTERLACE, 0, 0, SCREEN_W, SCREEN_H);
    gDPSetCycleType(glistp++, G_CYC_FILL);
    gDPSetColorDither(glistp++, G_CD_DISABLE);
    gDPSetAlphaDither(glistp++, G_AD_DISABLE);
    gDPSetTextureLOD(glistp++, G_TL_TILE);
    gDPSetTextureLUT(glistp++, G_TT_NONE);
    gDPSetTextureDetail(glistp++, G_TD_CLAMP);
    gDPSetTexturePersp(glistp++, G_TP_PERSP);
    gDPSetTextureFilter(glistp++, G_TF_BILERP);
    gDPSetTextureConvert(glistp++, G_TC_FILT);
    gDPSetCombineKey(glistp++, G_CK_NONE);
    gDPSetAlphaCompare(glistp++, G_AC_NONE);
    gDPSetDepthSource(glistp++, G_ZS_PIXEL);

    /* Clear Z-buffer */
    gDPSetDepthImage(glistp++, phys_addr(g_zbuf));
    gDPSetColorImage(glistp++, G_IM_FMT_RGBA, G_IM_SIZ_16b, SCREEN_W, phys_addr(g_zbuf));
    gDPSetFillColor(glistp++, (GPACK_ZDZ(G_MAXFBZ, 0) << 16) | GPACK_ZDZ(G_MAXFBZ, 0));
    gDPFillRectangle(glistp++, 0, 0, SCREEN_W - 1, SCREEN_H - 1);
    gDPPipeSync(glistp++);

    /* Clear Color Framebuffer to current time-of-day sky color */
    const ColorRGB *sky = &g->atmos.sky_color;
    u16 sky16 = GPACK_RGBA5551(sky->r, sky->g, sky->b, 1);
    gDPSetColorImage(glistp++, G_IM_FMT_RGBA, G_IM_SIZ_16b, SCREEN_W, phys_addr(cfb));
    gDPSetFillColor(glistp++, ((u32)sky16 << 16) | (u32)sky16);
    gDPFillRectangle(glistp++, 0, 0, SCREEN_W - 1, SCREEN_H - 1);
    gDPPipeSync(glistp++);

    /* Load Projection * View into PROJECTION stack so MODELVIEW stays pure world-space */
    gSPPerspNormalize(glistp++, persp_norm);
    gSPMatrix(glistp++, phys_addr(&g_proj_mtx[f]), G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_NOPUSH);
    gSPMatrix(glistp++, phys_addr(&g_view_mtx[f]), G_MTX_PROJECTION | G_MTX_MUL  | G_MTX_NOPUSH);
    gSPMatrix(glistp++, phys_addr(&g_ident_mtx),   G_MTX_MODELVIEW  | G_MTX_LOAD | G_MTX_NOPUSH);

    /* 1. Procedural highway + shoulders + night headlight projection */
    road_mesh_draw(&glistp, f, &g->road, &g->truck, &g->atmos, cam_m);

    /* 2. 3D scene models (tractor, trailer, northern pines, rocks, gas stations, traffic) */
    scene_draw(&glistp, f, g, cam_m);

    /* 3. Crisp 2D overlays (F3DEX2 fill rects + 8x8 IA4 bitmap font) */
    ui_begin(&glistp);
    switch (g->screen) {
        case SCREEN_TITLE:
            menu_draw_title(&glistp, g);
            break;
        case SCREEN_GARAGE:
            menu_draw_garage(&glistp, g);
            break;
        case SCREEN_DRIVING:
            hud_draw(&glistp, g);
            break;
        case SCREEN_PAUSE:
            hud_draw(&glistp, g);
            menu_draw_pause(&glistp, g);
            break;
        case SCREEN_SUMMARY:
            menu_draw_summary(&glistp, g);
            break;
    }

    gDPFullSync(glistp++);
    gSPEndDisplayList(glistp++);

    /* Flush CPU D-cache so RSP/RDP see all updated display lists, matrices, and vertices */
    osWritebackDCacheAll();

    /* Submit standard F3DEX2 FIFO task (100% compatible with Rice, Glide64, GLideN64, Ares) */
    g_gfx_task.t.type             = M_GFXTASK;
    g_gfx_task.t.flags            = 0;
    g_gfx_task.t.ucode_boot       = (u64 *)rspbootTextStart;
    g_gfx_task.t.ucode_boot_size  = (u32)((u8 *)rspbootTextEnd - (u8 *)rspbootTextStart);
    g_gfx_task.t.ucode            = (u64 *)gspF3DEX2_fifoTextStart;
    g_gfx_task.t.ucode_size       = SP_UCODE_SIZE;
    g_gfx_task.t.ucode_data       = (u64 *)gspF3DEX2_fifoDataStart;
    g_gfx_task.t.ucode_data_size  = SP_UCODE_DATA_SIZE;
    g_gfx_task.t.dram_stack       = g_dram_stack;
    g_gfx_task.t.dram_stack_size  = SP_DRAM_STACK_SIZE8;
    g_gfx_task.t.output_buff     = g_rdp_fifo;
    g_gfx_task.t.output_buff_size = g_rdp_fifo + FIFO_U64_LEN;
    g_gfx_task.t.data_ptr        = (u64 *)g_dl_buf[f];
    g_gfx_task.t.data_size       = (u32)((u8 *)glistp - (u8 *)g_dl_buf[f]);
    g_gfx_task.t.yield_data_ptr  = g_rsp_yield;
    g_gfx_task.t.yield_data_size = OS_YIELD_DATA_SIZE;

    OSMesgQueue *dp_mq = platform_get_dp_mq();
    OSMesgQueue *vi_mq = platform_get_vi_mq();

    /* Drain any stale DP/VI messages */
    while (osRecvMesg(dp_mq, NULL, OS_MESG_NOBLOCK) == 0) {}

    osSpTaskStart(&g_gfx_task);
    osRecvMesg(dp_mq, NULL, OS_MESG_BLOCK);

    /* Present completed framebuffer */
    osViSwapBuffer(cfb);
    if (g_first_frame) {
        osViBlack(FALSE);
        g_first_frame = false;
    }

    /* Lock to smooth 30 FPS (2 VI retraces per frame on NTSC), keeping audio topped up */
    while (osRecvMesg(vi_mq, NULL, OS_MESG_NOBLOCK) == 0) {}
    osRecvMesg(vi_mq, NULL, OS_MESG_BLOCK);
    sfx_poll_audio();
    osRecvMesg(vi_mq, NULL, OS_MESG_BLOCK);
}
