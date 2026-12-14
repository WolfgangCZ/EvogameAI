#pragma once

#include <stdint.h>
#include "env.h"
#include "history.h"

/* Profiled phases of one tick. Later steps add chain/cell systems here;
   each system is its own phase so its cost shows up separately. */
typedef enum {
    PHASE_TRANSPORT = 0,   /* field diffusion + currents */
    PHASE_REACT,           /* environmental reactions + stats */
    PHASE_COUNT
} SimPhase;

/* History series recorded for the UI charts */
typedef enum {
    HS_NUTRIENT = 0,
    HS_MONOMER,
    HS_LIPID,
    HS_ENERGY_IN,          /* units/s */
    HS_ENERGY_OUT,         /* units/s */
    HS_COUNT
} HistorySeries;

/* Top-level simulation: owns the environment (and later chains, cells). */
typedef struct {
    Env       env;
    long long tick;
    History   history;

    double    phaseSec[PHASE_COUNT];   /* accumulated since last reset */
    long long phaseTicks;
} Simulation;

/* Allocate and initialize. Returns NULL on OOM. */
Simulation *SimCreate(uint64_t seed);

/* Free everything. Safe on NULL. */
void SimDestroy(Simulation *s);

/* Advance exactly one tick of FIXED_DT. */
void SimStep(Simulation *s);

/* Reset accumulated phase timings. */
void SimResetProfile(Simulation *s);

/* Short phase name */
const char *SimPhaseName(SimPhase p);
