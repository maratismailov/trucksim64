#ifndef TRUCKSIM_MINIMAP_H
#define TRUCKSIM_MINIMAP_H

#include "../world/road.h"
#include "../sim/truck.h"

// Renders a crisp, zero-RTT 2D GPS minimap in the bottom-right corner via rdpq
void minimap_draw(const RoadWindow *rw, const TruckState *truck);

#endif // TRUCKSIM_MINIMAP_H
