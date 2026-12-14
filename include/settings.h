#pragma once

#include <stdbool.h>

/* What the world view shows */
typedef enum {
    VIEW_COMPOSITE = 0,   /* all fields blended over the water/light backdrop */
    VIEW_NUTRIENT,
    VIEW_MONOMER,
    VIEW_LIPID,
    VIEW_ENVIRONMENT,     /* light, vents, current speed */
    VIEW_CHAINS,          /* chain density colored by ability */
    VIEW_COUNT
} ViewMode;

/* Runtime UI/loop settings (simulation parameters live in EnvParams) */
typedef struct {
    bool paused;
    int  stepsPerFrame;   /* fixed-dt ticks per rendered frame (1..SETTINGS_MAX_STEPS) */
    bool turbo;           /* run as many ticks as fit in the frame budget */
    bool renderWorld;     /* draw the world (off = max sim throughput) */
    bool showCurrents;    /* draw current arrows */
    int  viewMode;        /* ViewMode */
    int  uiTab;           /* UI panel tab: 0 = environment, 1 = chains */
} SimSettings;

#define SETTINGS_MAX_STEPS 100

/* Fill *s with defaults */
void SimSettingsDefault(SimSettings *s);
