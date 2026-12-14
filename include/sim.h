#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "env.h"
#include "chain.h"
#include "history.h"

/* Profiled phases of one tick. Each system is its own phase so its cost
   shows up separately in the UI and benchmark. */
typedef enum {
    PHASE_TRANSPORT = 0,   /* field diffusion + currents */
    PHASE_REACT,           /* environmental reactions + stats */
    PHASE_CH_MOVE,         /* chain movement */
    PHASE_CH_SORT,         /* chain counting sort by cell */
    PHASE_CH_REACT,        /* chain chemistry */
    PHASE_CH_COMMIT,       /* chain write-back + stats */
    PHASE_COUNT
} SimPhase;

/* History series recorded for the UI charts */
typedef enum {
    HS_NUTRIENT = 0,
    HS_MONOMER,
    HS_LIPID,
    HS_ENERGY_IN,          /* units/s */
    HS_ENERGY_OUT,         /* units/s */
    HS_CHAINS,             /* chain count */
    HS_LETTERS,            /* matter in chains */
    HS_REPLICASES,         /* chains with a replicase motif (exact + partial) */
    HS_COPY_REP,           /* copies/s of replicase-carrying templates */
    HS_COPY_OTHER,         /* copies/s of other templates (parasitic) */
    HS_COUNT
} HistorySeries;

/* Top-level simulation */
typedef struct {
    Env       env;
    ChainSys  chains;
    long long tick;
    int64_t   matterError;   /* fields + chain letters - initial; must stay 0 */
    History   history;

    double    phaseSec[PHASE_COUNT];   /* accumulated since last reset */
    long long phaseTicks;
} Simulation;

/* Allocate and initialize. Returns NULL on OOM. */
Simulation *SimCreate(uint64_t seed, int chainCapacity);

/* Free everything. Safe on NULL. */
void SimDestroy(Simulation *s);

/* Advance exactly one tick of FIXED_DT. */
void SimStep(Simulation *s);

/* Reset accumulated phase timings. */
void SimResetProfile(Simulation *s);

/* Short phase name */
const char *SimPhaseName(SimPhase p);

/* Set a named float parameter from "name=value" (e.g. "copy=8").
   Returns false for an unknown name or a malformed value. */
bool SimSetParam(Simulation *s, const char *assignment);

/* Print all named parameters as "name=value" pairs on one line. */
void SimPrintParams(const Simulation *s, FILE *out);
