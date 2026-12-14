#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "rng.h"
#include "genome.h"
#include "brain.h"
#include "grid.h"
#include "world.h"
#include "history.h"
#include "settings.h"

/* Profiled phases of one simulation tick */
typedef enum {
    PHASE_FOOD = 0,   /* food spawn */
    PHASE_GRID,       /* rebuild food + creature grids */
    PHASE_SENSE,      /* sensing + neural network (parallel) */
    PHASE_PHYSICS,    /* movement, energy, aging */
    PHASE_EAT,        /* eating + food compaction */
    PHASE_LIFE,       /* deaths, births, respawn, history */
    PHASE_COUNT
} SimPhase;

/* Creation parameters */
typedef struct {
    int      creatureCap;      /* max creatures (allocation size) */
    int      foodCap;          /* max food items (allocation size) */
    int      initialCreatures;
    int      initialFood;
    uint64_t seed;
} SimConfig;

/* Fill *c with defaults from config.h */
void SimConfigDefault(SimConfig *c);

/* Simulation state.
   Creatures are stored as structure-of-arrays in [0, count), kept compact by
   swap-remove. Per-tick ("hot") fields are separate arrays; genomes are
   "cold" and live in a slot pool referenced by gslot[i] (stable while alive). */
typedef struct {
    int    capacity;
    int    count;

    /* Hot per-creature arrays [capacity] */
    float *px, *py;          /* position */
    float *vx, *vy;          /* velocity */
    float *facing;           /* heading angle, radians in [-PI, PI] */
    float *dirX, *dirY;      /* unit heading vector (cached cos/sin of facing) */
    float *energy, *maxEnergy;
    float *age, *lifespan;
    float *cooldown;         /* reproduction cooldown seconds */
    float *speed;            /* max speed */
    float *vision;           /* vision radius */
    float *cosHalf;          /* cos(vision half-angle) */
    float *size;             /* body radius */
    float *baseDrain;        /* metabolism*sizeW + vision cost, energy/s */
    float *moveDrainK;       /* energy/s per px/s of speed */
    float *out;              /* NN outputs, NN_OUTPUTS per creature */
    int   *gslot;            /* genome pool slot */
    Brain *brain;            /* compiled NN */

    /* Cold genome pool [capacity] */
    Genome *genome;          /* by slot */
    int    *slotId;          /* unique creature id per slot */
    int    *slotToIndex;     /* slot → current creature index, -1 if free */
    int    *freeSlots;       /* stack of free slots */
    int     freeTop;

    Grid    crGrid;          /* creature spatial grid, rebuilt each tick */
    World   world;
    Rng     rng;
    History history;

    int       nextId;
    long long tick;
    long long totalBirths, totalDeaths;

    /* Inspector: NN values of one creature (genome slot), captured during sensing */
    int   inspectSlot;                  /* -1 = none */
    float inspectVals[NN_NODE_COUNT];   /* inputs, hidden, outputs */

    /* Profiling: accumulated seconds per phase since last reset */
    double    phaseSec[PHASE_COUNT];
    long long phaseTicks;
} Simulation;

/* Allocate and initialize. Returns NULL on OOM. */
Simulation *SimulationCreate(const SimConfig *cfg);

/* Free all memory. Safe on NULL. */
void SimulationDestroy(Simulation *s);

/* Advance exactly one tick of FIXED_DT. */
void SimulationStep(Simulation *s, const SimSettings *settings);

/* Index of the nearest creature to (x,y) within maxDist, or -1. O(n), UI use only. */
int SimulationPick(const Simulation *s, float x, float y, float maxDist);

/* Reset accumulated phase timings. */
void SimulationResetProfile(Simulation *s);

/* Short name of a phase */
const char *SimPhaseName(SimPhase p);
