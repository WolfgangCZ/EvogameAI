#pragma once

#include <stdbool.h>
#include "raylib.h"
#include "sim.h"
#include "settings.h"

/* GPU texture + CPU pixel buffer for the field view (one pixel per field cell) */
typedef struct {
    Texture2D tex;
    Color    *pixels;               /* [FIELD_CELLS] */
    float     fieldMax[FIELD_COUNT];/* per-field normalization (from previous frame) */
} Renderer;

/* Create texture and buffers. Requires an open window. Returns false on failure. */
bool RendererInit(Renderer *r);

/* Release GPU and CPU resources. */
void RendererFree(Renderer *r);

/* World size in render units (pixels at zoom 1) */
#define WORLD_PX_W ((float)(FIELD_W * CELL_PX))
#define WORLD_PX_H ((float)(FIELD_H * CELL_PX))

/* Draw the world inside BeginMode2D(cam): field texture (repeated left/right
   to show the horizontal wrap) and optional current arrows. */
void RenderWorld(Renderer *r, const Simulation *s, const SimSettings *st, Camera2D cam,
                 int vpW, int vpH);
