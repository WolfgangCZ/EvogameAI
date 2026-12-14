#pragma once

#include <stdbool.h>
#include "raylib.h"
#include "sim.h"
#include "settings.h"

/* GPU texture + CPU pixel buffer for the field view (one pixel per field tile) */
typedef struct {
    Texture2D tex;
    Color    *pixels;               /* [FIELD_TILES] */
    float     fieldMax[FIELD_COUNT];/* per-field normalization (from previous frame) */
} Renderer;

/* Create texture and buffers. Requires an open window. Returns false on failure. */
bool RendererInit(Renderer *r);

/* Release GPU and CPU resources. */
void RendererFree(Renderer *r);

/* World size in render units (pixels at zoom 1) */
#define WORLD_PX_W ((float)(FIELD_W * TILE_PX))
#define WORLD_PX_H ((float)(FIELD_H * TILE_PX))

/* Zoom at which individual chains are drawn as glyphs (a tile is then
   GLYPH_MIN_ZOOM * TILE_PX screen pixels wide). */
#define GLYPH_MIN_ZOOM   5.0f
#define GLYPH_MAX_COUNT  80000   /* per frame; beyond this glyphs are skipped */

/* Zoom at which vesicle membranes are drawn as circles */
#define VES_MIN_ZOOM     1.5f

/* Glyph radius in world units for a chain of `len` letters (area ~ length). */
static inline float GlyphRadius(int len) {
    return (float)TILE_PX * (0.05f + 0.022f * (float)len);
}

/* Glyph colour: replicase red, synthase yellow, stabilizer blue, ligase green, pigment violet, plain grey;
   one-mismatch motifs are dimmer. *exact is set if the shown motif is exact. */
Color GlyphColor(AbilBits abil, int len, bool *exact);

/* Draw the world inside BeginMode2D(cam): field texture (repeated left/right
   to show the horizontal wrap) and optional current arrows. */
void RenderWorld(Renderer *r, const Simulation *s, const SimSettings *st, Camera2D cam,
                 int vpW, int vpH);
