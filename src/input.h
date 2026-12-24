#ifndef TRUCKSIM_INPUT_H
#define TRUCKSIM_INPUT_H

#include <stdbool.h>

typedef struct {
    // Driving analog/held controls
    float steer;          // [-1..1] (-1 left, +1 right)
    float throttle;       // [0..1] (A or R)
    float brake;          // [0..1] (B or Z)

    // Edge-triggered actions
    bool  cruise_toggle;  // L (or C-Right)
    bool  camera_toggle;  // C-Up
    bool  horn_pressed;   // C-Down
    bool  pause_pressed;  // START

    // Menu navigation (edge-triggered)
    bool  nav_up;
    bool  nav_down;
    bool  nav_left;
    bool  nav_right;
    bool  confirm;        // A or START
    bool  cancel;         // B
} InputState;

void input_init(void);
void input_poll(InputState *out);

#endif // TRUCKSIM_INPUT_H
