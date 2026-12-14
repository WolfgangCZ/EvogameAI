#pragma once

#include <stdint.h>

/* Small, fast, explicit-state PRNG (splitmix64).
   Each owner (simulation, future worker threads) keeps its own Rng,
   so there is no hidden global state in hot paths. */
typedef struct {
    uint64_t state;
} Rng;

/* Seed the generator. Any seed (including 0) is valid. */
static inline void RngSeed(Rng *r, uint64_t seed) {
    r->state = seed ^ 0x9E3779B97F4A7C15ull;
}

/* Next 32 random bits. */
static inline uint32_t RngU32(Rng *r) {
    uint64_t z = (r->state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return (uint32_t)((z ^ (z >> 31)) >> 32);
}

/* Uniform float in [0, 1). */
static inline float RngFloat(Rng *r) {
    return (float)(RngU32(r) >> 8) * (1.0f / 16777216.0f);
}

/* Uniform float in [lo, hi). */
static inline float RngRange(Rng *r, float lo, float hi) {
    return lo + (hi - lo) * RngFloat(r);
}

/* Uniform int in [lo, hi] (inclusive). Requires hi >= lo. */
static inline int RngInt(Rng *r, int lo, int hi) {
    uint64_t span = (uint64_t)(hi - lo) + 1u;
    return lo + (int)(((uint64_t)RngU32(r) * span) >> 32);
}

/* ── Counter-based randomness ─────────────────────────────────── */
/* A pure function of its inputs: the same (a,b,c) always gives the same bits.
   Used in parallel per-tile passes (key = tile, tick, salt): no shared state,
   deterministic regardless of thread count. */
static inline uint32_t Hash32(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 0x9E3779B1u;
    h ^= (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

/* Stochastic rounding of x >= 0: floor(x) + 1 with probability frac(x).
   `bits` is a random 32-bit value (e.g. from Hash32). Exact on average. */
static inline int32_t StochRound(float x, uint32_t bits) {
    int32_t whole = (int32_t)x;
    float   frac  = x - (float)whole;
    return whole + ((float)(bits >> 8) * (1.0f / 16777216.0f) < frac ? 1 : 0);
}
