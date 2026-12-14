#pragma once

/* ── Window ──────────────────────────────────────────────────── */
#define WINDOW_WIDTH    1600
#define WINDOW_HEIGHT    900
#define WINDOW_TITLE    "Primordial Soup"
#define TARGET_FPS        60
#define UI_PANEL_WIDTH   300

/* ── World: side view of a water column ──────────────────────── */
/* Field grid: wraps horizontally; row 0 = surface, row FIELD_H-1 = floor. */
#define FIELD_W        512
#define FIELD_H        256
#define FIELD_TILES    (FIELD_W * FIELD_H)
#define TILE_PX        3      /* render scale: screen px per field tile at zoom 1 */

/* ── Camera ──────────────────────────────────────────────────── */
#define CAMERA_ZOOM_MIN  0.25f
#define CAMERA_ZOOM_MAX  16.0f
#define CAMERA_ZOOM_STEP 0.12f

/* ── Environment defaults (all runtime-tunable in EnvParams) ─── */
#define ENV_INITIAL_NUTRIENT   256     /* matter units per tile at start (all inert N) */
#define ENV_LIGHT_DEPTH        0.2f    /* light e-folding depth as fraction of FIELD_H */
#define ENV_VENT_COUNT         4
#define ENV_VENT_RADIUS        5.0f    /* vent source radius, tiles */
#define ENV_PLUME_WIDTH       18.0f    /* plume half-width, tiles */
#define ENV_MAX_OUTFLOW        0.45f   /* max fraction of a tile leaving per tick */

/* ── Chains ──────────────────────────────────────────────────── */
#define DEFAULT_CHAIN_CAP  2000000     /* override with --chains N */
#define DEFAULT_VES_CAP     200000     /* override with --vesicles N */

/* ── Simulation ──────────────────────────────────────────────── */
#define FIXED_DT  (1.0f / 60.0f)       /* every tick advances exactly this */
