#pragma once

#include <stdint.h>

/* Headless benchmark parameters */
typedef struct {
    int      creatures;   /* population held constant (capacity = floor = this) */
    int      food;        /* food capacity and target (kept topped up) */
    int      ticks;       /* measured ticks */
    int      warmup;      /* unmeasured ticks before measuring */
    int      threads;     /* 0 = OpenMP default */
    uint64_t seed;
} BenchArgs;

/* Run the simulation without a window and print ms/tick per phase.
   Returns 0 on success. */
int BenchRun(const BenchArgs *a);
