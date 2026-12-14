#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

/* ── Field registry ──────────────────────────────────────────── */
/* Each field is an integer amount of matter per grid tile.
   Adding a field = add an enum entry + a row in FieldInfo defaults. */
typedef enum {
    FIELD_N = 0,   /* inert nutrient */
    FIELD_M,       /* activated monomer (energy currency) */
    FIELD_L,       /* lipid (membrane material) */
    FIELD_COUNT
} FieldId;

/* Where a reaction's rate comes from (multiplies the base rate) */
typedef enum {
    RATE_CONST = 0,   /* everywhere */
    RATE_LIGHT,       /* × light map × light intensity */
    RATE_VENT         /* × vent map × vent intensity */
} RateSource;

/* ── Environmental reaction registry ─────────────────────────── */
/* Moves matter between two fields in the same tile.
   energy: +1 = activation (energy enters), -1 = decay (energy lost as heat). */
typedef struct {
    const char *name;
    uint8_t     from, to;     /* FieldId */
    uint8_t     source;       /* RateSource */
    int8_t      energy;
    float       rate;         /* fraction of `from` converted per second at map value 1 */
    float       rateMax;      /* UI slider range */
} EnvReaction;

typedef enum {
    RX_LIGHT_ACTIVATION = 0,  /* N → M in light */
    RX_VENT_MONOMER,          /* N → M at vents */
    RX_VENT_LIPID,            /* N → L at vents */
    RX_MONOMER_DECAY,         /* M → N */
    RX_LIPID_DECAY,           /* L → N */
    RX_COUNT
} EnvReactionId;

/* Runtime-tunable environment parameters */
typedef struct {
    float       lightIntensity;           /* multiplies the light map */
    float       ventIntensity;            /* multiplies the vent map */
    float       currentStrength;          /* max current speed, tiles per second */
    float       diffusion[FIELD_COUNT];   /* fraction sent to each neighbor per second */
    EnvReaction reactions[RX_COUNT];
    /* Environmental cycles: factor = max(0, 1 + amp·sin(2π t / period)); period 0 = off */
    float       dayPeriod, dayAmp;        /* day/night: light reactions, UV breakage */
    float       ventPeriod, ventAmp;      /* vent pulses: vent reactions */
    float       heatPeriod, heatAmp;      /* temperature: breakage and decay ×heat, copying ×(2-heat) */
    float       wetPeriod, wetAmp;        /* wet/dry: concentration ×; polymerization, growth, vesicle formation */
    /* Local temperature: heat(tile) = cycle heat × (coolBase + ventHeat × plume + sunHeat × light × day) */
    float       coolBase;                 /* temperature of open water far from vents */
    float       ventHeat;                 /* extra heat at a vent (rising warm plume) */
    float       sunHeat;                  /* surface warming by sunlight */
} EnvParams;

/* Current cycle factors (global, updated once per tick; all average ~1) */
typedef struct {
    float day;    /* light multiplier */
    float vent;   /* vent multiplier */
    float heat;   /* temperature: > 1 hot (breakage, decay), < 1 cool (copying) */
    float conc;   /* concentration: > 1 dry phase (polymerization, formation) */
} EnvCycle;

/* Environment state: fields, static maps, transport scratch, statistics */
typedef struct {
    EnvParams p;
    EnvCycle  cyc;                 /* this tick's cycle factors */

    int32_t *field[FIELD_COUNT];   /* [FIELD_TILES] matter amounts */
    int32_t *out[FIELD_COUNT];     /* transport scratch per field: [tile*4 + dir] amount sent
                                      E, W, N, S (a tile's 4 values share 16 bytes) */

    /* Static maps (built once from the seed) */
    float   *light;      /* [FIELD_TILES] 0..1, surface-lit, fades with depth */
    float   *vent;       /* [FIELD_TILES] 0..1, vent source strength */
    float   *plume;      /* [FIELD_TILES] 0..1, warm water rising above vents (heat map shape) */
    float   *plumeGx, *plumeGy;  /* [FIELD_TILES] gradient of plume per tile (thermophoresis) */
    float   *lightGy;            /* [FIELD_TILES] vertical gradient of light per tile */
    float   *faceE;      /* [FIELD_TILES] flow through east face, tiles/s at strength 1 */
    float   *faceS;      /* [FIELD_TILES] flow through south (lower) face */
    int      ventX[ENV_VENT_COUNT];

    /* Statistics (updated every tick) */
    int64_t  initialMatter;
    int64_t  total[FIELD_COUNT];
    int64_t  energyIn, energyOut;  /* units activated / decayed in the last tick */
    int64_t *rowStats;             /* scratch [FIELD_H][FIELD_COUNT + 2] */
} Env;

/* Fill params with defaults. */
void EnvParamsDefault(EnvParams *p);

/* Allocate, build static maps from `seed`, fill with ENV_INITIAL_NUTRIENT of N.
   Returns false on OOM (env is left freed). */
bool EnvCreate(Env *e, uint64_t seed);

/* Free all memory. Safe on a zeroed Env. */
void EnvDestroy(Env *e);

/* Update the cycle factors for this tick (call before the other phases). */
void EnvCycleUpdate(Env *e, uint32_t tick);

/* Local temperature factor of tile c this tick (1 = average) */
static inline float EnvHeat(const Env *e, int c) {
    return e->cyc.heat * (e->p.coolBase + e->p.ventHeat * e->plume[c] * e->cyc.vent
                          + e->p.sunHeat * e->light[c] * e->cyc.day);
}

/* Copy-rate factor at temperature factor `heat`: copying needs cool, paired strands */
static inline float EnvCopyFactor(float heat) { float f = 2.0f - heat; return f > 0.0f ? f : 0.0f; }

/* Diffusion + currents for every field. Exactly conserves matter. Parallel. */
void EnvTransport(Env *e, uint32_t tick);

/* Environmental reactions + statistics (field totals, energy flow). Parallel. */
void EnvReact(Env *e, uint32_t tick);

/* Short field name */
const char *FieldName(FieldId f);
