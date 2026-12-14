#pragma once

#include "raylib.h"
#include "simulation.h"
#include "settings.h"

/* Smoothed performance numbers shown in the UI panel */
typedef struct {
    float msPerTick;                /* average sim cost per tick */
    float ticksPerSec;              /* sim ticks actually executed per second */
    float phaseMs[PHASE_COUNT];     /* per-phase ms/tick */
    float renderMs;                 /* world draw time per frame */
} PerfStats;

/* Draw the right-side UI panel: stats, perf, raygui controls, line charts */
void UIDraw(const Simulation *s, SimSettings *settings, const PerfStats *perf);
