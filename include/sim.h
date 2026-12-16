#pragma once

#include <stdint.h>
#include "env.h"
#include "chain.h"
#include "vesicle.h"
#include "history.h"

/* Profiled phases of one tick. Each system is its own phase so its cost
   shows up separately in the UI and benchmark. */
typedef enum {
    PHASE_TRANSPORT = 0,   /* field diffusion + currents */
    PHASE_REACT,           /* environmental reactions + stats */
    PHASE_VES_MOVE,        /* vesicle movement + sort by tile */
    PHASE_VES_COLLIDE,     /* vesicle soft collision */
    PHASE_CH_MOVE,         /* chain movement */
    PHASE_CH_SORT,         /* chain counting sort by tile */
    PHASE_CH_REACT,        /* chain chemistry */
    PHASE_VES_COMMIT,      /* vesicle write-back */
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
    HS_SYNTHASES,          /* chains with a synthase motif (exact + partial) */
    HS_STABILIZERS,        /* chains with a stabilizer motif (exact + partial) */
    HS_LIGASES,            /* chains with a ligase motif (exact + partial) */
    HS_PIGMENTS,           /* chains with a pigment motif (exact + partial) */
    HS_REP_EXACT,          /* chains with an exact replicase motif */
    HS_AVG_LEN,            /* average chain length */
    HS_VESICLES,           /* vesicle count */
    HS_ENCLOSED,           /* chains inside vesicles */
    HS_VES_REP,            /* vesicles containing an exact replicase */
    HS_VES_SYN,            /* vesicles containing an exact synthase */
    HS_VES_PIG,            /* vesicles containing an exact pigment */
    HS_VES_DIV,            /* divisions per second */
    HS_VES_PN,             /* mean membrane permeability pN / pM / pL */
    HS_VES_PM,
    HS_VES_PL,
    HS_CYC_DAY,            /* cycle factors */
    HS_CYC_VENT,
    HS_CYC_HEAT,
    HS_CYC_CONC,
    HS_COUNT
} HistorySeries;

/* Top-level simulation */
typedef struct {
    Env       env;
    ChainSys  chains;
    VesSys    ves;
    long long tick;
    int64_t   matterError;   /* fields + chain letters + membranes + vesicle pools - initial; must stay 0 */
    History   history;

    double    phaseSec[PHASE_COUNT];   /* accumulated since last reset */
    long long phaseTicks;
} Simulation;

/* Allocate and initialize. Returns NULL on OOM. */
Simulation *SimCreate(uint64_t seed, int chainCapacity, int vesCapacity);

/* Free everything. Safe on NULL. */
void SimDestroy(Simulation *s);

/* Advance exactly one tick of FIXED_DT. */
void SimStep(Simulation *s);

/* Reset accumulated phase timings. */
void SimResetProfile(Simulation *s);

/* Short phase name */
const char *SimPhaseName(SimPhase p);

