#ifndef TRUCKSIM_ROAD_MESH_H
#define TRUCKSIM_ROAD_MESH_H

#include "../world/road.h"
#include "../world/biome.h"
#include "../sim/truck.h"

void road_mesh_init(void);
void road_mesh_draw(
    int frame_idx,
    const RoadWindow *rw,
    const TruckState *truck,
    const AtmosphereState *atmos
);

#endif // TRUCKSIM_ROAD_MESH_H
