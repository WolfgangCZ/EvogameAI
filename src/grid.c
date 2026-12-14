#include "grid.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(WORLD_WIDTH  % GRID_CELL_SIZE == 0, "cell size must divide world width");
_Static_assert(WORLD_HEIGHT % GRID_CELL_SIZE == 0, "cell size must divide world height");
_Static_assert(GRID_CELL_SIZE > TRAIT_SIZE_MAX + FOOD_SIZE, "eat radius must fit 3x3 cells");

/* Largest ring that cannot wrap onto itself. */
#define GRID_MAX_RING (((GRID_COLS < GRID_ROWS) ? GRID_COLS : GRID_ROWS) / 2 - 1)

bool GridAlloc(Grid *g, int capacity) {
    assert(g != NULL && capacity > 0);
    memset(g, 0, sizeof(*g));
    g->capacity   = capacity;
    g->cellStart  = malloc(sizeof(int) * (GRID_CELL_COUNT + 1));
    g->x          = malloc(sizeof(float) * (size_t)capacity);
    g->y          = malloc(sizeof(float) * (size_t)capacity);
    g->idx        = malloc(sizeof(int) * (size_t)capacity);
    g->cellOfItem = malloc(sizeof(int) * (size_t)capacity);
    if (!g->cellStart || !g->x || !g->y || !g->idx || !g->cellOfItem) {
        GridFree(g);
        return false;
    }
    memset(g->cellStart, 0, sizeof(int) * (GRID_CELL_COUNT + 1));
    return true;
}

void GridFree(Grid *g) {
    if (!g) return;
    free(g->cellStart); free(g->x); free(g->y); free(g->idx); free(g->cellOfItem);
    memset(g, 0, sizeof(*g));
}

void GridBuild(Grid *g, const float *px, const float *py, int n) {
    assert(n <= g->capacity);
    int *start = g->cellStart;
    memset(start, 0, sizeof(int) * (GRID_CELL_COUNT + 1));

    /* Count items per cell. */
    for (int i = 0; i < n; i++) {
        int c = GridRow(py[i]) * GRID_COLS + GridCol(px[i]);
        g->cellOfItem[i] = c;
        start[c]++;
    }
    /* Inclusive prefix sum: start[c] = end of cell c. */
    for (int c = 1; c < GRID_CELL_COUNT; c++) start[c] += start[c - 1];
    start[GRID_CELL_COUNT] = n;
    /* Scatter backwards (stable); afterwards start[c] = beginning of cell c. */
    for (int i = n - 1; i >= 0; i--) {
        int p = --start[g->cellOfItem[i]];
        g->x[p]   = px[i];
        g->y[p]   = py[i];
        g->idx[p] = i;
    }
    g->count = n;
}

/* ── Cone query ──────────────────────────────────────────────── */

typedef struct {
    float x, y, fx, fy;
    float cosHalf, cosHalf2;
    int   exclude;
    /* Cell culling for cones narrower than 180°: the cone is the intersection
       of two half-planes dot(d, n) <= 0 with outward edge normals n1, n2.
       ext = half-extent of a cell projected on each normal. */
    int   cull;
    float n1x, n1y, n2x, n2y, ext1, ext2;
    GridHit hit;
} ConeQuery;

/* True if offset (dx,dy) with dot = d·dir lies inside the cone. */
static inline int InCone(const ConeQuery *q, float dot, float distSq) {
    if (q->cosHalf >= 0.0f) return dot >= 0.0f && dot * dot >= distSq * q->cosHalf2;
    return dot >= 0.0f || dot * dot <= distSq * q->cosHalf2;   /* half-angle > 90° */
}

/* Scan one cell given unwrapped column/row (may lie one world-size outside). */
static inline void ScanCell(const Grid *g, ConeQuery *q, int ucol, int urow) {
    const float cs = (float)GRID_CELL_SIZE;

    /* Prune by distance from query point to the cell's box. */
    float x0 = (float)ucol * cs - q->x, x1 = x0 + cs;
    float y0 = (float)urow * cs - q->y, y1 = y0 + cs;
    float bx = x0 > 0.0f ? x0 : (x1 < 0.0f ? -x1 : 0.0f);
    float by = y0 > 0.0f ? y0 : (y1 < 0.0f ? -y1 : 0.0f);
    if (bx * bx + by * by >= q->hit.distSq) return;

    /* Prune cells entirely outside either cone edge (box vs half-plane). */
    if (q->cull) {
        float cx = x0 + 0.5f * cs, cy = y0 + 0.5f * cs;
        if (cx * q->n1x + cy * q->n1y > q->ext1) return;
        if (cx * q->n2x + cy * q->n2y > q->ext2) return;
    }

    int col = ucol, row = urow;
    float sx = 0.0f, sy = 0.0f;   /* shift wrapped items into unwrapped space */
    if (col < 0)               { col += GRID_COLS; sx = -(float)WORLD_WIDTH;  }
    else if (col >= GRID_COLS) { col -= GRID_COLS; sx =  (float)WORLD_WIDTH;  }
    if (row < 0)               { row += GRID_ROWS; sy = -(float)WORLD_HEIGHT; }
    else if (row >= GRID_ROWS) { row -= GRID_ROWS; sy =  (float)WORLD_HEIGHT; }

    int c   = row * GRID_COLS + col;
    int end = g->cellStart[c + 1];
    float ox = sx - q->x, oy = sy - q->y;
    for (int k = g->cellStart[c]; k < end; k++) {
        float dx = g->x[k] + ox;
        float dy = g->y[k] + oy;
        float d2 = dx * dx + dy * dy;
        if (d2 >= q->hit.distSq) continue;
        if (g->idx[k] == q->exclude) continue;
        if (!InCone(q, dx * q->fx + dy * q->fy, d2)) continue;
        q->hit.found  = 1;
        q->hit.distSq = d2;
        q->hit.dx     = dx;
        q->hit.dy     = dy;
        q->hit.item   = g->idx[k];
    }
}

GridHit GridNearestInCone(const Grid *g, float x, float y, float fx, float fy,
                          float radius, float cosHalf, int exclude) {
    ConeQuery q;
    q.x = x; q.y = y; q.fx = fx; q.fy = fy;
    q.cosHalf  = cosHalf;
    q.cosHalf2 = cosHalf * cosHalf;
    q.exclude  = exclude;
    q.hit.found  = 0;
    q.hit.distSq = radius * radius;   /* only strictly inside radius counts */
    q.hit.dx = q.hit.dy = 0.0f;
    q.hit.item = -1;

    const float cs = (float)GRID_CELL_SIZE;

    q.cull = cosHalf > 0.0f;
    if (q.cull) {
        float sh = sqrtf(1.0f - cosHalf * cosHalf);          /* sin(half-angle) */
        float e1x = fx * cosHalf - fy * sh, e1y = fx * sh + fy * cosHalf;   /* left edge  */
        float e2x = fx * cosHalf + fy * sh, e2y = -fx * sh + fy * cosHalf;  /* right edge */
        q.n1x = -e1y; q.n1y =  e1x;    /* outward normal of left edge  */
        q.n2x =  e2y; q.n2y = -e2x;    /* outward normal of right edge */
        q.ext1 = 0.5f * cs * (fabsf(q.n1x) + fabsf(q.n1y));
        q.ext2 = 0.5f * cs * (fabsf(q.n2x) + fabsf(q.n2y));
    } else {
        q.n1x = q.n1y = q.n2x = q.n2y = q.ext1 = q.ext2 = 0.0f;
    }
    int cc   = GridCol(x), cr = GridRow(y);
    int kmax = (int)(radius * (1.0f / GRID_CELL_SIZE)) + 1;
    if (kmax > GRID_MAX_RING) kmax = GRID_MAX_RING;

    ScanCell(g, &q, cc, cr);
    for (int k = 1; k <= kmax; k++) {
        /* Every item in ring k is at least (k-1) cells away. */
        float lb = (float)(k - 1) * cs;
        if (q.hit.distSq <= lb * lb) break;
        for (int d = -k; d <= k; d++) {
            ScanCell(g, &q, cc + d, cr - k);
            ScanCell(g, &q, cc + d, cr + k);
        }
        for (int d = -k + 1; d <= k - 1; d++) {
            ScanCell(g, &q, cc - k, cr + d);
            ScanCell(g, &q, cc + k, cr + d);
        }
    }
    return q.hit;
}
