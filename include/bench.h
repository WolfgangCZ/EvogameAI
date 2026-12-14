#pragma once

#include <stdint.h>

/* Headless benchmark parameters */
typedef struct {
    int      ticks;     /* measured ticks */
    int      warmup;    /* unmeasured ticks before measuring */
    int      threads;   /* 0 = OpenMP default */
    int      chainCap;  /* chain capacity */
    uint64_t seed;
} BenchArgs;

/* Run the simulation without a window, print ms/tick per phase and the
   matter/energy balance. Returns 0 on success, 1 on OOM, 3 if matter
   conservation was violated. */
int BenchRun(const BenchArgs *a);
