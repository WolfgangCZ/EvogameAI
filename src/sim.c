#include "sim.h"
#include "timer.h"

#include <assert.h>
#include <stdlib.h>

Simulation *SimCreate(uint64_t seed, int chainCapacity, int vesCapacity) {
    Simulation *s = calloc(1, sizeof(Simulation));
    if (!s) return NULL;
    if (!EnvCreate(&s->env, seed)) {
        free(s);
        return NULL;
    }
    if (!ChainSysCreate(&s->chains, chainCapacity, vesCapacity)) {
        EnvDestroy(&s->env);
        free(s);
        return NULL;
    }
    if (!VesSysCreate(&s->ves, vesCapacity)) {
        ChainSysDestroy(&s->chains);
        EnvDestroy(&s->env);
        free(s);
        return NULL;
    }
    return s;
}

void SimDestroy(Simulation *s) {
    if (!s) return;
    VesSysDestroy(&s->ves);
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
    VesSys *vs = &s->ves;
    double t0 = TimerNow(), t1;

    EnvCycleUpdate(e, tick);
    EnvTransport(e, tick);        PHASE_END(PHASE_TRANSPORT);
    EnvReact(e, tick);            PHASE_END(PHASE_REACT);
    VesMove(vs, e, tick);
    VesSort(vs);                  PHASE_END(PHASE_VES_MOVE);
    VesCollide(vs);               PHASE_END(PHASE_VES_COLLIDE);
    ChainMove(cs, e, vs, tick);   PHASE_END(PHASE_CH_MOVE);
    ChainSort(cs, vs);            PHASE_END(PHASE_CH_SORT);
    ChainReact(cs, vs, e, tick);  PHASE_END(PHASE_CH_REACT);
    VesCommit(vs, tick);          PHASE_END(PHASE_VES_COMMIT);
    ChainCommit(cs, vs, tick);
    VesStats(vs);                 PHASE_END(PHASE_CH_COMMIT);

    /* Field totals were computed before chain chemistry; apply its net change,
       then check conservation over fields + chains. */
    int64_t sum = cs->letters + vs->lipidTotal + vs->mTotal;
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
        v[HS_LIGASES]    = (float)(cs->withAbility[ABIL_LIGASE][0] + cs->withAbility[ABIL_LIGASE][1]);
        v[HS_PIGMENTS]   = (float)(cs->withAbility[ABIL_PIGMENT][0] + cs->withAbility[ABIL_PIGMENT][1]);
        v[HS_REP_EXACT]  = (float)cs->withAbility[ABIL_REPLICASE][1];
        v[HS_AVG_LEN]    = cs->count ? (float)cs->letters / (float)cs->count : 0.0f;
        v[HS_VESICLES]   = (float)vs->count;
        v[HS_ENCLOSED]   = (float)vs->enclosed;
        v[HS_VES_REP]    = (float)vs->withAbility[ABIL_REPLICASE][1];
        v[HS_VES_SYN]    = (float)vs->withAbility[ABIL_SYNTHASE][1];
        v[HS_VES_PIG]    = (float)vs->withAbility[ABIL_PIGMENT][1];
        v[HS_VES_DIV]    = (float)cs->ev.vesDivided / FIXED_DT;
        v[HS_VES_PN]     = vs->avgP[0];
        v[HS_VES_PM]     = vs->avgP[1];
        v[HS_VES_PL]     = vs->avgP[2];
        v[HS_CYC_DAY]    = e->cyc.day;
        v[HS_CYC_VENT]   = e->cyc.vent;
        v[HS_CYC_HEAT]   = e->cyc.heat;
        v[HS_CYC_CONC]   = e->cyc.conc;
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
        "transport", "react", "ves.move", "ves.collide", "ch.move", "ch.sort", "ch.react", "ves.commit", "ch.commit"
    };
    return (p >= 0 && p < PHASE_COUNT) ? names[p] : "?";
}

