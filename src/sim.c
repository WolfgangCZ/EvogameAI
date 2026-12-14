#include "sim.h"
#include "timer.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ── Named parameters ────────────────────────────────────────── */
/* One table for every float parameter that experiments may override.
   offsetof() with a nested member keeps it free of per-field setter code. */
typedef struct { const char *name; size_t offset; } ParamDef;

#define SP(name, member) { name, offsetof(Simulation, member) }
static const ParamDef s_params[] = {
    SP("light",      env.p.lightIntensity),
    SP("vents",      env.p.ventIntensity),
    SP("current",    env.p.currentStrength),
    SP("diffN",      env.p.diffusion[FIELD_N]),
    SP("diffM",      env.p.diffusion[FIELD_M]),
    SP("diffL",      env.p.diffusion[FIELD_L]),
    SP("form",       chains.p.polyRate),
    SP("grow",       chains.p.elongRate),
    SP("break",      chains.p.breakRate),
    SP("uvBreak",    chains.p.lightBreak),
    SP("fray",       chains.p.fray),
    SP("copy",       chains.p.copyRate),
    SP("selfCopy",   chains.p.selfCopy),
    SP("mutation",   chains.p.mutation),
    SP("synth",      chains.p.synthRate),
    SP("stabilizer", chains.p.stabilizer),
    SP("tagLen",     chains.p.tagLen),
    SP("tagMiss",    chains.p.tagMiss),
    SP("jiggle",     chains.p.jiggle),
    SP("sink",       chains.p.sink),
};
#undef SP
#define PARAM_COUNT ((int)(sizeof(s_params) / sizeof(s_params[0])))

bool SimSetParam(Simulation *s, const char *assignment) {
    const char *eq = strchr(assignment, '=');
    if (!eq) return false;
    size_t n = (size_t)(eq - assignment);
    for (int i = 0; i < PARAM_COUNT; i++) {
        if (strlen(s_params[i].name) == n && strncmp(s_params[i].name, assignment, n) == 0) {
            char *end;
            float v = strtof(eq + 1, &end);
            if (end == eq + 1 || *end != '\0') return false;
            *(float *)((char *)s + s_params[i].offset) = v;
            return true;
        }
    }
    return false;
}

void SimPrintParams(const Simulation *s, FILE *out) {
    for (int i = 0; i < PARAM_COUNT; i++)
        fprintf(out, "%s%s=%g", i ? " " : "", s_params[i].name,
                *(const float *)((const char *)s + s_params[i].offset));
    fprintf(out, "\n");
}
