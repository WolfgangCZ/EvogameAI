#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include "sim.h"

/* ── Parameter registry ──────────────────────────────────────── */
/* Every runtime-tunable float parameter, in one table. The UI draws its
   sliders from it, `--set name=value` and presets use it.
   Adding a parameter = add the struct field + one table row in params.c. */

typedef enum {
    PG_ENVIRONMENT = 0,   /* light, vents, current */
    PG_REACTIONS,         /* environmental reaction rates */
    PG_DIFFUSION,
    PG_CHAIN_LIFE,        /* formation, growth, breakage */
    PG_CHAIN_COPY,        /* replication */
    PG_CHAIN_OTHER,       /* synthase, movement */
    PG_VESICLE,           /* formation, membrane, division */
    PG_CYCLES,            /* day/night, vent pulses, temperature, wet/dry */
    PG_COUNT
} ParamGroup;

#define PARAM_LOG  1u     /* slider on a log10 scale */
#define PARAM_INT  2u     /* integer value stored as float */

typedef struct {
    const char *name;     /* key for --set and preset files */
    const char *label;    /* short UI label */
    ParamGroup  group;
    size_t      offset;   /* offsetof(Simulation, ...) */
    float       min, max; /* slider range */
    unsigned    flags;
} ParamDef;

int             ParamCount(void);
const ParamDef *ParamGet(int i);
const char     *ParamGroupName(ParamGroup g);

/* Pointer to the parameter's value inside `s`. */
float *ParamPtr(Simulation *s, const ParamDef *d);

/* Set from "name=value". Returns false for an unknown name or bad value. */
bool ParamSet(Simulation *s, const char *assignment);

/* Restore every parameter to its default. */
void ParamResetDefaults(Simulation *s);

/* All parameters as "name=value" on one line. */
void ParamPrint(const Simulation *s, FILE *out);

/* Preset file: one "name=value" per line, '#' comments. Unknown names are
   skipped (presets survive parameter renames). Save returns false on I/O
   error; Load returns the number of values applied, or -1 if unreadable. */
bool ParamSavePreset(const Simulation *s, const char *path);
int  ParamLoadPreset(Simulation *s, const char *path);
