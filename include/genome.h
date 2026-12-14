#pragma once

#include <stdint.h>
#include "config.h"
#include "rng.h"

/* ── Activation function enum ────────────────────────────────── */
typedef enum {
    ACT_LINEAR = 0,
    ACT_RELU,
    ACT_SIGMOID,
    ACT_TANH,
    ACT_SIN,
    ACT_COS,
    ACT_ABS,
    ACT_STEP,
    ACT_COUNT
} ActivationFunc;

/* ── Connection between two nodes (global node indices) ──────── */
typedef struct {
    uint8_t from;    /* source node: input or hidden */
    uint8_t to;      /* destination node: hidden or output */
    float   weight;  /* [-4, 4] */
} NNConn;

/* ── Genome — physical traits + dynamic NN topology ─────────── */
/* Node ordering invariant: inputs have rank 0, outputs rank 1, each hidden
   node has a rank in (0,1). Every connection goes from lower to higher rank,
   so the network is always acyclic and evaluable in rank order. */
typedef struct {
    float   size;         /* body radius px */
    float   speed;        /* max speed px/s */
    float   vision;       /* detection radius px */
    float   visionAngle;  /* half-angle of FOV cone, radians */
    float   metabolism;   /* base energy drain per second */
    float   lifespan;     /* max age in seconds */
    float   mutationRate; /* per-trait mutation probability */

    int     hiddenCount;                  /* active hidden nodes 0..NN_HIDDEN_MAX */
    uint8_t hiddenAct[NN_HIDDEN_MAX];     /* ActivationFunc per hidden slot */
    float   hiddenRank[NN_HIDDEN_MAX];    /* topological rank per hidden slot */
    int     connCount;                    /* active connections 0..NN_CONN_MAX */
    NNConn  conns[NN_CONN_MAX];
} Genome;

/* Random traits and sparse input→output connections (no hidden nodes). */
void GenomeRandom(Genome *g, Rng *rng);

/* Copy parent into child and apply mutation with the given rate (asexual). */
void GenomeMutate(const Genome *parent, Genome *child, float mutationRate, Rng *rng);

/* Human-readable activation name. */
const char *ActivationFuncName(ActivationFunc f);
