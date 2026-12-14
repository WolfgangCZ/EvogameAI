#include "genome.h"

#include <assert.h>

/* ── Internal helpers ────────────────────────────────────────── */

static float ClampF(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Topological rank of a global node index (see Genome invariant). */
static float NodeRank(const Genome *g, int node) {
    if (node < NN_NODE_HIDDEN_BASE) return 0.0f;
    if (node < NN_NODE_OUT_BASE)    return g->hiddenRank[node - NN_NODE_HIDDEN_BASE];
    return 1.0f;
}

/* Perturb existing connection weights. */
static void MutateWeights(Genome *g, float rate, Rng *rng) {
    for (int c = 0; c < g->connCount; c++) {
        if (RngFloat(rng) < rate) {
            g->conns[c].weight = ClampF(g->conns[c].weight + RngRange(rng, -0.5f, 0.5f),
                                        -4.0f, 4.0f);
        }
    }
}

/* Add a connection from an input/hidden node to a node of strictly higher rank. */
static void MutateAddConnection(Genome *g, Rng *rng) {
    if (g->connCount >= NN_CONN_MAX) return;

    int fromSlot = RngInt(rng, 0, NN_INPUTS + g->hiddenCount - 1);
    int fromNode = (fromSlot < NN_INPUTS) ? fromSlot
                                          : NN_NODE_HIDDEN_BASE + (fromSlot - NN_INPUTS);
    float fromRank = NodeRank(g, fromNode);

    int targets[NN_HIDDEN_MAX + NN_OUTPUTS];
    int targetCount = 0;
    for (int h = 0; h < g->hiddenCount; h++) {
        if (g->hiddenRank[h] > fromRank) targets[targetCount++] = NN_NODE_HIDDEN_BASE + h;
    }
    for (int o = 0; o < NN_OUTPUTS; o++) targets[targetCount++] = NN_NODE_OUT_BASE + o;

    NNConn *c = &g->conns[g->connCount++];
    c->from   = (uint8_t)fromNode;
    c->to     = (uint8_t)targets[RngInt(rng, 0, targetCount - 1)];
    c->weight = RngRange(rng, -2.0f, 2.0f);
}

/* Split a connection A→B into A→N (w=1) and N→B (old weight).
   N gets the rank midway between A and B, preserving acyclicity. */
static void MutateAddHiddenNode(Genome *g, Rng *rng) {
    if (g->hiddenCount >= NN_HIDDEN_MAX) return;
    if (g->connCount == 0 || g->connCount >= NN_CONN_MAX) return;

    int    splitIdx = RngInt(rng, 0, g->connCount - 1);
    NNConn old      = g->conns[splitIdx];
    int    h        = g->hiddenCount;
    int    newNode  = NN_NODE_HIDDEN_BASE + h;

    g->hiddenRank[h] = 0.5f * (NodeRank(g, old.from) + NodeRank(g, old.to));
    g->hiddenAct[h]  = (uint8_t)RngInt(rng, 0, ACT_COUNT - 1);
    g->hiddenCount++;

    g->conns[splitIdx].to     = (uint8_t)newNode;
    g->conns[splitIdx].weight = 1.0f;

    NNConn *c = &g->conns[g->connCount++];
    c->from   = (uint8_t)newNode;
    c->to     = old.to;
    c->weight = old.weight;
}

/* Randomize the activation function of one hidden node. */
static void MutateActivation(Genome *g, Rng *rng) {
    if (g->hiddenCount == 0) return;
    g->hiddenAct[RngInt(rng, 0, g->hiddenCount - 1)] = (uint8_t)RngInt(rng, 0, ACT_COUNT - 1);
}

/* Perturb physical traits within their valid ranges. */
static void MutateTraits(Genome *g, float rate, Rng *rng) {
    float *traits[] = { &g->size, &g->speed, &g->visionAngle, &g->metabolism, &g->lifespan };
    const float mins[] = { TRAIT_SIZE_MIN, TRAIT_SPEED_MIN, TRAIT_ANGLE_MIN,
                           TRAIT_METAB_MIN, TRAIT_LIFESPAN_MIN };
    const float maxs[] = { TRAIT_SIZE_MAX, TRAIT_SPEED_MAX, TRAIT_ANGLE_MAX,
                           TRAIT_METAB_MAX, TRAIT_LIFESPAN_MAX };
    for (int i = 0; i < 5; i++) {
        if (RngFloat(rng) < rate) {
            float range = maxs[i] - mins[i];
            *traits[i] = ClampF(*traits[i] + RngRange(rng, -1.0f, 1.0f) * range * 0.1f,
                                mins[i], maxs[i]);
        }
    }
    if (RngFloat(rng) < rate) {
        g->vision = ClampF(g->vision + RngRange(rng, -20.0f, 20.0f),
                           TRAIT_VISION_MIN, TRAIT_VISION_MAX);
    }
    if (RngFloat(rng) < rate) {
        g->mutationRate = ClampF(g->mutationRate + RngRange(rng, -0.05f, 0.05f),
                                 TRAIT_MUT_MIN, TRAIT_MUT_MAX);
    }
}

/* ── Public API ──────────────────────────────────────────────── */

void GenomeRandom(Genome *g, Rng *rng) {
    assert(g != NULL && rng != NULL);

    g->size         = RngRange(rng, TRAIT_SIZE_MIN,        TRAIT_SIZE_MAX);
    g->speed        = RngRange(rng, TRAIT_SPEED_MIN,       TRAIT_SPEED_MAX);
    g->vision       = RngRange(rng, TRAIT_VISION_INIT_MIN, TRAIT_VISION_INIT_MAX);
    g->visionAngle  = RngRange(rng, TRAIT_ANGLE_MIN,       TRAIT_ANGLE_MAX);
    g->metabolism   = RngRange(rng, TRAIT_METAB_MIN,       TRAIT_METAB_MAX);
    g->lifespan     = RngRange(rng, TRAIT_LIFESPAN_MIN,    TRAIT_LIFESPAN_MAX);
    g->mutationRate = RngRange(rng, 0.01f, 0.3f);

    g->hiddenCount = 0;
    for (int h = 0; h < NN_HIDDEN_MAX; h++) {
        g->hiddenAct[h]  = ACT_LINEAR;
        g->hiddenRank[h] = 0.5f;
    }

    /* Sparse input → output connections (40% per pair) */
    g->connCount = 0;
    for (int i = 0; i < NN_INPUTS; i++) {
        for (int o = 0; o < NN_OUTPUTS; o++) {
            if (RngFloat(rng) < 0.4f && g->connCount < NN_CONN_MAX) {
                NNConn *c = &g->conns[g->connCount++];
                c->from   = (uint8_t)i;
                c->to     = (uint8_t)(NN_NODE_OUT_BASE + o);
                c->weight = RngRange(rng, -2.0f, 2.0f);
            }
        }
    }
}

void GenomeMutate(const Genome *parent, Genome *child, float mutationRate, Rng *rng) {
    assert(parent != NULL && child != NULL && rng != NULL);

    *child = *parent;
    float structRate = mutationRate * 0.25f;

    MutateWeights(child, mutationRate, rng);
    MutateTraits(child, mutationRate, rng);
    if (RngFloat(rng) < structRate)        MutateAddConnection(child, rng);
    if (RngFloat(rng) < structRate * 0.4f) MutateAddHiddenNode(child, rng);
    if (RngFloat(rng) < structRate)        MutateActivation(child, rng);
}

const char *ActivationFuncName(ActivationFunc f) {
    static const char *names[ACT_COUNT] = {
        "linear", "relu", "sigmoid", "tanh", "sin", "cos", "abs", "step"
    };
    if (f < 0 || f >= ACT_COUNT) return "unknown";
    return names[f];
}
