#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "env.h"

/* ── Sequences ───────────────────────────────────────────────── */
/* A chain is up to CHAIN_MAX_LEN letters from {A,B,C,D}, 2 bits per letter,
   letter i stored at bits [2i, 2i+1] of a uint64. */
#define CHAIN_MAX_LEN 32
#define CHAIN_MIN_LEN  2   /* shorter pieces dissolve back into nutrient */

/* ── Ability registry ────────────────────────────────────────── */
/* Adding an ability = enum entry + motif row in chain.c + the code that uses it. */
typedef enum {
    ABIL_REPLICASE = 0,   /* copies a chain in the same cell */
    ABIL_SYNTHASE,        /* converts local monomer into lipid */
    ABIL_STABILIZER,      /* halves own breakage */
    ABIL_COUNT
} AbilityId;

/* Ability quality per chain: 2 bits per ability in a uint8.
   0 = none, 1 = motif with one mismatch (half strength), 2 = exact motif. */
#define ABIL_Q(bits, a)  (((bits) >> (2 * (a))) & 3u)

/* Motif table entry */
typedef struct {
    const char *name;
    const char *pattern;   /* letters A-D */
    AbilityId   ability;
} Motif;

/* Runtime-tunable chain parameters */
typedef struct {
    float polyRate;       /* new dimers per cell per second per M² */
    float elongRate;      /* letters added per chain per second per M unit */
    float breakRate;      /* breaks per bond per second */
    float lightBreak;     /* extra breakage factor at full light (UV damage) */
    float fray;           /* letters lost per chain end per second (back to N); makes
                             chains persist only where monomer is rich enough to regrow */
    float copyRate;       /* letters copied per second by an exact replicase */
    float selfCopy;       /* factor when a replicase picks itself as template (D3) */
    float mutation;       /* per-letter copy error probability */
    float synthRate;      /* M→L conversions per second by an exact synthase */
    float stabilizer;     /* breakage multiplier with exact stabilizer */
    float tagLen;         /* template recognition: first N letters must match the replicase's own (0 = off) */
    float tagMiss;        /* copy-rate factor for templates without the matching tag */
    float jiggle;         /* Brownian step of a 2-letter chain, cells per sqrt(second);
                             scaled by sqrt(2/len): bigger molecules move less */
    float sink;           /* sinking speed, cells per second */
} ChainParams;

/* Structure-of-arrays chain storage */
typedef struct {
    float    *x, *y;      /* position in field-cell units */
    uint64_t *seq;
    uint8_t  *len;
    uint8_t  *abil;       /* cached ability qualities (ABIL_Q) */
} ChainArrays;

/* Per-tick event counters (for stats/charts) */
typedef struct {
    int64_t dimers;           /* spontaneous new chains */
    int64_t elongations;
    int64_t breaks;
    int64_t copiesReplicase;  /* copies whose template carries a replicase motif */
    int64_t copiesOther;      /* copies of chains without one (parasitic) */
    int64_t mutants;          /* copies with at least one error */
    int64_t synth;            /* M→L conversions by synthases */
    int64_t dropped;          /* births blocked by capacity */
    int64_t frays;            /* letters lost from chain ends */
} ChainEvents;

/* Chain system state */
typedef struct {
    ChainParams p;
    int         capacity;
    int         count;
    ChainArrays a;            /* live chains, sorted by cell after commit */
    ChainArrays b;            /* scratch: sorted copy during react */

    int32_t    *cellStart;    /* [FIELD_CELLS+1] chains of cell c in `a` after commit */
    int32_t    *sortStart;    /* [FIELD_CELLS+1] same for `b` during react */
    int32_t    *cellOf;       /* [capacity] scratch for counting sort */
    int32_t    *sortHist;     /* [sortThreads][FIELD_CELLS] per-thread histograms / offsets */
    int32_t    *sortBlock;    /* [sortThreads+1] per-block sums for the parallel prefix */
    int32_t    *sortRun;      /* [FIELD_CELLS] per-cell running offsets for the parallel prefix */
    int         sortThreads;  /* threads the histograms were sized for */

    /* react → commit scratch (indexed by sorted position in b / by cell) */
    uint8_t    *alive;
    uint64_t   *childSeq;
    uint8_t    *childLen;
    uint8_t    *dimer;        /* per cell: 0 = none, else 0x10 | 4-bit sequence */

    /* per-row scratch */
    int64_t    *rowStats;     /* [FIELD_H][ROW_STATS] */
    int32_t    *rowOut;       /* [FIELD_H+1] output offsets */

    /* statistics (last tick) */
    ChainEvents ev;
    int64_t     letters;      /* matter held in chains */
    int32_t     withAbility[ABIL_COUNT][2];  /* [ability][partial, exact] chain counts */
    int64_t     fieldDelta[FIELD_COUNT];     /* net change chains caused in fields this tick */
} ChainSys;

/* Defaults for chain parameters */
void ChainParamsDefault(ChainParams *p);

/* Allocate storage for `capacity` chains. Returns false on OOM (freed). */
bool ChainSysCreate(ChainSys *cs, int capacity);

/* Free storage. Safe on zeroed struct. */
void ChainSysDestroy(ChainSys *cs);

/* Move chains: currents, Brownian jiggle, sinking; walls at surface/floor. Parallel. */
void ChainMove(ChainSys *cs, const Env *e, uint32_t tick);

/* Sort chains by field cell into the scratch buffer. */
void ChainSort(ChainSys *cs);

/* Per-cell chemistry: polymerization, elongation, breakage, copying, synthesis.
   Modifies the env fields of each cell. Parallel over rows. */
void ChainReact(ChainSys *cs, Env *e, uint32_t tick);

/* Write survivors and newborns back in cell order; update stats. */
void ChainCommit(ChainSys *cs, Env *e, uint32_t tick);

/* Ability bits for a sequence (motif scan, allows one mismatch). */
uint8_t ChainAbilities(uint64_t seq, int len);

/* Motif table access (for UI) */
int          MotifCount(void);
const Motif *MotifGet(int i);
const char  *AbilityName(AbilityId a);

/* Letter positions (bit i = letter i) of the best match of ability `ab`'s
   motif in `seq`; *quality gets 0 (none), 1 (one mismatch) or 2 (exact). */
uint32_t ChainMotifPositions(uint64_t seq, int len, AbilityId ab, int *quality);

/* Parse letters A-D (case-insensitive) into a sequence. Returns the length,
   or 0 if invalid or not within CHAIN_MIN_LEN..CHAIN_MAX_LEN. */
int ChainParseSeq(const char *text, uint64_t *seq);

/* Seed tool: insert up to `count` copies of `seq` into cell `cell`, paying
   their letters from that cell's M, then N (matter stays conserved). Keeps
   the cell order, so the copies are visible immediately. Not per-tick:
   moves the tail of the chain arrays. Returns the number inserted. */
int ChainInject(ChainSys *cs, Env *e, int cell, uint64_t seq, int len, int count, uint32_t seed);

/* Write a sequence as letters into buf (size >= CHAIN_MAX_LEN + 1). */
void ChainSeqToString(uint64_t seq, int len, char *buf);
