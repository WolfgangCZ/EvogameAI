#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "raylib.h"
#include "sim.h"

/* Inspector: a floating window showing one field tile (its vesicles and
   chains) or one selected vesicle (its contents), plus an optionally selected
   chain. Selections are followed while the simulation runs.
   UI module: reads the simulation, never changes it. */
typedef struct {
    bool      open;
    int       tile;          /* selected field tile */
    bool      hasChain;      /* a chain is selected */
    uint64_t  seq;           /* identity of the selected chain (sequence + length) */
    int       len;
    float     x, y;          /* its last known position, tiles */
    bool      lost;          /* no matching chain found near the last position */
    bool      hasVes;        /* a vesicle is selected */
    uint64_t  vesId;         /* its id (kept by the parent on division) */
    float     vx, vy;        /* its last known center, tiles */
    int       vesIdx;        /* its current index in the vesicle arrays */
    bool      vesLost;       /* burst, or moved out of the search range */
    long long lastTick;      /* sim tick of the last follow update */
    Rectangle win;           /* window rectangle, screen px */
    bool      dragging;
    Vector2   dragOffset;
    int       listScroll;    /* first chain row shown */
} Inspector;

/* Closed inspector with a default window position. */
void InspectorInit(Inspector *in);

/* Left click in the world at `worldPx` (render units). Selects the tile and,
   when zoomed in far enough, the chain or vesicle under the cursor. */
void InspectorPick(Inspector *in, const Simulation *s, Vector2 worldPx, float zoom);

/* Track the selected chain after the simulation advanced. Call once per frame.
   Matches by identical sequence near the last position, so a chain that
   broke, frayed, grew or mutated is reported as lost. */
void InspectorFollow(Inspector *in, const Simulation *s);

/* True if the mouse is over the open window (world input should be ignored). */
bool InspectorHovered(const Inspector *in, Vector2 mouse);

/* Draw the window in screen space and handle its input (drag, close,
   scrolling, clicking a chain row to select it). */
void InspectorDraw(Inspector *in, const Simulation *s);

/* Highlight the selected tile and chain. Call inside BeginMode2D. */
void InspectorDrawWorld(const Inspector *in, Camera2D cam);

/* Draw a sequence letter by letter, motif letters coloured by ability
   (exact bright, one-mismatch dim), others grey. Returns the width drawn. */
int DrawSequence(int x, int y, uint64_t seq, int len, int fontSize);
