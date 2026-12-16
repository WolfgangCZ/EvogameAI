#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "env.h"
#include "chain.h"

/* ── Vesicles (step 3) ───────────────────────────────────────── */
/* A vesicle is a lipid bubble: a membrane (lipid units), an internal monomer
   pool, and the chains enclosed in it (chains with ves = this index). Enclosed
   chains react only with each other and with the internal pools (M, N).
   Each vesicle has its own heritable membrane permeabilities pN, pM, pL
   (multipliers of the global rates): random at formation, copied with drift
   to daughters. Leakier membranes decay faster and lose longer chains.
   A vesicle belongs to the tile of its center; all its interactions with the
   environment go through that tile, so tiles stay independent (parallel rows). */

/* Radius in tiles: area ∝ lipid */
#define VES_RADIUS_K  0.12f

/* Runtime-tunable vesicle parameters (registered in params.c) */
typedef struct {
    float formL;       /* tile L needed for spontaneous formation */
    float formRate;    /* formations per tile per second when L >= formL */
    float formLipid;   /* membrane lipid of a new vesicle (taken from tile L) */
    float capture;     /* chance that a free chain in the tile gets enclosed at formation */
    float uptake;      /* fraction of tile L absorbed into the membrane per second (at full contents) */
    float osmotic;     /* contents needed for growth: uptake × n/(n + osmotic), n = enclosed
                          chains (osmotic pressure of RNA drives membrane growth); 0 = off */
    float leakLen;     /* chains of at most this length leak out through the membrane; 0 = off */
    float leak;        /* leak chance per second of such a short chain (and of a short new copy) */
    float perm;        /* fraction of the M difference (tile - inside) crossing per second (× pM) */
    float permN;       /* same for N (× pN) */
    float permSpread;  /* new vesicles get each p in [1/spread, spread], log-uniform; 1 = all equal */
    float permDrift;   /* daughter p = parent p × e^u, u uniform in [-drift, drift] */
    float permCost;    /* membrane decay × (1 - cost + cost × mean(pN, pM, pL)) */
    float decay;       /* fraction of membrane lipid lost per second (→ N, energy out) */
    float divide;      /* divide when lipid >= divide × formLipid */
    float burst;       /* burst when lipid < burst × formLipid (contents released) */
    float shield;      /* breakage multiplier for enclosed chains (protective interior,
                          e.g. citrate-chelated Mg2+, Adamala & Szostak 2013); 1 = none */
    float jiggle;      /* Brownian step of a formation-size vesicle, tiles per sqrt(s) */
    float push;        /* collision: overlap removed per second (× dt per tick, capped at 0.5);
                          0 = vesicles pass through each other */
} VesParams;

/* Structure-of-arrays vesicle storage */
typedef struct {
    float    *x, *y;       /* center, tile units */
    float    *dx, *dy;     /* movement this tick (enclosed chains follow) */
    float    *r;           /* radius, tiles (from lipid, set in VesMove) */
    int32_t  *lipid;       /* membrane matter */
    int32_t  *m;           /* internal monomer */
    int32_t  *n;           /* internal nutrient */
    float    *pN, *pM, *pL; /* heritable membrane permeabilities (multipliers, 1 = default) */
    uint64_t *id;          /* unique id (parent keeps its id on division) */
    uint16_t *gen;         /* number of divisions in this lineage */
    int32_t  *home;        /* tile whose chain range holds this vesicle's chains (set at commit) */
    int32_t  *nChains;     /* enclosed chains (set at chain commit) */
    AbilBits *abil;        /* best ability quality among contents, ABIL_Q layout */
} VesArrays;

/* Per-tick vesicle events */
typedef struct {
    int64_t formed, divided, burst, dropped;
} VesEvents;

/* Vesicle system state */
typedef struct VesSys {
    VesParams  p;
    int        capacity;
    int        count;
    VesArrays  a;              /* live, grouped by home tile after commit */
    VesArrays  b;              /* scratch: sorted by current tile during react */

    int32_t   *tileStart;      /* [FIELD_TILES+1] vesicles of tile t in `a` after commit */
    int32_t   *sortStart;      /* [FIELD_TILES+1] vesicles of tile t in `b` during react */
    int32_t   *posOf;          /* [capacity] index in a → index in b (this tick) */
    int32_t   *tileOf;         /* [capacity] sort scratch */
    float     *px, *py;        /* [capacity] collision push per b index (this tick) */
    float      rMax;           /* largest radius (set in VesSort): bounds the collision search */

    /* react → commit (indexed by b position / by tile) */
    uint8_t   *alive;          /* 0 = burst this tick */
    uint8_t   *divides;        /* 1 = divides this tick */
    int32_t   *dLipid, *dM, *dN; /* daughter membrane / monomer / nutrient */
    uint8_t   *formed;         /* [FIELD_TILES] a vesicle forms here this tick */
    int32_t   *newIdx;         /* [capacity] b → new a index (-1 if burst) */
    int32_t   *daughterIdx;    /* [capacity] b → daughter's new a index */
    int32_t   *formedIdx;      /* [FIELD_TILES] new a index of the vesicle formed in tile t */

    int64_t   *rowStats;       /* [FIELD_H][VES_RS_COUNT] */
    int32_t   *rowOut;         /* [FIELD_H+1] */

    /* statistics (last tick) */
    VesEvents  ev;
    int64_t    lipidTotal;     /* matter in membranes */
    int64_t    mTotal;         /* matter in internal pools (M + N) */
    float      avgP[3];        /* mean pN, pM, pL over all vesicles (last stats) */
    float      avgPSyn[3];     /* same over vesicles containing an exact synthase */
    int64_t    enclosed;       /* chains inside vesicles */
    int32_t    withAbility[ABIL_COUNT][2];   /* vesicles containing [partial, exact] */
} VesSys;

/* Permeability limits */
#define VES_P_MIN  0.05f
#define VES_P_MAX  20.0f

/* Tag stored per chain between react and commit (see ChainReact) */
#define VTAG_FREE      (-1)
#define VTAG_DAUGHTER  (1 << 30)   /* | b index: goes to the daughter */
#define VTAG_FORMED    (1 << 29)   /* | tile: enclosed by the vesicle formed in that tile */
#define VTAG_INDEX     ((1 << 29) - 1)

void VesParamsDefault(VesParams *p);
bool VesSysCreate(VesSys *vs, int capacity);
void VesSysDestroy(VesSys *vs);

/* Currents + jiggle (bigger vesicles move less); stores dx, dy, r. Parallel. */
void VesMove(VesSys *vs, const Env *e, uint32_t tick);

/* Counting sort by current tile, a → b; fills posOf and rMax. */
void VesSort(VesSys *vs);

/* Soft collision between vesicles: each overlapping pair is pushed apart by
   k × overlap (k = push × dt), shared by mass (area), so big ones move less.
   Gather pass (reads old positions, writes own push) then apply pass, so the
   result does not depend on thread count. Updates x, y, dx, dy in a and b
   (enclosed chains follow through dx, dy). Run after VesSort. Parallel. */
void VesCollide(VesSys *vs);

/* Write survivors, daughters and new vesicles back to `a`, grouped by tile;
   fills newIdx / daughterIdx / formedIdx for the chain commit. */
void VesCommit(VesSys *vs, uint32_t tick);

/* Row helpers used by ChainReact (vesicle row statistics). */
void VesRowBegin(VesSys *vs, int y);
void VesRowOut(VesSys *vs, int y, int out);

/* After the chain commit: vesicle content statistics (withAbility, enclosed). */
void VesStats(VesSys *vs);

/* Seed tool: create a vesicle at tile `tile` with membrane `lipid` paid from
   the tile's L, then M, then N; enclose `count` copies of `seq` (letters paid
   from M, then N). Returns the number of chains enclosed, or -1 if no vesicle
   could be made. Not per-tick (shifts arrays). */
int VesInject(VesSys *vs, ChainSys *cs, Env *e, int tile, int lipid,
              uint64_t seq, int len, int count, uint32_t seed);
