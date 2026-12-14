#include "simulation.h"
#include "timer.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef _OPENMP
#include <omp.h>
#endif

#define TWO_PI (2.0f * TRAIT_PI)

/* Wrap a coordinate into [0, dim). Moves per tick are tiny, so one step suffices;
   the final guard catches float rounding to exactly dim. */
static inline float WrapCoord(float v, float dim) {
    if (v < 0.0f)  v += dim;
    if (v >= dim)  v -= dim;
    if (v < 0.0f || v >= dim) v = 0.0f;
    return v;
}

static int SimSpawn(Simulation *s, float x, float y, const Genome *g, float energy);

/* ── Allocation ──────────────────────────────────────────────── */

void SimConfigDefault(SimConfig *c) {
    assert(c != NULL);
    c->creatureCap      = DEFAULT_CREATURE_CAP;
    c->foodCap          = DEFAULT_FOOD_CAP;
    c->initialCreatures = INITIAL_CREATURES;
    c->initialFood      = FOOD_TARGET;
    c->seed             = 42;
}

Simulation *SimulationCreate(const SimConfig *cfg) {
    assert(cfg != NULL && cfg->creatureCap > 0 && cfg->foodCap > 0);
    Simulation *s = calloc(1, sizeof(Simulation));
    if (!s) return NULL;

    size_t n = (size_t)cfg->creatureCap;
    s->capacity = cfg->creatureCap;

    float **floats[] = {
        &s->px, &s->py, &s->vx, &s->vy, &s->facing, &s->dirX, &s->dirY,
        &s->energy, &s->maxEnergy, &s->age, &s->lifespan, &s->cooldown,
        &s->speed, &s->vision, &s->cosHalf, &s->size, &s->baseDrain, &s->moveDrainK
    };
    bool ok = true;
    for (size_t k = 0; k < sizeof(floats) / sizeof(floats[0]); k++) {
        *floats[k] = malloc(sizeof(float) * n);
        ok = ok && *floats[k];
    }
    s->out         = malloc(sizeof(float) * n * NN_OUTPUTS);
    s->gslot       = malloc(sizeof(int) * n);
    s->brain       = malloc(sizeof(Brain) * n);
    s->genome      = malloc(sizeof(Genome) * n);
    s->slotId      = malloc(sizeof(int) * n);
    s->slotToIndex = malloc(sizeof(int) * n);
    s->freeSlots   = malloc(sizeof(int) * n);
    ok = ok && s->out && s->gslot && s->brain && s->genome &&
         s->slotId && s->slotToIndex && s->freeSlots;

    RngSeed(&s->rng, cfg->seed);
    ok = ok && GridAlloc(&s->crGrid, cfg->creatureCap);
    ok = ok && WorldCreate(&s->world, cfg->foodCap, cfg->initialFood, &s->rng);
    if (!ok) {
        SimulationDestroy(s);
        return NULL;
    }

    /* All slots free; pop order 0,1,2... */
    s->freeTop = cfg->creatureCap;
    for (int i = 0; i < cfg->creatureCap; i++) {
        s->freeSlots[i]   = cfg->creatureCap - 1 - i;
        s->slotToIndex[i] = -1;
        s->slotId[i]      = -1;
    }
    s->inspectSlot = -1;

    for (int i = 0; i < cfg->initialCreatures && i < cfg->creatureCap; i++) {
        Genome g;
        GenomeRandom(&g, &s->rng);
        float x = RngRange(&s->rng, 0.0f, (float)WORLD_WIDTH);
        float y = RngRange(&s->rng, 0.0f, (float)WORLD_HEIGHT);
        SimSpawn(s, x, y, &g, -1.0f);
    }
    return s;
}

void SimulationDestroy(Simulation *s) {
    if (!s) return;
    free(s->px); free(s->py); free(s->vx); free(s->vy); free(s->facing);
    free(s->dirX); free(s->dirY); free(s->energy); free(s->maxEnergy);
    free(s->age); free(s->lifespan); free(s->cooldown); free(s->speed);
    free(s->vision); free(s->cosHalf); free(s->size); free(s->baseDrain);
    free(s->moveDrainK); free(s->out); free(s->gslot); free(s->brain);
    free(s->genome); free(s->slotId); free(s->slotToIndex); free(s->freeSlots);
    GridFree(&s->crGrid);
    WorldDestroy(&s->world);
    free(s);
}

/* ── Creature lifecycle ──────────────────────────────────────── */

/* Append a creature with a copy of genome g. energy < 0 means "full".
   Returns its index, or -1 if at capacity. O(1). */
static int SimSpawn(Simulation *s, float x, float y, const Genome *g, float energy) {
    if (s->count >= s->capacity || s->freeTop == 0) return -1;

    int slot = s->freeSlots[--s->freeTop];
    int i    = s->count++;

    s->genome[slot]      = *g;
    s->slotId[slot]      = s->nextId++;
    s->slotToIndex[slot] = i;
    s->gslot[i]          = slot;
    BrainCompile(g, &s->brain[i]);

    float sizeRatio = g->size / CREATURE_SIZE;
    float sizeW     = sizeRatio * sizeRatio;
    float maxE      = CREATURE_MAX_ENERGY * sizeW;
    float facing    = RngRange(&s->rng, -TRAIT_PI, TRAIT_PI);

    s->px[i] = WrapCoord(x, (float)WORLD_WIDTH);
    s->py[i] = WrapCoord(y, (float)WORLD_HEIGHT);
    s->vx[i] = 0.0f;
    s->vy[i] = 0.0f;
    s->facing[i]     = facing;
    s->dirX[i]       = cosf(facing);
    s->dirY[i]       = sinf(facing);
    s->maxEnergy[i]  = maxE;
    s->energy[i]     = (energy < 0.0f || energy > maxE) ? maxE : energy;
    s->age[i]        = 0.0f;
    s->lifespan[i]   = g->lifespan;
    s->cooldown[i]   = 0.0f;
    s->speed[i]      = g->speed;
    s->vision[i]     = g->vision;
    s->cosHalf[i]    = cosf(g->visionAngle);
    s->size[i]       = g->size;
    s->baseDrain[i]  = g->metabolism * sizeW
                     + g->vision * g->vision * g->visionAngle * VISION_COST_SCALE;
    s->moveDrainK[i] = MOVE_COST_SCALE * sizeW;
    for (int o = 0; o < NN_OUTPUTS; o++) s->out[i * NN_OUTPUTS + o] = 0.0f;
    return i;
}

/* Remove creature i by moving the last creature into its place. O(1). */
static void SimRemove(Simulation *s, int i) {
    int slot = s->gslot[i];
    s->slotToIndex[slot] = -1;
    s->slotId[slot]      = -1;
    s->freeSlots[s->freeTop++] = slot;

    int last = --s->count;
    if (i == last) return;

#define MOVE(arr) s->arr[i] = s->arr[last]
    MOVE(px); MOVE(py); MOVE(vx); MOVE(vy); MOVE(facing); MOVE(dirX); MOVE(dirY);
    MOVE(energy); MOVE(maxEnergy); MOVE(age); MOVE(lifespan); MOVE(cooldown);
    MOVE(speed); MOVE(vision); MOVE(cosHalf); MOVE(size); MOVE(baseDrain);
    MOVE(moveDrainK); MOVE(gslot); MOVE(brain);
#undef MOVE
    for (int o = 0; o < NN_OUTPUTS; o++)
        s->out[i * NN_OUTPUTS + o] = s->out[last * NN_OUTPUTS + o];
    s->slotToIndex[s->gslot[i]] = i;
}

/* ── Tick phases ─────────────────────────────────────────────── */

/* Fill NN inputs for creature i from the grids. Read-only: safe to run in parallel. */
static inline void Sense(const Simulation *s, int i, float in[NN_INPUTS]) {
    float x = s->px[i], y = s->py[i];
    float fx = s->dirX[i], fy = s->dirY[i];
    float vis = s->vision[i], ch = s->cosHalf[i];

    /* Food: distance + sin/cos of relative angle (cross/dot, no trig) */
    GridHit f = GridNearestInCone(&s->world.grid, x, y, fx, fy, vis, ch, -1);
    if (f.found) {
        float d = sqrtf(f.distSq);
        float invD = d > 0.0f ? 1.0f / d : 0.0f;
        in[0] = d / vis;
        in[1] = d > 0.0f ? (fx * f.dy - fy * f.dx) * invD : 0.0f;
        in[2] = d > 0.0f ? (fx * f.dx + fy * f.dy) * invD : 1.0f;
    } else {
        in[0] = 1.0f; in[1] = 0.0f; in[2] = 0.0f;
    }

    /* Nearest other creature */
    GridHit c = GridNearestInCone(&s->crGrid, x, y, fx, fy, vis, ch, i);
    if (c.found) {
        float d = sqrtf(c.distSq);
        in[3] = d / vis;
        in[4] = d > 0.0f ? (fx * c.dy - fy * c.dx) / d : 0.0f;
    } else {
        in[3] = 1.0f; in[4] = 0.0f;
    }

    in[5] = s->energy[i] / s->maxEnergy[i];
    in[6] = 1.0f;
}

static void PhaseSenseThink(Simulation *s) {
    const int n = s->count;
    const int inspect = s->inspectSlot;
    int i;   /* declared outside: MSVC's OpenMP 2.0 rejects `for (int i ...)` in C */

#pragma omp parallel for schedule(dynamic, 128) if (n > 512)
    for (i = 0; i < n; i++) {
        float in[NN_INPUTS];
        float vals[NN_NODE_COUNT];
        Sense(s, i, in);
        BrainEval(&s->brain[i], in, vals);
        float *o = &s->out[i * NN_OUTPUTS];
        o[0] = vals[NN_NODE_OUT_BASE + 0];
        o[1] = vals[NN_NODE_OUT_BASE + 1];
        o[2] = vals[NN_NODE_OUT_BASE + 2];
        if (s->gslot[i] == inspect) memcpy(s->inspectVals, vals, sizeof(vals));
    }
}

static void PhasePhysics(Simulation *s) {
    const float dt = FIXED_DT;
    const int   n  = s->count;
    for (int i = 0; i < n; i++) {
        float thrust = s->out[i * NN_OUTPUTS + 0];
        float turn   = s->out[i * NN_OUTPUTS + 1];

        float f = s->facing[i] + turn * CREATURE_TURN_RATE * dt;
        if (f >  TRAIT_PI) f -= TWO_PI;
        if (f < -TRAIT_PI) f += TWO_PI;
        float cx = cosf(f), sy = sinf(f);
        s->facing[i] = f;
        s->dirX[i]   = cx;
        s->dirY[i]   = sy;

        float sp = s->speed[i];
        float a  = thrust * sp * dt * CREATURE_ACCEL;
        float vx = s->vx[i] + cx * a;
        float vy = s->vy[i] + sy * a;
        float v2 = vx * vx + vy * vy;
        float vlen;
        if (v2 > sp * sp) {
            float k = sp / sqrtf(v2);
            vx *= k; vy *= k;
            vlen = sp;
        } else {
            vlen = sqrtf(v2);
        }
        s->vx[i] = vx;
        s->vy[i] = vy;
        s->px[i] = WrapCoord(s->px[i] + vx * dt, (float)WORLD_WIDTH);
        s->py[i] = WrapCoord(s->py[i] + vy * dt, (float)WORLD_HEIGHT);

        float cd = s->cooldown[i] - dt;
        s->cooldown[i] = cd > 0.0f ? cd : 0.0f;

        s->energy[i] -= (s->baseDrain[i] + s->moveDrainK[i] * vlen) * dt;
        s->age[i]    += dt;
    }
}

/* Each creature eats at most one food item within reach per tick. */
static void PhaseEat(Simulation *s) {
    World      *w = &s->world;
    const Grid *g = &w->grid;
    const int   n = s->count;

    for (int i = 0; i < n; i++) {
        float x = s->px[i], y = s->py[i];
        float r = s->size[i] + FOOD_SIZE;
        float r2 = r * r;
        /* Only the cells the eat circle overlaps (usually just one).
           floorf handles x - r < 0 correctly (→ column -1, wrapped below). */
        const float inv = 1.0f / GRID_CELL_SIZE;
        int c0 = (int)floorf((x - r) * inv), c1 = (int)floorf((x + r) * inv);
        int r0 = (int)floorf((y - r) * inv), r1 = (int)floorf((y + r) * inv);

        for (int ur = r0; ur <= r1; ur++) {
            int row = ur;
            float sy = 0.0f;
            if (row < 0)               { row += GRID_ROWS; sy = -(float)WORLD_HEIGHT; }
            else if (row >= GRID_ROWS) { row -= GRID_ROWS; sy =  (float)WORLD_HEIGHT; }
            for (int uc = c0; uc <= c1; uc++) {
                int col = uc;
                float sx = 0.0f;
                if (col < 0)               { col += GRID_COLS; sx = -(float)WORLD_WIDTH; }
                else if (col >= GRID_COLS) { col -= GRID_COLS; sx =  (float)WORLD_WIDTH; }
                int c = row * GRID_COLS + col;
                for (int k = g->cellStart[c]; k < g->cellStart[c + 1]; k++) {
                    float dx = g->x[k] + sx - x;
                    float dy = g->y[k] + sy - y;
                    if (dx * dx + dy * dy >= r2) continue;
                    int fi = g->idx[k];
                    if (w->eaten[fi]) continue;
                    w->eaten[fi] = 1;
                    float e = s->energy[i] + FOOD_NUTRITION;
                    s->energy[i] = e < s->maxEnergy[i] ? e : s->maxEnergy[i];
                    goto ate;
                }
            }
        }
    ate:;
    }
    WorldCompactFood(w);
}

static void PhaseLife(Simulation *s, const SimSettings *st) {
    /* Deaths: iterate backwards so swapped-in creatures were already checked. */
    for (int i = s->count - 1; i >= 0; i--) {
        if (s->energy[i] <= 0.0f || s->age[i] > s->lifespan[i]) {
            SimRemove(s, i);
            s->totalDeaths++;
        }
    }

    /* Births: children are appended past n0 and don't reproduce this tick. */
    const int n0 = s->count;
    for (int i = 0; i < n0; i++) {
        if (s->cooldown[i] > 0.0f) continue;
        if (s->out[i * NN_OUTPUTS + 2] <= REPRODUCE_NN_THRESHOLD) continue;
        if (s->energy[i] < REPRODUCE_MIN_ENERGY) continue;
        if (s->count >= s->capacity) break;

        const Genome *pg = &s->genome[s->gslot[i]];
        Genome child;
        GenomeMutate(pg, &child, pg->mutationRate * st->mutRateMult, &s->rng);

        float x = s->px[i] + RngRange(&s->rng, -REPRODUCE_SPAWN_OFFSET, REPRODUCE_SPAWN_OFFSET);
        float y = s->py[i] + RngRange(&s->rng, -REPRODUCE_SPAWN_OFFSET, REPRODUCE_SPAWN_OFFSET);
        float e = s->energy[i] * REPRODUCE_ENERGY_COST;
        if (SimSpawn(s, x, y, &child, e) < 0) break;

        s->energy[i]  -= e;
        s->cooldown[i] = REPRODUCE_COOLDOWN;
        s->totalBirths++;
    }

    /* Population floor */
    int floor = st->minPopulation < s->capacity ? st->minPopulation : s->capacity;
    while (s->count < floor) {
        Genome g;
        GenomeRandom(&g, &s->rng);
        float x = RngRange(&s->rng, 0.0f, (float)WORLD_WIDTH);
        float y = RngRange(&s->rng, 0.0f, (float)WORLD_HEIGHT);
        if (SimSpawn(s, x, y, &g, -1.0f) < 0) break;
    }

    /* History sample */
    if (s->tick % HISTORY_SAMPLE_TICKS == 0) {
        double sumSpeed = 0.0, sumMeta = 0.0;
        for (int i = 0; i < s->count; i++) {
            sumSpeed += s->speed[i];
            sumMeta  += s->genome[s->gslot[i]].metabolism;
        }
        float inv = s->count > 0 ? 1.0f / (float)s->count : 0.0f;
        HistoryRecord(&s->history, (float)s->count, (float)s->world.count,
                      (float)sumSpeed * inv, (float)sumMeta * inv);
    }
}

/* ── Public API ──────────────────────────────────────────────── */

void SimulationStep(Simulation *s, const SimSettings *st) {
    assert(s != NULL && st != NULL);
    double t0, t1;

    s->world.target    = st->foodTarget;
    s->world.spawnRate = st->foodSpawnRate;

    t0 = TimerNow();
    WorldSpawnFood(&s->world, FIXED_DT, &s->rng);
    t1 = TimerNow(); s->phaseSec[PHASE_FOOD] += t1 - t0; t0 = t1;

    WorldBuildGrid(&s->world);
    GridBuild(&s->crGrid, s->px, s->py, s->count);
    t1 = TimerNow(); s->phaseSec[PHASE_GRID] += t1 - t0; t0 = t1;

    PhaseSenseThink(s);
    t1 = TimerNow(); s->phaseSec[PHASE_SENSE] += t1 - t0; t0 = t1;

    PhasePhysics(s);
    t1 = TimerNow(); s->phaseSec[PHASE_PHYSICS] += t1 - t0; t0 = t1;

    PhaseEat(s);
    t1 = TimerNow(); s->phaseSec[PHASE_EAT] += t1 - t0; t0 = t1;

    PhaseLife(s, st);
    t1 = TimerNow(); s->phaseSec[PHASE_LIFE] += t1 - t0;

    s->tick++;
    s->phaseTicks++;
}

int SimulationPick(const Simulation *s, float x, float y, float maxDist) {
    int   best  = -1;
    float bestD = maxDist * maxDist;
    for (int i = 0; i < s->count; i++) {
        float dx = s->px[i] - x, dy = s->py[i] - y;
        float d2 = dx * dx + dy * dy;
        if (d2 < bestD) { bestD = d2; best = i; }
    }
    return best;
}

void SimulationResetProfile(Simulation *s) {
    for (int p = 0; p < PHASE_COUNT; p++) s->phaseSec[p] = 0.0;
    s->phaseTicks = 0;
}

const char *SimPhaseName(SimPhase p) {
    static const char *names[PHASE_COUNT] = { "food", "grid", "sense", "physics", "eat", "life" };
    return (p >= 0 && p < PHASE_COUNT) ? names[p] : "?";
}
