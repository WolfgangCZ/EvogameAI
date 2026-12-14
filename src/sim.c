#include "sim.h"
#include "timer.h"

#include <assert.h>
#include <stdlib.h>

Simulation *SimCreate(uint64_t seed) {
    Simulation *s = calloc(1, sizeof(Simulation));
    if (!s) return NULL;
    if (!EnvCreate(&s->env, seed)) {
        free(s);
        return NULL;
    }
    return s;
}

void SimDestroy(Simulation *s) {
    if (!s) return;
    EnvDestroy(&s->env);
    free(s);
}

void SimStep(Simulation *s) {
    assert(s != NULL);
    uint32_t tick = (uint32_t)s->tick;
    double t0 = TimerNow(), t1;

    EnvTransport(&s->env, tick);
    t1 = TimerNow(); s->phaseSec[PHASE_TRANSPORT] += t1 - t0; t0 = t1;

    EnvReact(&s->env, tick);
    t1 = TimerNow(); s->phaseSec[PHASE_REACT] += t1 - t0;

    if (s->tick % HISTORY_SAMPLE_TICKS == 0) {
        float v[HS_COUNT];
        v[HS_NUTRIENT]   = (float)s->env.total[FIELD_N];
        v[HS_MONOMER]    = (float)s->env.total[FIELD_M];
        v[HS_LIPID]      = (float)s->env.total[FIELD_L];
        v[HS_ENERGY_IN]  = (float)s->env.energyIn  / FIXED_DT;
        v[HS_ENERGY_OUT] = (float)s->env.energyOut / FIXED_DT;
        HistoryRecord(&s->history, v, HS_COUNT);
    }

    s->tick++;
    s->phaseTicks++;
}

void SimResetProfile(Simulation *s) {
    for (int p = 0; p < PHASE_COUNT; p++) s->phaseSec[p] = 0.0;
    s->phaseTicks = 0;
}

const char *SimPhaseName(SimPhase p) {
    static const char *names[PHASE_COUNT] = { "transport", "react" };
    return (p >= 0 && p < PHASE_COUNT) ? names[p] : "?";
}
