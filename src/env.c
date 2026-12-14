#include "env.h"
#include "rng.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define STATS_STRIDE (FIELD_COUNT + 2)   /* per row: totals..., energyIn, energyOut */

enum { DIR_E = 0, DIR_W, DIR_N, DIR_S };

/* Horizontal distance with wrap-around, in (-FIELD_W/2, FIELD_W/2]. */
static float WrapDX(float dx) {
    if (dx >  0.5f * FIELD_W) dx -= FIELD_W;
    if (dx < -0.5f * FIELD_W) dx += FIELD_W;
    return dx;
}

/* ── Defaults ────────────────────────────────────────────────── */

void EnvParamsDefault(EnvParams *p) {
    assert(p != NULL);
    p->lightIntensity  = 1.0f;
    p->ventIntensity   = 1.0f;
    p->currentStrength = 3.0f;
    p->diffusion[FIELD_N] = 0.30f;
    p->diffusion[FIELD_M] = 0.30f;
    p->diffusion[FIELD_L] = 0.05f;   /* lipid aggregates diffuse slowly */

    const EnvReaction rx[RX_COUNT] = {
        { "Light N>M",   FIELD_N, FIELD_M, RATE_LIGHT, +1, 0.05f,  0.5f },
        { "Vent N>M",    FIELD_N, FIELD_M, RATE_VENT,  +1, 0.50f,  3.0f },
        { "Vent N>L",    FIELD_N, FIELD_L, RATE_VENT,  +1, 0.10f,  1.0f },
        { "Decay M>N",   FIELD_M, FIELD_N, RATE_CONST, -1, 0.02f,  0.2f },
        { "Decay L>N",   FIELD_L, FIELD_N, RATE_CONST, -1, 0.005f, 0.05f },
    };
    memcpy(p->reactions, rx, sizeof(rx));
    p->dayPeriod  = 120.0f;  p->dayAmp  = 1.0f;
    p->ventPeriod = 900.0f;  p->ventAmp = 0.5f;
    p->heatPeriod = 600.0f;  p->heatAmp = 0.3f;
    p->wetPeriod  = 300.0f;  p->wetAmp  = 0.5f;
    p->coolBase   = 0.8f;
    p->ventHeat   = 1.5f;
    p->sunHeat    = 0.3f;
}

static float CycleFactor(float period, float amp, double t) {
    if (period <= 0.0f || amp == 0.0f) return 1.0f;
    double ph = t / (double)period;
    ph -= (double)(long long)ph;                 /* keep the sinf argument small */
    float f = 1.0f + amp * sinf(6.2831853f * (float)ph);
    return f > 0.0f ? f : 0.0f;
}

void EnvCycleUpdate(Env *e, uint32_t tick) {
    double t = (double)tick * FIXED_DT;
    const EnvParams *p = &e->p;
    e->cyc.day  = CycleFactor(p->dayPeriod,  p->dayAmp,  t);
    e->cyc.vent = CycleFactor(p->ventPeriod, p->ventAmp, t);
    e->cyc.heat = CycleFactor(p->heatPeriod, p->heatAmp, t);
    e->cyc.conc = CycleFactor(p->wetPeriod,  p->wetAmp,  t);
}

const char *FieldName(FieldId f) {
    static const char *names[FIELD_COUNT] = { "Nutrient", "Monomer", "Lipid" };
    return (f >= 0 && f < FIELD_COUNT) ? names[f] : "?";
}

/* ── Static maps ─────────────────────────────────────────────── */

/* Light: exponential fade with depth × gentle horizontal variation. */
static void BuildLight(Env *e, Rng *rng) {
    float depth = ENV_LIGHT_DEPTH * FIELD_H;
    float ph1 = RngRange(rng, 0.0f, 2.0f * PI_F), ph2 = RngRange(rng, 0.0f, 2.0f * PI_F);
    for (int x = 0; x < FIELD_W; x++) {
        float u = (float)x / FIELD_W * 2.0f * PI_F;
        float surface = 0.65f + 0.25f * sinf(2.0f * u + ph1) + 0.10f * sinf(5.0f * u + ph2);
        for (int y = 0; y < FIELD_H; y++) {
            e->light[y * FIELD_W + x] = surface * expf(-((float)y + 0.5f) / depth);
        }
    }
}

/* Vents: spaced along the floor with jitter; Gaussian source strength. */
static void BuildVents(Env *e, Rng *rng) {
    memset(e->vent, 0, sizeof(float) * FIELD_TILES);
    float spacing = (float)FIELD_W / ENV_VENT_COUNT;
    float r2 = ENV_VENT_RADIUS * ENV_VENT_RADIUS;
    for (int v = 0; v < ENV_VENT_COUNT; v++) {
        int vx = (int)((v + 0.5f) * spacing + RngRange(rng, -0.3f, 0.3f) * spacing);
        vx = ((vx % FIELD_W) + FIELD_W) % FIELD_W;
        e->ventX[v] = vx;
        int reach = (int)(ENV_VENT_RADIUS * 3.0f);
        for (int y = FIELD_H - 1 - reach; y < FIELD_H; y++) {
            if (y < 0) continue;
            for (int dx = -reach; dx <= reach; dx++) {
                int   x  = ((vx + dx) % FIELD_W + FIELD_W) % FIELD_W;
                float dy = (float)(FIELD_H - 1 - y);
                float s  = expf(-((float)(dx * dx) + dy * dy) / (2.0f * r2));
                float *c = &e->vent[y * FIELD_W + x];
                if (s > *c) *c = s;
            }
        }
    }
}

/* Warm water rising above each vent: Gaussian across (wider than the vent),
   exponential decay upward. Static shape of the local temperature map. */
static void BuildPlume(Env *e) {
    const float w = ENV_VENT_RADIUS * 2.5f, rise = (float)FIELD_H * 0.35f;
    const int reach = (int)(w * 3.0f);
    memset(e->plume, 0, sizeof(float) * FIELD_TILES);
    for (int v = 0; v < ENV_VENT_COUNT; v++) {
        for (int y = 0; y < FIELD_H; y++) {
            float up = expf(-(float)(FIELD_H - 1 - y) / rise);
            for (int dx = -reach; dx <= reach; dx++) {
                int x = ((e->ventX[v] + dx) % FIELD_W + FIELD_W) % FIELD_W;
                float s = up * expf(-(float)(dx * dx) / (2.0f * w * w));
                float *c = &e->plume[y * FIELD_W + x];
                if (s > *c) *c = s;
            }
        }
    }
}

/* Central-difference gradients of the static heat-map parts (x wraps, y
   one-sided at the walls), so thermophoresis needs no per-chain math beyond
   a few multiplies. */
static void BuildHeatGradients(Env *e) {
    for (int y = 0; y < FIELD_H; y++) {
        int yn = y > 0 ? y - 1 : y, ys = y < FIELD_H - 1 ? y + 1 : y;
        float dy = (float)(ys - yn);
        for (int x = 0; x < FIELD_W; x++) {
            int c  = y * FIELD_W + x;
            int xe = y * FIELD_W + (x == FIELD_W - 1 ? 0 : x + 1);
            int xw = y * FIELD_W + (x == 0 ? FIELD_W - 1 : x - 1);
            e->plumeGx[c] = 0.5f * (e->plume[xe] - e->plume[xw]);
            e->plumeGy[c] = (e->plume[ys * FIELD_W + x] - e->plume[yn * FIELD_W + x]) / dy;
            e->lightGy[c] = (e->light[ys * FIELD_W + x] - e->light[yn * FIELD_W + x]) / dy;
        }
    }
}

/* Currents from a stream function ψ on tile corners → exactly divergence-free
   face flows. ψ = 0 on surface and floor, so no flow crosses the walls.
   Each vent drives a rising plume with return flow on both sides; a weak
   background circulation adds large slow tiles. */
static void BuildCurrents(Env *e, Rng *rng) {
    const int CW = FIELD_W, CH = FIELD_H + 1;      /* corner grid, x wraps */
    float *psi = malloc(sizeof(float) * (size_t)CW * CH);
    assert(psi != NULL);

    float bgPhase = RngRange(rng, 0.0f, 2.0f * PI_F);
    float sigma = ENV_PLUME_WIDTH;
    for (int cy = 0; cy < CH; cy++) {
        float vert = sinf(PI_F * (float)cy / FIELD_H);   /* 0 at surface and floor */
        for (int cx = 0; cx < CW; cx++) {
            float p = 0.0f;
            for (int v = 0; v < ENV_VENT_COUNT; v++) {
                float dx = WrapDX((float)cx - (float)e->ventX[v]);
                /* dψ/dx > 0 at the vent → upward flow (y grows downward) */
                p += dx * expf(-dx * dx / (2.0f * sigma * sigma));
            }
            p += 0.3f * sigma * sinf(2.0f * PI_F * 3.0f * (float)cx / FIELD_W + bgPhase);
            psi[cy * CW + cx] = vert * p;
        }
    }
    for (int cx = 0; cx < CW; cx++) {          /* exact zero on the walls */
        psi[cx] = 0.0f;
        psi[(CH - 1) * CW + cx] = 0.0f;
    }

    /* Face flows: east face of tile (x,y) lies between corners (x+1,y) and (x+1,y+1);
       south face between corners (x,y+1) and (x+1,y+1). */
    float maxV = 1e-6f;
    for (int y = 0; y < FIELD_H; y++) {
        for (int x = 0; x < FIELD_W; x++) {
            int x1 = (x + 1) % CW;
            float fe = psi[(y + 1) * CW + x1] - psi[y * CW + x1];
            float fs = -(psi[(y + 1) * CW + x1] - psi[(y + 1) * CW + x]);
            e->faceE[y * FIELD_W + x] = fe;
            e->faceS[y * FIELD_W + x] = fs;
            if (fabsf(fe) > maxV) maxV = fabsf(fe);
            if (fabsf(fs) > maxV) maxV = fabsf(fs);
        }
    }
    float inv = 1.0f / maxV;   /* normalize: fastest face = 1 tile/s at strength 1 */
    for (int c = 0; c < FIELD_TILES; c++) { e->faceE[c] *= inv; e->faceS[c] *= inv; }
    free(psi);
}

/* ── Lifetime ────────────────────────────────────────────────── */

bool EnvCreate(Env *e, uint64_t seed) {
    assert(e != NULL);
    memset(e, 0, sizeof(*e));
    EnvParamsDefault(&e->p);
    EnvCycleUpdate(e, 0);

    bool ok = true;
    for (int f = 0; f < FIELD_COUNT; f++) {
        e->field[f] = malloc(sizeof(int32_t) * FIELD_TILES);
        ok = ok && e->field[f];
    }
    for (int f = 0; f < FIELD_COUNT; f++) {
        e->out[f] = malloc(sizeof(int32_t) * 4 * FIELD_TILES);
        ok = ok && e->out[f];
    }
    e->light    = malloc(sizeof(float) * FIELD_TILES);
    e->vent     = malloc(sizeof(float) * FIELD_TILES);
    e->plume    = malloc(sizeof(float) * FIELD_TILES);
    e->plumeGx  = malloc(sizeof(float) * FIELD_TILES);
    e->plumeGy  = malloc(sizeof(float) * FIELD_TILES);
    e->lightGy  = malloc(sizeof(float) * FIELD_TILES);
    e->faceE    = malloc(sizeof(float) * FIELD_TILES);
    e->faceS    = malloc(sizeof(float) * FIELD_TILES);
    e->rowStats = malloc(sizeof(int64_t) * FIELD_H * STATS_STRIDE);
    ok = ok && e->light && e->vent && e->plume && e->plumeGx && e->plumeGy && e->lightGy && e->faceE && e->faceS && e->rowStats;
    if (!ok) {
        EnvDestroy(e);
        return false;
    }

    Rng rng;
    RngSeed(&rng, seed);
    BuildLight(e, &rng);
    BuildVents(e, &rng);
    BuildPlume(e);
    BuildHeatGradients(e);
    BuildCurrents(e, &rng);

    for (int c = 0; c < FIELD_TILES; c++) {
        e->field[FIELD_N][c] = ENV_INITIAL_NUTRIENT;
        for (int f = 1; f < FIELD_COUNT; f++) e->field[f][c] = 0;
    }
    e->initialMatter  = (int64_t)ENV_INITIAL_NUTRIENT * FIELD_TILES;
    e->total[FIELD_N] = e->initialMatter;
    return true;
}

void EnvDestroy(Env *e) {
    if (!e) return;
    for (int f = 0; f < FIELD_COUNT; f++) free(e->field[f]);
    for (int f = 0; f < FIELD_COUNT; f++) free(e->out[f]);
    free(e->light); free(e->vent); free(e->plume); free(e->plumeGx); free(e->plumeGy); free(e->lightGy); free(e->faceE); free(e->faceS); free(e->rowStats);
    memset(e, 0, sizeof(*e));
}

/* ── Transport ───────────────────────────────────────────────── */
/* Two passes, all fields fused (2 parallel regions per tick instead of 6):
   1) each tile decides how much of each field it sends to each neighbor
      (diffusion share + upwind current share), using integer amounts and
      stochastic rounding;
   2) each tile subtracts what it sent and adds what its neighbors sent to it.
   Sender and receiver use the same stored number, so matter is conserved
   exactly. Outflow is capped below the tile's content, so amounts stay >= 0.
   The current part of the weights depends only on the tile, so it is computed
   once and shared by N, M and L. */

/* Split T >= 0 units over 4 directions in proportion to w (sum W > 0), exactly:
   floors via one reciprocal (no integer division), then a fix-up so the parts
   sum to T even if float rounding over- or undershoots; leftover units go to
   hash-chosen directions with w > 0. */
static inline void SplitOut(int32_t T, const float w[4], float W, uint32_t h, int32_t o[4]) {
    const float scale = (float)T / W;
    int32_t used = 0;
    for (int d = 0; d < 4; d++) { o[d] = (int32_t)(w[d] * scale); used += o[d]; }
    int32_t r = T - used;
    while (r < 0) {                      /* rare: float overshoot, take from the largest */
        int m = 0;
        for (int d = 1; d < 4; d++) if (o[d] > o[m]) m = d;
        o[m]--; r++;
    }
    for (int i = 0, d = (int)(h & 3u); r > 0 && i < 8; i++, d = (d + 1) & 3) {
        if (w[d] > 0.0f) { o[d]++; r--; }
    }
}

void EnvTransport(Env *e, uint32_t tick) {
    assert(e != NULL);
    const float s = e->p.currentStrength * FIXED_DT;
    float k[FIELD_COUNT];
    for (int f = 0; f < FIELD_COUNT; f++) k[f] = fminf(e->p.diffusion[f] * FIXED_DT, 0.1f);
    int y;

#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        const float kn = y > 0 ? 1.0f : 0.0f, ks = y < FIELD_H - 1 ? 1.0f : 0.0f;   /* walls */
        for (int x = 0; x < FIELD_W; x++) {
            int c  = y * FIELD_W + x;
            int xw = x == 0 ? FIELD_W - 1 : x - 1;
            /* Current (upwind) part of the weights: per tile, shared by all fields */
            float fe = e->faceE[c] * s;                        /* + = flows east  */
            float fw = e->faceE[y * FIELD_W + xw] * s;         /* west face, + = flows east (in) */
            float fs = e->faceS[c] * s;                        /* + = flows down  */
            float fn = y > 0 ? e->faceS[c - FIELD_W] * s : 0;  /* north face, + = flows down (in) */
            float adv[4];
            adv[DIR_E] = fe > 0.0f ? fe : 0.0f;
            adv[DIR_W] = fw < 0.0f ? -fw : 0.0f;
            adv[DIR_N] = (fn < 0.0f ? -fn : 0.0f) * kn;
            adv[DIR_S] = (fs > 0.0f ? fs : 0.0f) * ks;

            for (int f = 0; f < FIELD_COUNT; f++) {
                int32_t *o = &e->out[f][c * 4];
                int av = e->field[f][c];
                if (av <= 0) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
                float w[4];
                w[DIR_E] = k[f] + adv[DIR_E];
                w[DIR_W] = k[f] + adv[DIR_W];
                w[DIR_N] = k[f] * kn + adv[DIR_N];
                w[DIR_S] = k[f] * ks + adv[DIR_S];
                float W = w[0] + w[1] + w[2] + w[3];
                if (W <= 0.0f) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
                if (W > ENV_MAX_OUTFLOW) {
                    float sc = ENV_MAX_OUTFLOW / W;
                    for (int d = 0; d < 4; d++) w[d] *= sc;
                    W = ENV_MAX_OUTFLOW;
                }
                uint32_t h = Hash32((uint32_t)c, tick, (uint32_t)f);
                int32_t  T = StochRound((float)av * W, h);
                SplitOut(T, w, W, h >> 8, o);
            }
        }
    }

#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        for (int x = 0; x < FIELD_W; x++) {
            int c  = y * FIELD_W + x;
            int ce = y * FIELD_W + (x == FIELD_W - 1 ? 0 : x + 1);
            int cw = y * FIELD_W + (x == 0 ? FIELD_W - 1 : x - 1);
            for (int f = 0; f < FIELD_COUNT; f++) {
                const int32_t *o = e->out[f];
                int32_t in = o[ce * 4 + DIR_W] + o[cw * 4 + DIR_E];
                if (y > 0)           in += o[(c - FIELD_W) * 4 + DIR_S];
                if (y < FIELD_H - 1) in += o[(c + FIELD_W) * 4 + DIR_N];
                const int32_t *m = &o[c * 4];
                e->field[f][c] += in - (m[0] + m[1] + m[2] + m[3]);
            }
        }
    }
}

/* ── Reactions + statistics ──────────────────────────────────── */

void EnvReact(Env *e, uint32_t tick) {
    assert(e != NULL);
    float perTick[RX_COUNT];
    for (int r = 0; r < RX_COUNT; r++) {
        const EnvReaction *rx = &e->p.reactions[r];
        float m = rx->source == RATE_LIGHT ? e->p.lightIntensity * e->cyc.day
                : rx->source == RATE_VENT  ? e->p.ventIntensity * e->cyc.vent : 1.0f;
        /* decay (energy < 0) is scaled per tile by the local temperature below */
        perTick[r] = rx->rate * m * FIXED_DT;
    }
    int y;

#pragma omp parallel for schedule(static)
    for (y = 0; y < FIELD_H; y++) {
        int64_t *rs = &e->rowStats[y * STATS_STRIDE];
        for (int i = 0; i < STATS_STRIDE; i++) rs[i] = 0;

        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            int32_t v[FIELD_COUNT];
            for (int f = 0; f < FIELD_COUNT; f++) v[f] = e->field[f][c];
            const float heat = EnvHeat(e, c);   /* hydrolysis is faster where hot */

            for (int r = 0; r < RX_COUNT; r++) {
                const EnvReaction *rx = &e->p.reactions[r];
                float p = perTick[r];
                if (rx->source == RATE_LIGHT)     p *= e->light[c];
                else if (rx->source == RATE_VENT) p *= e->vent[c];
                if (rx->energy < 0) p *= heat;
                if (p <= 0.0f || v[rx->from] <= 0) continue;
                if (p > 1.0f) p = 1.0f;
                int32_t amt = StochRound((float)v[rx->from] * p,
                                         Hash32((uint32_t)c, tick, 100u + (uint32_t)r));
                if (amt > v[rx->from]) amt = v[rx->from];
                v[rx->from] -= amt;
                v[rx->to]   += amt;
                if (rx->energy > 0)      rs[FIELD_COUNT]     += amt;
                else if (rx->energy < 0) rs[FIELD_COUNT + 1] += amt;
            }
            for (int f = 0; f < FIELD_COUNT; f++) {
                e->field[f][c] = v[f];
                rs[f] += v[f];
            }
        }
    }

    /* Serial reduction in fixed row order: deterministic */
    for (int f = 0; f < FIELD_COUNT; f++) e->total[f] = 0;
    e->energyIn = e->energyOut = 0;
    for (int yy = 0; yy < FIELD_H; yy++) {
        const int64_t *rs = &e->rowStats[yy * STATS_STRIDE];
        for (int f = 0; f < FIELD_COUNT; f++) e->total[f] += rs[f];
        e->energyIn  += rs[FIELD_COUNT];
        e->energyOut += rs[FIELD_COUNT + 1];
    }
}
