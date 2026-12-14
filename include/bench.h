#pragma once

#include <stdint.h>

/* Headless benchmark parameters */
typedef struct {
    int      ticks;     /* measured ticks */
    int      warmup;    /* unmeasured ticks before measuring */
    int      threads;   /* 0 = OpenMP default */
    int      chainCap;  /* chain capacity */
    int      vesCap;    /* vesicle capacity */
    uint64_t seed;
    int      report;    /* print a progress line every N ticks (0 = off) */
    const char *preset; /* preset file applied before `sets` (NULL = none) */
    const char **sets;  /* "name=value" parameter overrides (ParamSet) */
    int      setCount;
    int      protocells;     /* seed this many protocells at start (0 = none) */
    const char *protoSeq;    /* their sequence (NULL = replicase+synthase+stabilizer) */
} BenchArgs;

/* Run the simulation without a window, print ms/tick per phase and the
   matter/energy balance. Returns 0 on success, 1 on OOM, 3 if matter
   conservation was violated. */
int BenchRun(const BenchArgs *a);
