#pragma once

#include <stdbool.h>
#include "raylib.h"
#include "simulation.h"

/* Draw world background, food and creatures inside BeginMode2D(cam).
   Culls everything outside the visible viewport and picks level of detail
   from the camera zoom. `selected` is a creature index or -1. */
void RenderWorld(const Simulation *s, Camera2D cam, int vpW, int vpH,
                 int selected, bool showVision);
