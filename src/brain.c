#include "brain.h"

#include <assert.h>
#include <math.h>
#include <string.h>

static inline float Activate(int fn, float x) {
    switch (fn) {
        case ACT_LINEAR:  return x;
        case ACT_RELU:    return x > 0.0f ? x : 0.0f;
        case ACT_SIGMOID: return 1.0f / (1.0f + expf(-x));
        case ACT_TANH:    return tanhf(x);
        case ACT_SIN:     return sinf(x);
        case ACT_COS:     return cosf(x);
        case ACT_ABS:     return fabsf(x);
        case ACT_STEP:    return x >= 0.0f ? 1.0f : 0.0f;
        default:          return x;
    }
}

void BrainCompile(const Genome *g, Brain *b) {
    assert(g != NULL && b != NULL);

    /* Eval order: active hidden nodes sorted by rank, then outputs. */
    int   order[NN_HIDDEN_MAX];
    int   n = g->hiddenCount;
    for (int h = 0; h < n; h++) order[h] = h;
    for (int i = 1; i < n; i++) {                   /* insertion sort, n <= 8 */
        int k = order[i], j = i - 1;
        while (j >= 0 && g->hiddenRank[order[j]] > g->hiddenRank[k]) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = k;
    }

    int nodes = 0;
    for (int i = 0; i < n; i++) {
        b->node[nodes] = (uint8_t)(NN_NODE_HIDDEN_BASE + order[i]);
        b->act[nodes]  = g->hiddenAct[order[i]];
        nodes++;
    }
    for (int o = 0; o < NN_OUTPUTS; o++) {
        b->node[nodes] = (uint8_t)(NN_NODE_OUT_BASE + o);
        b->act[nodes]  = (o < 2) ? ACT_TANH : ACT_SIGMOID;  /* thrust, turn | reproduce */
        nodes++;
    }
    b->nodeCount = (uint8_t)nodes;

    /* Group incoming connections per eval node, skipping invalid ones. */
    int conns = 0;
    for (int k = 0; k < nodes; k++) {
        b->start[k] = (uint8_t)conns;
        for (int c = 0; c < g->connCount; c++) {
            const NNConn *cn = &g->conns[c];
            if (cn->to != b->node[k]) continue;
            int from = cn->from;
            int fromValid = (from < NN_INPUTS) ||
                            (from >= NN_NODE_HIDDEN_BASE &&
                             from <  NN_NODE_HIDDEN_BASE + g->hiddenCount);
            if (!fromValid) continue;
            b->src[conns] = (uint8_t)from;
            b->w[conns]   = cn->weight;
            conns++;
        }
    }
    b->start[nodes] = (uint8_t)conns;
    b->connCount    = (uint8_t)conns;
}

void BrainEval(const Brain *b, const float in[NN_INPUTS], float vals[NN_NODE_COUNT]) {
    memset(vals, 0, sizeof(float) * NN_NODE_COUNT);
    for (int i = 0; i < NN_INPUTS; i++) vals[i] = in[i];

    for (int k = 0; k < b->nodeCount; k++) {
        float s = 0.0f;
        for (int c = b->start[k]; c < b->start[k + 1]; c++) s += vals[b->src[c]] * b->w[c];
        vals[b->node[k]] = Activate(b->act[k], s);
    }
}
