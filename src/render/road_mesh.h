#ifndef TRUCKSIM_ROAD_MESH_H
#define TRUCKSIM_ROAD_MESH_H

#include <ultra64.h>
#include "../world/road.h"
#include "../world/biome.h"
#include "../sim/truck.h"

void road_mesh_init(void);
void road_mesh_draw(
    Gfx **gp,
    int frame_idx,
    const RoadWindow *rw,
    const TruckState *truck,
    const AtmosphereState *atmos,
    const float cam_pos[3]
);

#endif /* TRUCKSIM_ROAD_MESH_H */
