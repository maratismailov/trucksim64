#include "renderer.h"
#include "road_mesh.h"
#include "scene.h"
#include "../ui/hud.h"
#include "../ui/menu.h"
#include <math.h>

static T3DViewport g_viewport;
static int         g_frame_idx = 0;

void renderer_init(void) {
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, FB_COUNT, GAMMA_NONE, FILTERS_RESAMPLE);
    display_set_fps_limit(30.0f);

    rdpq_init();
    t3d_init((T3DInitParams){});
    g_viewport = t3d_viewport_create_buffered(FB_COUNT);

    road_mesh_init();
    scene_init();
    hud_init();
}

static void compute_camera(const GameState *g, float cam_pos[3], float cam_target[3]) {
    const TruckState *t = &g->truck;

    if (g->screen == SCREEN_GARAGE) {
        // Gentle orbital showcase shifted slightly right so left menu stays clear
        float a = g->garage_cam_angle;
        float radius = 15.5f;
        cam_pos[0] = t->world_pos[0] + sinf(a) * radius;
        cam_pos[1] = t->world_pos[1] + 6.8f;
        cam_pos[2] = t->world_pos[2] + cosf(a) * radius - 3.5f;

        cam_target[0] = t->world_pos[0] + 2.8f; // Push truck visually to right half of screen
        cam_target[1] = t->world_pos[1] + 1.8f;
        cam_target[2] = t->world_pos[2] - 2.5f;
        return;
    }

    // Driving / Title / Pause / Summary camera follows road heading smoothly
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
    g_frame_idx = (g_frame_idx + 1) % FB_COUNT;

    float cam_m[3], tgt_m[3];
    compute_camera(g, cam_m, tgt_m);

    fm_vec3_t cam_pos    = {{ cam_m[0] * WORLD_SCALE, cam_m[1] * WORLD_SCALE, cam_m[2] * WORLD_SCALE }};
    fm_vec3_t cam_target = {{ tgt_m[0] * WORLD_SCALE, tgt_m[1] * WORLD_SCALE, tgt_m[2] * WORLD_SCALE }};
    fm_vec3_t up         = {{ 0.0f, 1.0f, 0.0f }};

    float fov_deg = (g->camera_mode == CAM_TOP_DOWN && g->screen != SCREEN_GARAGE) ? 56.0f : 62.0f;
    t3d_viewport_set_projection(&g_viewport, T3D_DEG_TO_RAD(fov_deg), 1.5f * WORLD_SCALE, 340.0f * WORLD_SCALE);
    t3d_viewport_look_at(&g_viewport, &cam_pos, &cam_target, &up);

    rdpq_attach(display_get(), display_get_zbuf());
    t3d_frame_start();
    t3d_viewport_attach(&g_viewport);

    // Clear sky & Z-buffer to current time-of-day sky color
    const ColorRGB *sky = &g->atmos.sky_color;
    t3d_screen_clear_color(RGBA32(sky->r, sky->g, sky->b, 255));
    t3d_screen_clear_depth();

    // 1. Procedural highway + shoulders + night headlight projection
    road_mesh_draw(g_frame_idx, &g->road, &g->truck, &g->atmos);

    // 2. 3D scene models (tractor, trailer, northern pines, rocks, gas stations, traffic)
    scene_draw(g_frame_idx, g, cam_m);

    // 3. Crisp 2D overlays (explicitly disable fog/depth so UI is always sharp)
    rdpq_sync_pipe();
    t3d_fog_set_enabled(false);
    rdpq_set_mode_standard();
    rdpq_mode_fog(0);
    rdpq_mode_zbuf(false, false);
    switch (g->screen) {
        case SCREEN_TITLE:
            menu_draw_title(g);
            break;
        case SCREEN_GARAGE:
            menu_draw_garage(g);
            break;
        case SCREEN_DRIVING:
            hud_draw(g);
            break;
        case SCREEN_PAUSE:
            hud_draw(g);
            menu_draw_pause(g);
            break;
        case SCREEN_SUMMARY:
            menu_draw_summary(g);
            break;
    }

    rdpq_detach_show();
}
