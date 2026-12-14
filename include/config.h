#pragma once

/* ── Window ──────────────────────────────────────────────────── */
#define WINDOW_WIDTH    1600
#define WINDOW_HEIGHT    900
#define WINDOW_TITLE    "Evolution Simulation"
#define TARGET_FPS        60

/* ── Simulation world (toroidal box) ─────────────────────────── */
#define WORLD_WIDTH     12000
#define WORLD_HEIGHT     9000

/* ── UI sidebar ──────────────────────────────────────────────── */
#define UI_PANEL_WIDTH  300

/* ── Camera ──────────────────────────────────────────────────── */
#define CAMERA_ZOOM_MIN  0.05f
#define CAMERA_ZOOM_MAX  8.0f
#define CAMERA_ZOOM_STEP 0.12f   /* fraction of current zoom per wheel tick */

/* ── Capacities (runtime defaults, override with --cap / --food) ── */
#define DEFAULT_CREATURE_CAP  100000
#define DEFAULT_FOOD_CAP       50000
#define INITIAL_CREATURES         20

/* ── Food ────────────────────────────────────────────────────── */
#define FOOD_TARGET       2000    /* default food cap in the world */
#define FOOD_SPAWN_RATE   1.5f    /* default food items spawned per second */
#define FOOD_NUTRITION   20.0f
#define FOOD_SIZE         5.0f

/* ── Creature physics / energy ───────────────────────────────── */
#define CREATURE_MAX_ENERGY   100.0f /* max energy at reference size */
#define CREATURE_SIZE           6.0f /* reference body radius px */
#define CREATURE_TURN_RATE      3.0f /* rad/s at |turn| = 1 */
#define CREATURE_ACCEL          3.0f /* thrust acceleration multiplier */
#define MOVE_COST_SCALE         0.03f/* energy/s per px/s of speed (× size weight) */
#define VISION_COST_SCALE       0.00005f /* energy/s per vision² × halfAngle */

/* ── Genetic trait ranges ────────────────────────────────────── */
#define TRAIT_PI              3.14159265f
#define TRAIT_SIZE_MIN        3.0f
#define TRAIT_SIZE_MAX       12.0f
#define TRAIT_SPEED_MIN      20.0f
#define TRAIT_SPEED_MAX     120.0f
#define TRAIT_VISION_INIT_MIN 40.0f
#define TRAIT_VISION_INIT_MAX 200.0f
#define TRAIT_VISION_MIN     10.0f
#define TRAIT_VISION_MAX   1000.0f   /* hard cap keeps neighbor queries bounded */
#define TRAIT_ANGLE_MIN       0.01f
#define TRAIT_ANGLE_MAX       TRAIT_PI
#define TRAIT_METAB_MIN       1.0f
#define TRAIT_METAB_MAX       8.0f
#define TRAIT_LIFESPAN_MIN   60.0f
#define TRAIT_LIFESPAN_MAX  600.0f
#define TRAIT_MUT_MIN         0.005f
#define TRAIT_MUT_MAX         0.5f

/* ── Neural network ──────────────────────────────────────────── */
#define NN_INPUTS    7
#define NN_OUTPUTS   3
#define NN_HIDDEN_MAX         8
#define NN_CONN_MAX          64
#define NN_NODE_HIDDEN_BASE   NN_INPUTS
#define NN_NODE_OUT_BASE      (NN_INPUTS + NN_HIDDEN_MAX)
#define NN_NODE_COUNT         (NN_INPUTS + NN_HIDDEN_MAX + NN_OUTPUTS)

/* ── Reproduction ────────────────────────────────────────────── */
#define REPRODUCE_MIN_ENERGY      40.0f
#define REPRODUCE_NN_THRESHOLD     0.7f   /* output[2] must exceed this */
#define REPRODUCE_ENERGY_COST      0.5f   /* fraction of energy passed to child */
#define REPRODUCE_COOLDOWN         8.0f   /* seconds before creature can reproduce again */
#define REPRODUCE_SPAWN_OFFSET    20.0f   /* child spawns within ± this of parent */

/* ── Spatial grid (food & creature proximity queries) ────────── */
/*    Cell size must divide the world and exceed the max eat    */
/*    radius (TRAIT_SIZE_MAX + FOOD_SIZE) so eating needs 3×3.  */
#define GRID_CELL_SIZE  100
#define GRID_COLS       (WORLD_WIDTH  / GRID_CELL_SIZE)   /* 120 */
#define GRID_ROWS       (WORLD_HEIGHT / GRID_CELL_SIZE)   /* 90  */
#define GRID_CELL_COUNT (GRID_COLS * GRID_ROWS)

/* ── Simulation ──────────────────────────────────────────────── */
#define FIXED_DT  (1.0f / 60.0f)   /* every sim tick advances exactly this */
