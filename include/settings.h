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
    VIEW_VESICLES,        /* vesicles colored by contents */
    VIEW_HEAT,            /* local temperature: blue cool → red hot */
    VIEW_COUNT
} ViewMode;

/* What a left click in the world does */
typedef enum {
    TOOL_INSPECT = 0,     /* select a tile / chain and show the inspector */
    TOOL_SEED,            /* inject copies of the seed sequence (free, or in a new vesicle) */
    TOOL_COUNT
} Tool;

/* UI panel tabs */
typedef enum { TAB_WORLD = 0, TAB_CHAINS, TAB_VESICLES, TAB_TOOLS, TAB_COUNT } UiTab;

#define UI_MAX_SECTIONS 24   /* collapsible panel sections */

/* Runtime UI/loop settings (simulation parameters live in EnvParams) */
typedef struct {
    bool paused;
    int  stepsPerFrame;   /* fixed-dt ticks per rendered frame (1..SETTINGS_MAX_STEPS) */
    bool turbo;           /* run as many ticks as fit in the frame budget */
    bool renderWorld;     /* draw the world (off = max sim throughput) */
    bool showCurrents;    /* draw current arrows */
    bool showGlyphs;      /* draw individual chains when zoomed in */
    bool showVesicles;    /* draw vesicle membranes when zoomed in */
    float nightShade;     /* display: how dark night gets (0 = no change, 1 = black at the surface) */
    bool seedVesicle;     /* seed tool wraps the copies in a new vesicle (protocell) */
    int  viewMode;        /* ViewMode */
    int  uiTab;           /* UiTab */
    int  tool;            /* Tool */
    bool collapsed[UI_MAX_SECTIONS];   /* per panel section */
    float scroll[TAB_COUNT];           /* panel scroll offset per tab, px */
} SimSettings;

#define SETTINGS_MAX_STEPS 100

/* Fill *s with defaults */
void SimSettingsDefault(SimSettings *s);
