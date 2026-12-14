#pragma once

#include "raylib.h"
#include "sim.h"
#include "settings.h"

/* Smoothed performance numbers shown in the UI panel */
typedef struct {
    float msPerTick;                /* average sim cost per tick */
    float ticksPerSec;              /* sim ticks executed per second */
    float phaseMs[PHASE_COUNT];     /* per-phase ms/tick */
    float renderMs;                 /* world draw (CPU) time per frame */
} PerfStats;

/* Draw the right-side panel. Edits `st` and the simulation's EnvParams. */
void UIDraw(Simulation *s, SimSettings *st, const PerfStats *perf);
