#pragma once

#include "raylib.h"
#include "sim.h"
#include "settings.h"
#include "inspector.h"

/* Smoothed performance numbers shown in the UI panel */
typedef struct {
    float msPerTick;                /* average sim cost per tick */
    float ticksPerSec;              /* sim ticks executed per second */
    float phaseMs[PHASE_COUNT];     /* per-phase ms/tick */
    float renderMs;                 /* world draw (CPU) time per frame */
} PerfStats;

#define UI_MAX_PRESETS 12

/* UI state that is not a simulation setting: text fields, tool options,
   the inspector, cached preset list, status line. */
typedef struct {
    Inspector inspector;
    char      seedText[CHAIN_MAX_LEN + 8];   /* seed sequence, letters A-D */
    float     seedCount;                     /* copies per click */
    bool      editSeed;
    char      presetName[48];
    bool      editPreset;
    char      presets[UI_MAX_PRESETS][48];   /* preset names found in presets/ */
    int       presetCount;
    bool      presetsDirty;                  /* rescan the folder */
    char      status[128];                   /* last action result */
    double    statusTime;
    float     contentH[TAB_COUNT];           /* last content height per tab (for scrolling) */
} UiState;

/* Defaults (seed = a stabilized replicase). */
void UIStateInit(UiState *ui);

/* True while a text field has keyboard focus (main must ignore shortcuts). */
bool UIWantsKeyboard(const UiState *ui);

/* True if the mouse is over the panel or a UI window (no world input). */
bool UIMouseCaptured(const UiState *ui, Vector2 mouse);

/* Left click in the world: inspect or seed depending on the active tool. */
void UIWorldClick(UiState *ui, Simulation *s, const SimSettings *st, Vector2 worldPx, float zoom);

/* Draw the right-side panel and floating windows. Edits `st`, the
   simulation parameters, and `ui`. */
void UIDraw(Simulation *s, SimSettings *st, UiState *ui, const PerfStats *perf);
