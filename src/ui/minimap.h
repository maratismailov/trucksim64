#ifndef TRUCKSIM_MINIMAP_H
#define TRUCKSIM_MINIMAP_H

#include <ultra64.h>
#include "../world/road.h"
#include "../sim/truck.h"

/* Renders a crisp, zero-RTT 2D GPS minimap in the bottom-right corner */
void minimap_draw(Gfx **gp, const RoadWindow *rw, const TruckState *truck);

#endif /* TRUCKSIM_MINIMAP_H */
