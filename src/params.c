#include "params.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* offsetof() with a nested member designator keeps this table free of
   per-parameter setter code. */
#define P(name, label, group, member, mn, mx, fl) \
    { name, label, group, offsetof(Simulation, member), mn, mx, fl }

static const ParamDef s_params[] = {
    P("light",      "Light",      PG_ENVIRONMENT, env.p.lightIntensity,  0.0f, 3.0f,  0),
    P("vents",      "Vents",      PG_ENVIRONMENT, env.p.ventIntensity,   0.0f, 3.0f,  0),
    P("current",    "Current",    PG_ENVIRONMENT, env.p.currentStrength, 0.0f, 10.0f, 0),

    P("dayPeriod",  "Day len s",  PG_CYCLES, env.p.dayPeriod,  0.0f, 3600.0f, 0),
    P("dayAmp",     "Day amp",    PG_CYCLES, env.p.dayAmp,     0.0f, 3.0f,    0),
    P("ventPeriod", "Vent len s", PG_CYCLES, env.p.ventPeriod, 0.0f, 3600.0f, 0),
    P("ventAmp",    "Vent amp",   PG_CYCLES, env.p.ventAmp,    0.0f, 3.0f,    0),
    P("heatPeriod", "Heat len s", PG_CYCLES, env.p.heatPeriod, 0.0f, 3600.0f, 0),
    P("heatAmp",    "Heat amp",   PG_CYCLES, env.p.heatAmp,    0.0f, 1.0f,    0),
    P("wetPeriod",  "Dry len s",  PG_CYCLES, env.p.wetPeriod,  0.0f, 3600.0f, 0),
    P("wetAmp",     "Dry amp",    PG_CYCLES, env.p.wetAmp,     0.0f, 1.0f,    0),
    P("coolBase",   "Cool water", PG_CYCLES, env.p.coolBase,   0.0f, 2.0f,    0),
    P("ventHeat",   "Vent heat",  PG_CYCLES, env.p.ventHeat,   0.0f, 5.0f,    0),
    P("sunHeat",    "Sun heat",   PG_CYCLES, env.p.sunHeat,    0.0f, 2.0f,    0),

    P("rxLight",    "Light N>M",  PG_REACTIONS, env.p.reactions[RX_LIGHT_ACTIVATION].rate, 0.0f, 0.5f,  0),
    P("rxVentM",    "Vent N>M",   PG_REACTIONS, env.p.reactions[RX_VENT_MONOMER].rate,     0.0f, 3.0f,  0),
    P("rxVentL",    "Vent N>L",   PG_REACTIONS, env.p.reactions[RX_VENT_LIPID].rate,       0.0f, 1.0f,  0),
    P("rxDecayM",   "Decay M>N",  PG_REACTIONS, env.p.reactions[RX_MONOMER_DECAY].rate,    0.0f, 0.2f,  0),
    P("rxDecayL",   "Decay L>N",  PG_REACTIONS, env.p.reactions[RX_LIPID_DECAY].rate,      0.0f, 0.05f, 0),

    P("diffN",      "Diff N",     PG_DIFFUSION, env.p.diffusion[FIELD_N], 0.0f, 3.0f, 0),
    P("diffM",      "Diff M",     PG_DIFFUSION, env.p.diffusion[FIELD_M], 0.0f, 3.0f, 0),
    P("diffL",      "Diff L",     PG_DIFFUSION, env.p.diffusion[FIELD_L], 0.0f, 3.0f, 0),

    P("form",       "Form M^2",   PG_CHAIN_LIFE, chains.p.polyRate,   1e-9f, 1e-4f, PARAM_LOG),
    P("grow",       "Grow /M",    PG_CHAIN_LIFE, chains.p.elongRate,  1e-6f, 1e-2f, PARAM_LOG),
    P("break",      "Break",      PG_CHAIN_LIFE, chains.p.breakRate,  1e-4f, 1e-1f, PARAM_LOG),
    P("uvBreak",    "UV break",   PG_CHAIN_LIFE, chains.p.lightBreak, 0.0f,  10.0f, 0),
    P("fray",       "Fray",       PG_CHAIN_LIFE, chains.p.fray,       1e-4f, 1e-1f, PARAM_LOG),
    P("stabilizer", "Stabilizer", PG_CHAIN_LIFE, chains.p.stabilizer, 0.0f,  1.0f,  0),

    P("copy",       "Copy",       PG_CHAIN_COPY, chains.p.copyRate,  0.01f, 50.0f, PARAM_LOG),
    P("selfCopy",   "Self copy",  PG_CHAIN_COPY, chains.p.selfCopy,  0.0f,  1.0f,  0),
    P("complement", "Complement", PG_CHAIN_COPY, chains.p.complement, 0.0f, 1.0f,  PARAM_INT),
    P("melt",       "Melt /s",    PG_CHAIN_COPY, chains.p.melt,      1e-4f, 10.0f, PARAM_LOG),
    P("meltExp",    "Melt heat^", PG_CHAIN_COPY, chains.p.meltExp,   0.0f,  20.0f, 0),
    P("mutation",   "Mutation",   PG_CHAIN_COPY, chains.p.mutation,  1e-4f, 0.3f,  PARAM_LOG),
    P("tagLen",     "Tag len",    PG_CHAIN_COPY, chains.p.tagLen,    0.0f,  6.0f,  PARAM_INT),
    P("tagMiss",    "Tag miss",   PG_CHAIN_COPY, chains.p.tagMiss,   1e-3f, 1.0f,  PARAM_LOG),

    P("synth",      "Synthase",   PG_CHAIN_OTHER, chains.p.synthRate, 0.01f, 20.0f, PARAM_LOG),
    P("ligase",     "Ligase",     PG_CHAIN_OTHER, chains.p.ligase,    0.0f,  20.0f, 0),
    P("thermo",     "Thermophor.",PG_CHAIN_OTHER, chains.p.thermo,    0.0f,  5.0f,  0),
    P("jiggle",     "Jiggle",     PG_CHAIN_OTHER, chains.p.jiggle,    0.0f,  3.0f,  0),
    P("sink",       "Sink",       PG_CHAIN_OTHER, chains.p.sink,      -1.0f, 1.0f,  0),

    P("vesFormL",   "Form at L",  PG_VESICLE, ves.p.formL,     1.0f,  400.0f, PARAM_LOG),
    P("vesForm",    "Form rate",  PG_VESICLE, ves.p.formRate,  1e-4f, 1.0f,   PARAM_LOG),
    P("vesLipid",   "Size L",     PG_VESICLE, ves.p.formLipid, 4.0f,  200.0f, PARAM_LOG),
    P("vesCapture", "Capture",    PG_VESICLE, ves.p.capture,   0.0f,  1.0f,   0),
    P("vesUptake",  "L uptake",   PG_VESICLE, ves.p.uptake,    1e-4f, 1.0f,   PARAM_LOG),
    P("vesOsmotic", "Osmotic K",  PG_VESICLE, ves.p.osmotic,   0.0f,  50.0f,  0),
    P("vesLeakLen", "Leak len",   PG_VESICLE, ves.p.leakLen,   0.0f,  20.0f,  0),
    P("vesLeak",    "Leak rate",  PG_VESICLE, ves.p.leak,      1e-3f, 10.0f,  PARAM_LOG),
    P("vesPerm",    "M perm",     PG_VESICLE, ves.p.perm,      1e-3f, 10.0f,  PARAM_LOG),
    P("vesPermN",   "N perm",     PG_VESICLE, ves.p.permN,     1e-3f, 10.0f,  PARAM_LOG),
    P("vesPermSpread","Perm spread",PG_VESICLE, ves.p.permSpread, 1.0f, 10.0f, PARAM_LOG),
    P("vesPermDrift","Perm drift", PG_VESICLE, ves.p.permDrift, 0.0f,  1.0f,   0),
    P("vesPermCost","Perm cost",  PG_VESICLE, ves.p.permCost,  0.0f,  3.0f,   0),
    P("vesDecay",   "Mem decay",  PG_VESICLE, ves.p.decay,     1e-4f, 0.1f,   PARAM_LOG),
    P("vesDivide",  "Divide at",  PG_VESICLE, ves.p.divide,    1.2f,  6.0f,   0),
    P("vesBurst",   "Burst at",   PG_VESICLE, ves.p.burst,     0.05f, 0.95f,  0),
    P("vesShield",  "Break inside",PG_VESICLE, ves.p.shield,   0.0f,  1.0f,   0),
    P("vesJiggle",  "Ves jiggle", PG_VESICLE, ves.p.jiggle,    0.0f,  2.0f,   0),
};
#undef P
#define PARAM_COUNT ((int)(sizeof(s_params) / sizeof(s_params[0])))

int ParamCount(void) { return PARAM_COUNT; }

const ParamDef *ParamGet(int i) {
    return (i >= 0 && i < PARAM_COUNT) ? &s_params[i] : NULL;
}

const char *ParamGroupName(ParamGroup g) {
    static const char *n[PG_COUNT] = {
        "Environment", "Reactions", "Diffusion", "Chain lifetime", "Replication", "Chain other", "Vesicles", "Cycles"
    };
    return (g >= 0 && g < PG_COUNT) ? n[g] : "?";
}

float *ParamPtr(Simulation *s, const ParamDef *d) {
    assert(s != NULL && d != NULL);
    return (float *)((char *)s + d->offset);
}

static const ParamDef *FindParam(const char *name, size_t n) {
    for (int i = 0; i < PARAM_COUNT; i++)
        if (strlen(s_params[i].name) == n && strncmp(s_params[i].name, name, n) == 0)
            return &s_params[i];
    return NULL;
}

bool ParamSet(Simulation *s, const char *assignment) {
    const char *eq = strchr(assignment, '=');
    if (!eq) return false;
    const ParamDef *d = FindParam(assignment, (size_t)(eq - assignment));
    if (!d) return false;
    char *end;
    float v = strtof(eq + 1, &end);
    if (end == eq + 1) return false;
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') end++;
    if (*end != '\0') return false;
    *ParamPtr(s, d) = v;
    return true;
}

void ParamResetDefaults(Simulation *s) {
    EnvParamsDefault(&s->env.p);
    ChainParamsDefault(&s->chains.p);
    VesParamsDefault(&s->ves.p);
}

void ParamPrint(const Simulation *s, FILE *out) {
    for (int i = 0; i < PARAM_COUNT; i++)
        fprintf(out, "%s%s=%g", i ? " " : "", s_params[i].name,
                *(const float *)((const char *)s + s_params[i].offset));
    fprintf(out, "\n");
}

bool ParamSavePreset(const Simulation *s, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return false;
    fprintf(f, "# Primordial Soup parameter preset (name=value)\n");
    for (int i = 0; i < PARAM_COUNT; i++)
        fprintf(f, "%s=%.9g\n", s_params[i].name,
                *(const float *)((const char *)s + s_params[i].offset));
    bool ok = ferror(f) == 0;
    return fclose(f) == 0 && ok;
}

int ParamLoadPreset(Simulation *s, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[256];
    int applied = 0;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (ParamSet(s, line)) applied++;
    }
    fclose(f);
    return applied;
}
