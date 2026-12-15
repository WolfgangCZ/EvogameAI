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
    ABIL_REPLICASE = 0,   /* copies a chain in the same tile */
    ABIL_SYNTHASE,        /* converts local monomer into lipid */
    ABIL_STABILIZER,      /* halves own breakage */
    ABIL_LIGASE,          /* seals breaks of chains in its group (tile or vesicle) */
    ABIL_PIGMENT,         /* captures light: N → M in its group (tile or vesicle) */
    ABIL_COUNT            /* max 8: 2 bits each in an AbilBits (uint16) */
} AbilityId;

/* Ability quality per chain: 2 bits per ability in an AbilBits.
   0 = none, 1 = motif with one mismatch (half strength), 2 = exact motif. */
typedef uint16_t AbilBits;
#define ABIL_Q(bits, a)  (((bits) >> (2 * (a))) & 3u)

/* Motif table entry */
typedef struct {
    const char *name;
    const char *pattern;   /* letters A-D */
    AbilityId   ability;
} Motif;

/* Runtime-tunable chain parameters */
typedef struct {
    float polyRate;       /* new dimers per tile per second per M² */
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
    float pigment;        /* N→M conversions per second by an exact pigment at light 1 */
    float ligase;         /* repair strength s: a break in a group is sealed with chance
                             sL/(sL+1), L = ligases in the group (exact 1, one mismatch 0.5) */
    float tagLen;         /* template recognition: first N letters must match the replicase's own (0 = off) */
    float tagMiss;        /* copy-rate factor for templates without the matching tag */
    float linkLen;        /* inside vesicles a template counts as at least this many letters
                             long (copy chance = copy / max(len, linkLen)), so fragments of a
                             genome are not copied faster than the genome itself (0 = off) */
    float jiggle;         /* Brownian step of a 2-letter chain, tiles per sqrt(second);
                             scaled by sqrt(2/len): bigger molecules move less */
    float sink;           /* sinking speed, tiles per second */
} ChainParams;

/* Structure-of-arrays chain storage */
typedef struct {
    float    *x, *y;      /* position in field-tile units */
    uint64_t *seq;
    uint8_t  *len;
    AbilBits *abil;       /* cached ability qualities (ABIL_Q) */
    int32_t  *ves;        /* enclosing vesicle index, -1 = free in the water */
} ChainArrays;

/* Per-tick event counters (for stats/charts) */
typedef struct {
    int64_t dimers;           /* spontaneous new chains */
    int64_t elongations;
    int64_t breaks;
    int64_t repairs;          /* breaks sealed by a ligase */
    int64_t copiesReplicase;  /* copies whose template carries a replicase motif */
    int64_t copiesOther;      /* copies of chains without one (parasitic) */
    int64_t mutants;          /* copies with at least one error */
    int64_t synth;            /* M→L conversions by synthases */
    int64_t pigment;          /* N→M conversions by pigments (light captured) */
    int64_t dropped;          /* births blocked by capacity */
    int64_t frays;            /* letters lost from chain ends */
    int64_t vesFormed;        /* vesicle events (counted here: they happen in ChainReact) */
    int64_t vesDivided;
    int64_t vesBurst;
    int64_t vesDropped;       /* vesicle births blocked by capacity */
} ChainEvents;

/* Chain system state */
typedef struct {
    ChainParams p;
    int         capacity;
    int         count;
    ChainArrays a;            /* live chains, sorted by tile after commit */
    ChainArrays b;            /* scratch: sorted copy during react */

    int32_t    *tileStart;    /* [FIELD_TILES+1] chains of tile c in `a` after commit
                                 (free chains of c, then chains of vesicles whose home is c) */
    int32_t    *sortStart;    /* [maxKeys+1] chains of sort key k in `b` during react:
                                 key = tile for free chains, FIELD_TILES + vesicle b-index if enclosed */
    int32_t     maxKeys;      /* FIELD_TILES + vesicle capacity */
    int32_t    *tileOf;       /* [capacity] sort key scratch */
    int32_t    *sortHist;     /* [sortThreads][maxKeys] per-thread histograms / offsets */
    int32_t    *sortBlock;    /* [sortThreads+1] per-block sums for the parallel prefix */
    int32_t    *sortRun;      /* [maxKeys] per-key running offsets for the parallel prefix */
    int         sortThreads;  /* threads the histograms were sized for */

    /* react → commit scratch (indexed by sorted position in b / by tile) */
    uint8_t    *alive;
    uint64_t   *childSeq;
    uint8_t    *childLen;
    uint8_t    *dimer;        /* per tile: 0 = none, else 0x10 | 4-bit sequence */
    int32_t    *vtag;         /* [capacity] vesicle tag of the survivor (VTAG_*, vesicle.h) */
    int32_t    *ctag;         /* [capacity] vesicle tag of the child */

    /* per-row scratch */
    int64_t    *rowStats;     /* [FIELD_H][ROW_STATS] */
    int32_t    *rowOut;       /* [FIELD_H+1] output offsets */

    /* statistics (last tick) */
    ChainEvents ev;
    int64_t     letters;      /* matter held in chains */
    int64_t     enclosed;     /* chains inside vesicles */
    int32_t     withAbility[ABIL_COUNT][2];  /* [ability][partial, exact] chain counts */
    int64_t     fieldDelta[FIELD_COUNT];     /* net change chains caused in fields this tick */
} ChainSys;

/* Defaults for chain parameters */
void ChainParamsDefault(ChainParams *p);

/* Allocate storage for `capacity` chains; `vesCapacity` sizes the sort keys
   for enclosed chains. Returns false on OOM (freed). */
bool ChainSysCreate(ChainSys *cs, int capacity, int vesCapacity);

/* Free storage. Safe on zeroed struct. */
void ChainSysDestroy(ChainSys *cs);

struct VesSys;

/* Move chains: free ones with currents, Brownian jiggle, sinking (walls at
   surface/floor); enclosed ones follow their vesicle and stay inside it. Parallel. */
void ChainMove(ChainSys *cs, const Env *e, const struct VesSys *vs, uint32_t tick);

/* Sort chains into the scratch buffer by key: tile (free) or vesicle (enclosed). */
void ChainSort(ChainSys *cs, const struct VesSys *vs);

/* Per-tile chemistry, parallel over rows. For each tile: vesicle formation,
   free-chain chemistry on the tile's pools, then each vesicle of the tile
   (exchange, uptake, decay, burst/divide) and its chains on the vesicle's
   internal pool. Everything a tile touches belongs to that tile. */
void ChainReact(ChainSys *cs, struct VesSys *vs, Env *e, uint32_t tick);

/* Write survivors and newborns back in tile order (after VesCommit, which
   provides the new vesicle indices); update chain and vesicle content stats. */
void ChainCommit(ChainSys *cs, struct VesSys *vs, uint32_t tick);

/* Ability bits for a sequence (motif scan, allows one mismatch). */
AbilBits ChainAbilities(uint64_t seq, int len);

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

/* Seed tool: insert up to `count` copies of `seq` into tile `tile`, paying
   their letters from that tile's M, then N (matter stays conserved). Keeps
   the tile order, so the copies are visible immediately. Not per-tick:
   moves the tail of the chain arrays. Returns the number inserted. */
int ChainInject(ChainSys *cs, Env *e, int tile, uint64_t seq, int len, int count, uint32_t seed);

/* Write a sequence as letters into buf (size >= CHAIN_MAX_LEN + 1). */
void ChainSeqToString(uint64_t seq, int len, char *buf);
