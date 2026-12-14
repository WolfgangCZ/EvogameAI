#include "sim.h"
#include "timer.h"

#include <assert.h>
#include <stdlib.h>

Simulation *SimCreate(uint64_t seed, int chainCapacity) {
    Simulation *s = calloc(1, sizeof(Simulation));
    if (!s) return NULL;
    if (!EnvCreate(&s->env, seed)) {
        free(s);
        return NULL;
    }
    if (!ChainSysCreate(&s->chains, chainCapacity)) {
        EnvDestroy(&s->env);
        free(s);
        return NULL;
    }
    return s;
}

void SimDestroy(Simulation *s) {
    if (!s) return;
    ChainSysDestroy(&s->chains);
    EnvDestroy(&s->env);
    free(s);
}

#define PHASE_END(ph) do { t1 = TimerNow(); s->phaseSec[ph] += t1 - t0; t0 = t1; } while (0)

void SimStep(Simulation *s) {
    assert(s != NULL);
    uint32_t tick = (uint32_t)s->tick;
    Env *e = &s->env;
    ChainSys *cs = &s->chains;
    double t0 = TimerNow(), t1;

    EnvTransport(e, tick);        PHASE_END(PHASE_TRANSPORT);
    EnvReact(e, tick);            PHASE_END(PHASE_REACT);
    ChainMove(cs, e, tick);       PHASE_END(PHASE_CH_MOVE);
    ChainSort(cs);                PHASE_END(PHASE_CH_SORT);
    ChainReact(cs, e, tick);      PHASE_END(PHASE_CH_REACT);
    ChainCommit(cs, e, tick);     PHASE_END(PHASE_CH_COMMIT);

    /* Field totals were computed before chain chemistry; apply its net change,
       then check conservation over fields + chains. */
    int64_t sum = cs->letters;
    for (int f = 0; f < FIELD_COUNT; f++) {
        e->total[f] += cs->fieldDelta[f];
        sum += e->total[f];
    }
    s->matterError = sum - e->initialMatter;

    if (s->tick % HISTORY_SAMPLE_TICKS == 0) {
        float v[HS_COUNT];
        v[HS_NUTRIENT]   = (float)e->total[FIELD_N];
        v[HS_MONOMER]    = (float)e->total[FIELD_M];
        v[HS_LIPID]      = (float)e->total[FIELD_L];
        v[HS_ENERGY_IN]  = (float)e->energyIn  / FIXED_DT;
        v[HS_ENERGY_OUT] = (float)e->energyOut / FIXED_DT;
        v[HS_CHAINS]     = (float)cs->count;
        v[HS_LETTERS]    = (float)cs->letters;
        v[HS_REPLICASES] = (float)(cs->withAbility[ABIL_REPLICASE][0] + cs->withAbility[ABIL_REPLICASE][1]);
        v[HS_COPY_REP]   = (float)cs->ev.copiesReplicase / FIXED_DT;
        v[HS_COPY_OTHER] = (float)cs->ev.copiesOther / FIXED_DT;
        v[HS_SYNTHASES]  = (float)(cs->withAbility[ABIL_SYNTHASE][0] + cs->withAbility[ABIL_SYNTHASE][1]);
        v[HS_STABILIZERS]= (float)(cs->withAbility[ABIL_STABILIZER][0] + cs->withAbility[ABIL_STABILIZER][1]);
        v[HS_REP_EXACT]  = (float)cs->withAbility[ABIL_REPLICASE][1];
        v[HS_AVG_LEN]    = cs->count ? (float)cs->letters / (float)cs->count : 0.0f;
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
    static const char *names[PHASE_COUNT] = {
        "transport", "react", "ch.move", "ch.sort", "ch.react", "ch.commit"
    };
    return (p >= 0 && p < PHASE_COUNT) ? names[p] : "?";
}

