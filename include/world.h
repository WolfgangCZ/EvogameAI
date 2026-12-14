#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "grid.h"
#include "rng.h"

/* Food field. Live food is stored compactly in [0, count); eaten items are
   flagged during a tick and removed by WorldCompactFood (swap-remove). */
typedef struct {
    int      capacity;    /* max food items (allocation size) */
    int      count;       /* live food items */
    int      target;      /* runtime cap: spawn until count reaches this */
    float    spawnRate;   /* items per second */
    float    spawnTimer;
    float   *x, *y;       /* food positions */
    uint8_t *eaten;       /* eaten flag this tick */
    Grid     grid;        /* spatial index, rebuilt each tick */
} World;

/* Allocate food storage and seed `initialFood` items. Returns false on OOM. */
bool WorldCreate(World *w, int capacity, int initialFood, Rng *rng);

/* Free all storage. Safe on a zeroed World. */
void WorldDestroy(World *w);

/* Rate-limited food spawn for one tick of length dt, up to w->target. */
void WorldSpawnFood(World *w, float dt, Rng *rng);

/* Rebuild the food spatial grid from current positions. */
void WorldBuildGrid(World *w);

/* Remove all food flagged as eaten. */
void WorldCompactFood(World *w);
