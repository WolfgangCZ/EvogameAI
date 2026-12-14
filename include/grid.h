#pragma once

#include <stdbool.h>
#include "config.h"

/* Uniform spatial grid over the toroidal world, rebuilt from scratch by a
   counting sort. Items of one cell are contiguous in x/y/idx, so neighbor
   queries stream through memory instead of chasing linked lists. */
typedef struct {
    int    capacity;    /* max items */
    int    count;       /* items in the last build */
    int   *cellStart;   /* GRID_CELL_COUNT + 1: items of cell c are [cellStart[c], cellStart[c+1]) */
    float *x, *y;       /* item positions, sorted by cell */
    int   *idx;         /* original item index, sorted by cell */
    int   *cellOfItem;  /* scratch: cell of each original item */
} Grid;

/* Allocate storage for up to `capacity` items. Returns false on OOM. */
bool GridAlloc(Grid *g, int capacity);

/* Free storage. Safe on a zeroed Grid. */
void GridFree(Grid *g);

/* Rebuild from n positions (n <= capacity). O(n + cells). */
void GridBuild(Grid *g, const float *px, const float *py, int n);

/* Grid column/row of a world coordinate, clamped to the valid range. */
static inline int GridCol(float x) {
    int c = (int)(x * (1.0f / GRID_CELL_SIZE));
    return c < 0 ? 0 : (c >= GRID_COLS ? GRID_COLS - 1 : c);
}
static inline int GridRow(float y) {
    int r = (int)(y * (1.0f / GRID_CELL_SIZE));
    return r < 0 ? 0 : (r >= GRID_ROWS ? GRID_ROWS - 1 : r);
}

/* Result of a nearest-in-cone query. */
typedef struct {
    int   found;   /* 0 if nothing within radius and cone */
    float distSq;  /* squared distance to the hit */
    float dx, dy;  /* toroidal offset from query point to the hit */
    int   item;    /* original item index of the hit */
} GridHit;

/* Nearest item within `radius` inside the view cone (unit direction fx,fy,
   half-angle with cosine cosHalf). `exclude` is an original item index to
   skip (-1 for none). Searches rings of cells outward and stops as soon as
   no closer item can exist. Uses no trigonometry. */
GridHit GridNearestInCone(const Grid *g, float x, float y, float fx, float fy,
                          float radius, float cosHalf, int exclude);
