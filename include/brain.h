#pragma once

#include <stdint.h>
#include "config.h"
#include "genome.h"

#define BRAIN_EVAL_NODES (NN_HIDDEN_MAX + NN_OUTPUTS)

/* Compiled, evaluation-ready neural network.
   Built once from a Genome at birth. Nodes are stored in topological order
   with their incoming connections contiguous, so evaluation is one linear pass. */
typedef struct {
    uint8_t nodeCount;                      /* hidden + outputs to evaluate */
    uint8_t connCount;
    uint8_t node[BRAIN_EVAL_NODES];         /* global node index, eval order */
    uint8_t act[BRAIN_EVAL_NODES];          /* activation per eval node */
    uint8_t start[BRAIN_EVAL_NODES + 1];    /* incoming conn range per eval node */
    uint8_t src[NN_CONN_MAX];               /* source node per conn */
    float   w[NN_CONN_MAX];                 /* weight per conn */
} Brain;

/* Compile genome topology into a Brain. */
void BrainCompile(const Genome *g, Brain *b);

/* Evaluate the network. vals[NN_NODE_COUNT] receives every node value;
   outputs are at vals[NN_NODE_OUT_BASE + o]. Inactive hidden slots are 0. */
void BrainEval(const Brain *b, const float in[NN_INPUTS], float vals[NN_NODE_COUNT]);
