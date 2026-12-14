#include "world.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* Append one food item at a random position. O(1). */
static bool SpawnOne(World *w, Rng *rng) {
    if (w->count >= w->capacity) return false;
    int i = w->count++;
    w->x[i]     = RngRange(rng, 0.0f, (float)WORLD_WIDTH);
    w->y[i]     = RngRange(rng, 0.0f, (float)WORLD_HEIGHT);
    w->eaten[i] = 0;
    return true;
}

bool WorldCreate(World *w, int capacity, int initialFood, Rng *rng) {
    assert(w != NULL && capacity > 0 && rng != NULL);
    memset(w, 0, sizeof(*w));
    w->capacity  = capacity;
    w->target    = initialFood < capacity ? initialFood : capacity;
    w->spawnRate = FOOD_SPAWN_RATE;
    w->x     = malloc(sizeof(float) * (size_t)capacity);
    w->y     = malloc(sizeof(float) * (size_t)capacity);
    w->eaten = malloc((size_t)capacity);
    if (!w->x || !w->y || !w->eaten || !GridAlloc(&w->grid, capacity)) {
        WorldDestroy(w);
        return false;
    }
    for (int i = 0; i < w->target; i++) SpawnOne(w, rng);
    return true;
}

void WorldDestroy(World *w) {
    if (!w) return;
    free(w->x); free(w->y); free(w->eaten);
    GridFree(&w->grid);
    memset(w, 0, sizeof(*w));
}

void WorldSpawnFood(World *w, float dt, Rng *rng) {
    int target = w->target < w->capacity ? w->target : w->capacity;
    if (w->count >= target || w->spawnRate <= 0.0f) {
        w->spawnTimer = 0.0f;   /* don't accumulate while at cap */
        return;
    }
    w->spawnTimer += dt;
    float interval = 1.0f / w->spawnRate;
    while (w->spawnTimer >= interval && w->count < target) {
        SpawnOne(w, rng);
        w->spawnTimer -= interval;
    }
    if (w->count >= target) w->spawnTimer = 0.0f;
}

void WorldBuildGrid(World *w) {
    GridBuild(&w->grid, w->x, w->y, w->count);
}

void WorldCompactFood(World *w) {
    for (int i = w->count - 1; i >= 0; i--) {
        if (!w->eaten[i]) continue;
        int last = --w->count;
        w->x[i]     = w->x[last];
        w->y[i]     = w->y[last];
        w->eaten[i] = 0;          /* moved item is live (indices > i already checked) */
    }
}
