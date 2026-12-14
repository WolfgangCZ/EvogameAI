#pragma once

#include <stdbool.h>

/* Runtime-adjustable parameters exposed via the UI panel */
typedef struct {
    /* Simulation */
    bool  paused;
    int   stepsPerFrame;  /* fixed-dt sim ticks per rendered frame (1..SETTINGS_MAX_STEPS) */
    bool  turbo;          /* run as many ticks as fit in the frame budget */
    int   foodTarget;     /* runtime food cap */
    float foodSpawnRate;  /* food items spawned per second */
    float mutRateMult;    /* multiplier on genome mutation rate */
    int   minPopulation;  /* respawn floor: keep at least this many creatures alive */
    /* Rendering */
    bool  renderWorld;    /* draw the world at all (off = max sim throughput) */
    bool  showVision;     /* draw FOV cones (only when zoomed in) */
} SimSettings;

#define SETTINGS_MAX_STEPS 100

/* Fill *s with safe defaults */
void SimSettingsDefault(SimSettings *s);
