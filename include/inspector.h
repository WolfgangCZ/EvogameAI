#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "raylib.h"
#include "sim.h"

/* Inspector: a floating window showing one field cell and its chains, with
   an optionally selected chain that is followed while the simulation runs.
   UI module: reads the simulation, never changes it. */
typedef struct {
    bool      open;
    int       cell;          /* selected field cell */
    bool      hasChain;      /* a chain is selected */
    uint64_t  seq;           /* identity of the selected chain (sequence + length) */
    int       len;
    float     x, y;          /* its last known position, cells */
    bool      lost;          /* no matching chain found near the last position */
    long long lastTick;      /* sim tick of the last follow update */
    Rectangle win;           /* window rectangle, screen px */
    bool      dragging;
    Vector2   dragOffset;
    int       listScroll;    /* first chain row shown */
} Inspector;

/* Closed inspector with a default window position. */
void InspectorInit(Inspector *in);

/* Left click in the world at `worldPx` (render units). Selects the cell and,
   when zoomed in far enough to see glyphs, the chain under the cursor. */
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

/* Highlight the selected cell and chain. Call inside BeginMode2D. */
void InspectorDrawWorld(const Inspector *in, Camera2D cam);

/* Draw a sequence letter by letter, motif letters coloured by ability
   (exact bright, one-mismatch dim), others grey. Returns the width drawn. */
int DrawSequence(int x, int y, uint64_t seq, int len, int fontSize);
