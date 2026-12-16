#include "vesicle.h"
#include "rng.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Row statistics layout */
enum { VRS_OUT = 0, VRS_LIPID, VRS_M, VRS_COUNT };

void VesParamsDefault(VesParams *p) {
    p->formL     = 40.0f;
    p->formRate  = 0.02f;
    p->formLipid = 24.0f;
    p->capture   = 0.5f;
    p->uptake    = 0.02f;
    p->osmotic   = 5.0f;
    p->leakLen   = 4.0f;
    p->leak      = 0.5f;
    p->perm      = 0.5f;
    p->permN     = 0.5f;
    p->permSpread = 3.0f;
    p->permDrift = 0.1f;
    p->permCost  = 1.0f;
    p->decay     = 0.005f;
    p->divide    = 2.0f;
    p->burst     = 0.5f;
    p->shield    = 0.1f;
    p->jiggle    = 0.15f;
    p->push      = 20.0f;   /* 1/3 of an overlap removed per tick */
}

static bool AllocArrays(VesArrays *a, size_t n) {
    a->x = malloc(sizeof(float) * n);   a->y = malloc(sizeof(float) * n);
    a->dx = malloc(sizeof(float) * n);  a->dy = malloc(sizeof(float) * n);
    a->r = malloc(sizeof(float) * n);
    a->lipid = malloc(sizeof(int32_t) * n);  a->m = malloc(sizeof(int32_t) * n);
    a->id = malloc(sizeof(uint64_t) * n);    a->gen = malloc(sizeof(uint16_t) * n);
    a->home = malloc(sizeof(int32_t) * n);   a->nChains = malloc(sizeof(int32_t) * n);
    a->abil = malloc(sizeof(AbilBits) * (size_t)n);
    a->n = malloc(sizeof(int32_t) * n);
    a->pN = malloc(sizeof(float) * n); a->pM = malloc(sizeof(float) * n); a->pL = malloc(sizeof(float) * n);
    return a->x && a->y && a->dx && a->dy && a->r && a->lipid && a->m && a->id && a->gen &&
           a->home && a->nChains && a->abil && a->n && a->pN && a->pM && a->pL;
}

static void FreeArrays(VesArrays *a) {
    free(a->x); free(a->y); free(a->dx); free(a->dy); free(a->r); free(a->lipid); free(a->m);
    free(a->id); free(a->gen); free(a->home); free(a->nChains); free(a->abil);
    free(a->n); free(a->pN); free(a->pM); free(a->pL);
    memset(a, 0, sizeof(*a));
}

bool VesSysCreate(VesSys *vs, int capacity) {
    assert(vs != NULL && capacity > 0);
    memset(vs, 0, sizeof(*vs));
    VesParamsDefault(&vs->p);
    vs->capacity = capacity;
    size_t n = (size_t)capacity;
    bool ok = AllocArrays(&vs->a, n) && AllocArrays(&vs->b, n);
    vs->tileStart   = calloc(FIELD_TILES + 1, sizeof(int32_t));
    vs->sortStart   = calloc(FIELD_TILES + 1, sizeof(int32_t));
    vs->posOf       = malloc(sizeof(int32_t) * n);
    vs->tileOf      = malloc(sizeof(int32_t) * n);
    vs->px          = malloc(sizeof(float) * n);
    vs->py          = malloc(sizeof(float) * n);
    vs->alive       = malloc(n);
    vs->divides     = malloc(n);
    vs->dLipid      = malloc(sizeof(int32_t) * n);
    vs->dM          = malloc(sizeof(int32_t) * n);
    vs->dN          = malloc(sizeof(int32_t) * n);
    vs->formed      = calloc(FIELD_TILES, 1);
    vs->newIdx      = malloc(sizeof(int32_t) * n);
    vs->daughterIdx = malloc(sizeof(int32_t) * n);
    vs->formedIdx   = malloc(sizeof(int32_t) * FIELD_TILES);
    vs->rowStats    = calloc((size_t)FIELD_H * VRS_COUNT, sizeof(int64_t));
    vs->rowOut      = calloc(FIELD_H + 1, sizeof(int32_t));
    ok = ok && vs->tileStart && vs->sortStart && vs->posOf && vs->tileOf && vs->px && vs->py && vs->alive &&
         vs->divides && vs->dLipid && vs->dM && vs->dN && vs->formed && vs->newIdx && vs->daughterIdx &&
         vs->formedIdx && vs->rowStats && vs->rowOut;
    if (!ok) { VesSysDestroy(vs); return false; }
    return true;
}

void VesSysDestroy(VesSys *vs) {
    if (!vs) return;
    FreeArrays(&vs->a); FreeArrays(&vs->b);
    free(vs->tileStart); free(vs->sortStart); free(vs->posOf); free(vs->tileOf);
    free(vs->px); free(vs->py);
    free(vs->alive); free(vs->divides); free(vs->dLipid); free(vs->dM); free(vs->dN); free(vs->formed);
    free(vs->newIdx); free(vs->daughterIdx); free(vs->formedIdx); free(vs->rowStats); free(vs->rowOut);
    memset(vs, 0, sizeof(*vs));
}

static inline int TileOfPos(float x, float y) {
    int cx = (int)x, cy = (int)y;
    if (cx < 0) cx = 0; else if (cx >= FIELD_W) cx = FIELD_W - 1;
    if (cy < 0) cy = 0; else if (cy >= FIELD_H) cy = FIELD_H - 1;
    return cy * FIELD_W + cx;
}

/* ── Movement ────────────────────────────────────────────────── */

void VesMove(VesSys *vs, const Env *e, uint32_t tick) {
    const float flow = e->p.currentStrength * FIXED_DT;
    const float jig0 = vs->p.jiggle * sqrtf(FIXED_DT) * 1.732f;
    const float rRef = VES_RADIUS_K * sqrtf(fmaxf(vs->p.formLipid, 1.0f));
    const float yMax = (float)FIELD_H - 0.001f;
    VesArrays *a = &vs->a;
    int n = vs->count, i;

#pragma omp parallel for schedule(static)
    for (i = 0; i < n; i++) {
        float r = VES_RADIUS_K * sqrtf((float)(a->lipid[i] > 1 ? a->lipid[i] : 1));
        a->r[i] = r;
        float x = a->x[i], y = a->y[i];
        int c = TileOfPos(x, y);
        int cx = c % FIELD_W, cy = c / FIELD_W;
        int cw = cy * FIELD_W + (cx == 0 ? FIELD_W - 1 : cx - 1);
        float u = 0.5f * (e->faceE[c] + e->faceE[cw]);
        float v = 0.5f * (e->faceS[c] + (cy > 0 ? e->faceS[c - FIELD_W] : 0.0f));
        uint32_t h = Hash32((uint32_t)i, tick, 29u);
        float jig = jig0 * sqrtf(rRef / r);   /* bigger moves less */
        float dx = u * flow + ((float)(h & 0xFFFFu) * (1.0f / 65535.0f) - 0.5f) * 2.0f * jig;
        float dy = v * flow + ((float)(h >> 16) * (1.0f / 65535.0f) - 0.5f) * 2.0f * jig;
        float nx = x + dx, ny = y + dy;
        if (nx < 0.0f) nx += FIELD_W;
        if (nx >= (float)FIELD_W) nx -= FIELD_W;
        if (nx < 0.0f || nx >= (float)FIELD_W) nx = 0.0f;
        if (ny < 0.0f) ny = 0.0f;
        if (ny > yMax) ny = yMax;
        a->dx[i] = dx;            /* raw step: enclosed chains add it (wrap handled there) */
        a->dy[i] = ny - y;        /* clamped at walls */
        a->x[i] = nx; a->y[i] = ny;
    }
}

/* ── Sort by tile (serial: vesicles are few compared to chains) ─ */

static inline void CopyVes(VesArrays *b, int p, const VesArrays *a, int i) {
    b->x[p] = a->x[i]; b->y[p] = a->y[i]; b->dx[p] = a->dx[i]; b->dy[p] = a->dy[i];
    b->r[p] = a->r[i]; b->lipid[p] = a->lipid[i]; b->m[p] = a->m[i]; b->id[p] = a->id[i];
    b->gen[p] = a->gen[i]; b->home[p] = a->home[i]; b->nChains[p] = a->nChains[i]; b->abil[p] = a->abil[i];
    b->n[p] = a->n[i]; b->pN[p] = a->pN[i]; b->pM[p] = a->pM[i]; b->pL[p] = a->pL[i];
}

void VesSort(VesSys *vs) {
    int32_t *start = vs->sortStart;
    memset(start, 0, sizeof(int32_t) * (FIELD_TILES + 1));
    const VesArrays *a = &vs->a;
    int n = vs->count;
    float rMax = 0.0f;
    for (int i = 0; i < n; i++) {
        int c = TileOfPos(a->x[i], a->y[i]);
        vs->tileOf[i] = c;
        start[c]++;
        if (a->r[i] > rMax) rMax = a->r[i];
    }
    vs->rMax = rMax;
    for (int c = 1; c < FIELD_TILES; c++) start[c] += start[c - 1];
    start[FIELD_TILES] = n;
    for (int i = n - 1; i >= 0; i--) {
        int p = --start[vs->tileOf[i]];
        CopyVes(&vs->b, p, a, i);
        vs->posOf[i] = p;
    }
}

/* ── Collision ───────────────────────────────────────────────── */

void VesCollide(VesSys *vs) {
    const float k = fminf(vs->p.push * FIXED_DT, 0.5f);
    const int n = vs->count;
    if (k <= 0.0f || n < 2) return;
    const float maxStep = 0.25f;            /* safety cap, tiles per tick */
    const float rMax = vs->rMax;
    const float yMax = (float)FIELD_H - 0.001f;
    VesArrays *a = &vs->a, *b = &vs->b;
    const int32_t *st = vs->sortStart;
    int y;

    /* Gather: b is sorted by tile, so neighbours are the vesicles in the tiles
       within r + rMax. sqrtf only for pairs that actually overlap. */
#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        for (int s = st[y * FIELD_W]; s < st[(y + 1) * FIELD_W]; s++) {
            const float xi = b->x[s], yi = b->y[s], ri = b->r[s], ri2 = ri * ri;
            const float reach = ri + rMax;
            int ty0 = (int)floorf(yi - reach), ty1 = (int)floorf(yi + reach);
            int tx0 = (int)floorf(xi - reach), tx1 = (int)floorf(xi + reach);
            if (ty0 < 0) ty0 = 0;
            if (ty1 > FIELD_H - 1) ty1 = FIELD_H - 1;
            float px = 0.0f, py = 0.0f;
            /* Tiles of one row are contiguous in b, so each row is one index
               range (two if it crosses the wrap seam): no per-tile loop overhead */
            int segX0[2], segX1[2], nSeg = 0;
            float segShift[2];
            if (tx0 < 0) {
                segX0[nSeg] = tx0 + FIELD_W; segX1[nSeg] = FIELD_W - 1; segShift[nSeg++] = -(float)FIELD_W;
                tx0 = 0;
            }
            if (tx1 >= FIELD_W) {
                segX0[nSeg] = 0; segX1[nSeg] = tx1 - FIELD_W; segShift[nSeg++] = (float)FIELD_W;
                tx1 = FIELD_W - 1;
            }
            segX0[nSeg] = tx0; segX1[nSeg] = tx1; segShift[nSeg++] = 0.0f;
            for (int ty = ty0; ty <= ty1; ty++) {
                const int row = ty * FIELD_W;
                for (int g = 0; g < nSeg; g++) {
                    const float shift = segShift[g];   /* wrap copy offset */
                    const int j1 = st[row + segX1[g] + 1];
                    for (int j = st[row + segX0[g]]; j < j1; j++) {
                        if (j == s) continue;
                        float dx = xi - (b->x[j] + shift), dy = yi - b->y[j];
                        float rj = b->r[j], rs = ri + rj, d2 = dx * dx + dy * dy;
                        if (d2 >= rs * rs) continue;
                        float w = rj * rj / (ri2 + rj * rj);   /* share of the push: lighter moves more */
                        if (d2 < 1e-12f) {                       /* exactly on top: split along x by index */
                            px += (s < j ? rs : -rs) * w;
                        } else {
                            float d = sqrtf(d2), f = (rs - d) * w / d;
                            px += dx * f; py += dy * f;
                        }
                    }
                }
            }
            px *= k; py *= k;
            float m2 = px * px + py * py;
            if (m2 > maxStep * maxStep) { float c = maxStep / sqrtf(m2); px *= c; py *= c; }
            vs->px[s] = px; vs->py[s] = py;
        }
    }

    /* Apply to a (and the sorted copy b, which react/commit read) */
    int i;
#pragma omp parallel for schedule(static)
    for (i = 0; i < n; i++) {
        int s = vs->posOf[i];
        float px = vs->px[s], py = vs->py[s];
        if (px == 0.0f && py == 0.0f) continue;
        float nx = a->x[i] + px, ny = a->y[i] + py;
        if (nx < 0.0f) nx += FIELD_W;
        if (nx >= (float)FIELD_W) nx -= FIELD_W;
        if (nx < 0.0f || nx >= (float)FIELD_W) nx = 0.0f;
        if (ny < 0.0f) ny = 0.0f;
        if (ny > yMax) ny = yMax;
        a->dx[i] += px;
        a->dy[i] += ny - a->y[i];
        a->x[i] = nx; a->y[i] = ny;
        b->x[s] = nx; b->y[s] = ny; b->dx[s] = a->dx[i]; b->dy[s] = a->dy[i];
    }
}

/* ── Commit ──────────────────────────────────────────────────── */

static inline void WriteVes(VesArrays *a, int o, float x, float y, int32_t lipid, int32_t m,
                            int32_t n, const float p[3], uint64_t id, uint16_t gen, int home,
                            int64_t *rs) {
    a->x[o] = x; a->y[o] = y; a->dx[o] = 0.0f; a->dy[o] = 0.0f;
    a->r[o] = VES_RADIUS_K * sqrtf((float)(lipid > 1 ? lipid : 1));
    a->lipid[o] = lipid; a->m[o] = m; a->n[o] = n; a->id[o] = id; a->gen[o] = gen;
    a->pN[o] = p[0]; a->pM[o] = p[1]; a->pL[o] = p[2];
    a->home[o] = home; a->nChains[o] = 0; a->abil[o] = 0;
    rs[VRS_LIPID] += lipid;
    rs[VRS_M] += m + n;
}

/* Hashed uniform in [-1, 1) */
static inline float HashSym(uint32_t h) { return (float)(h & 0xFFFFFFu) * (2.0f / 16777216.0f) - 1.0f; }

static inline float ClampP(float p) { return p < VES_P_MIN ? VES_P_MIN : (p > VES_P_MAX ? VES_P_MAX : p); }

/* Heritable permeabilities: log-uniform at formation, multiplicative drift at division.
   expf only per formation/division event (rare), not per vesicle per tick. */
static inline void PermRandom(float p[3], float spread, uint32_t key, uint32_t tick) {
    float ls = logf(fmaxf(spread, 1.0f));
    for (int i = 0; i < 3; i++)
        p[i] = ClampP(expf(ls * HashSym(Hash32(key, tick, 61u + (uint32_t)i))));
}

static inline void PermDrift(float p[3], const VesArrays *b, int s, float drift, uint32_t tick) {
    const float src[3] = { b->pN[s], b->pM[s], b->pL[s] };
    for (int i = 0; i < 3; i++)
        p[i] = drift > 0.0f ? ClampP(src[i] * expf(drift * HashSym(Hash32((uint32_t)s, tick, 71u + (uint32_t)i))))
                            : src[i];
}

void VesCommit(VesSys *vs, uint32_t tick) {
    vs->rowOut[0] = 0;
    for (int y = 0; y < FIELD_H; y++)
        vs->rowOut[y + 1] = vs->rowOut[y] + (int32_t)vs->rowStats[y * VRS_COUNT + VRS_OUT];
    int total = vs->rowOut[FIELD_H];
    assert(total <= vs->capacity);
    const VesArrays *b = &vs->b;
    VesArrays *a = &vs->a;
    const float formR = VES_RADIUS_K * sqrtf(fmaxf(vs->p.formLipid, 1.0f));
    int y;

#pragma omp parallel for schedule(dynamic, 8)
    for (y = 0; y < FIELD_H; y++) {
        int64_t *rs = &vs->rowStats[y * VRS_COUNT];
        rs[VRS_LIPID] = rs[VRS_M] = 0;
        int o = vs->rowOut[y];
        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            vs->tileStart[c] = o;
            for (int s = vs->sortStart[c]; s < vs->sortStart[c + 1]; s++) {
                if (!vs->alive[s]) { vs->newIdx[s] = -1; continue; }
                uint16_t g = (uint16_t)(b->gen[s] + (vs->divides[s] ? 1 : 0));
                vs->newIdx[s] = o;
                const float pp[3] = { b->pN[s], b->pM[s], b->pL[s] };
                WriteVes(a, o++, b->x[s], b->y[s], b->lipid[s], b->m[s], b->n[s], pp, b->id[s], g, c, rs);
                if (vs->divides[s]) {
                    /* Daughter buds off at one radius in a hashed direction (wrap at commit is fine:
                       the next move/sort puts it in its tile) */
                    uint32_t h = Hash32((uint32_t)s, tick, 31u);
                    float ang = (float)(h & 0xFFFFu) * (6.2831853f / 65536.0f);
                    float rr = b->r[s];
                    float nx = b->x[s] + rr * cosf(ang), ny = b->y[s] + rr * sinf(ang);
                    if (nx < 0.0f) nx += FIELD_W;
                    if (nx >= (float)FIELD_W) nx -= FIELD_W;
                    ny = fminf(fmaxf(ny, 0.0f), (float)FIELD_H - 0.001f);
                    vs->daughterIdx[s] = o;
                    float dp[3];
                    PermDrift(dp, b, s, vs->p.permDrift, tick);
                    WriteVes(a, o++, nx, ny, vs->dLipid[s], vs->dM[s], vs->dN[s], dp,
                             ((uint64_t)tick << 32) | (uint32_t)s, g, c, rs);
                }
            }
            if (vs->formed[c]) {
                uint32_t h = Hash32((uint32_t)c, tick, 37u);
                float fx = (float)x + formR + (1.0f - 2.0f * formR) * (float)(h & 0xFFFFu) / 65536.0f;
                float fy = (float)y + formR + (1.0f - 2.0f * formR) * (float)(h >> 16) / 65536.0f;
                vs->formedIdx[c] = o;
                float fp[3];
                PermRandom(fp, vs->p.permSpread, (uint32_t)c, tick);
                WriteVes(a, o++, fx, fy, (int32_t)vs->p.formLipid, 0, 0, fp,
                         ((uint64_t)tick << 32) | 0x80000000u | (uint32_t)c, 0, c, rs);
            }
        }
        assert(o == vs->rowOut[y + 1]);
    }
    vs->tileStart[FIELD_TILES] = total;
    vs->count = total;

    int64_t lip = 0, mm = 0;
    for (int yy = 0; yy < FIELD_H; yy++) {
        lip += vs->rowStats[yy * VRS_COUNT + VRS_LIPID];
        mm  += vs->rowStats[yy * VRS_COUNT + VRS_M];
    }
    vs->lipidTotal = lip;
    vs->mTotal = mm;
}

/* Called by ChainReact for each row before its tiles: clears row stats. */
void VesRowBegin(VesSys *vs, int y) {
    int64_t *rs = &vs->rowStats[y * VRS_COUNT];
    for (int i = 0; i < VRS_COUNT; i++) rs[i] = 0;
}

void VesRowOut(VesSys *vs, int y, int out) {
    vs->rowStats[y * VRS_COUNT + VRS_OUT] = out;
}

/* ── Seed tool ───────────────────────────────────────────────── */

/* Take `need` units from the given fields in order; returns false (and takes
   nothing) if the tile can't pay. */
static bool PayFrom(Env *e, int tile, int need, const int *fields, int nf) {
    int64_t have = 0;
    for (int i = 0; i < nf; i++) have += e->field[fields[i]][tile];
    if (have < need) return false;
    for (int i = 0; i < nf && need > 0; i++) {
        int32_t *f = &e->field[fields[i]][tile];
        int take = need < *f ? need : *f;
        *f -= take;
        e->total[fields[i]] -= take;
        need -= take;
    }
    return true;
}

int VesInject(VesSys *vs, ChainSys *cs, Env *e, int tile, int lipid,
              uint64_t seq, int len, int count, uint32_t seed) {
    assert(tile >= 0 && tile < FIELD_TILES);
    if (vs->count >= vs->capacity) return -1;
    static const int memSrc[] = { FIELD_L, FIELD_M, FIELD_N };
    if (!PayFrom(e, tile, lipid, memSrc, 3)) return -1;

    /* Insert at the end of this tile's vesicle range; later vesicles shift by one */
    VesArrays *a = &vs->a;
    int at = vs->tileStart[tile + 1], tail = vs->count - at;
#define SHIFT(arr, T) memmove(a->arr + at + 1, a->arr + at, sizeof(T) * (size_t)tail)
    SHIFT(x, float); SHIFT(y, float); SHIFT(dx, float); SHIFT(dy, float); SHIFT(r, float);
    SHIFT(lipid, int32_t); SHIFT(m, int32_t); SHIFT(id, uint64_t); SHIFT(gen, uint16_t);
    SHIFT(home, int32_t); SHIFT(nChains, int32_t); SHIFT(abil, AbilBits);
    SHIFT(n, int32_t); SHIFT(pN, float); SHIFT(pM, float); SHIFT(pL, float);
#undef SHIFT
    for (int c = tile + 1; c <= FIELD_TILES; c++) vs->tileStart[c]++;
    vs->count++;
    /* Chains referring to shifted vesicles */
    for (int k = 0; k < cs->count; k++) if (cs->a.ves[k] >= at) cs->a.ves[k]++;

    uint32_t h = Hash32(seed, (uint32_t)tile, 41u);
    a->x[at] = (float)(tile % FIELD_W) + 0.5f;
    a->y[at] = (float)(tile / FIELD_W) + 0.5f;
    a->dx[at] = a->dy[at] = 0.0f;
    a->r[at] = VES_RADIUS_K * sqrtf((float)lipid);
    a->lipid[at] = lipid;
    a->m[at] = 0;
    a->n[at] = 0;
    a->pN[at] = a->pM[at] = a->pL[at] = 1.0f;   /* seeded protocells: default membrane */
    a->id[at] = 0xFFFF000000000000ull | ((uint64_t)seed << 16) | (h & 0xFFFFu);
    a->gen[at] = 0;
    a->home[at] = tile;
    a->nChains[at] = 0;
    a->abil[at] = 0;
    vs->lipidTotal += lipid;

    int got = ChainInject(cs, e, tile, seq, len, count, seed);
    /* The injected chains are the last `got` of this tile's chain range: enclose them */
    int end = cs->tileStart[tile + 1];
    AbilBits ab = ChainAbilities(seq, len);
    /* Spread them on a sunflower spiral inside the membrane: enclosed chains
       don't jiggle, so they keep these offsets (golden angle 2.39996 rad) */
    for (int k = end - got; k < end; k++) {
        int j = k - (end - got);
        float rr = 0.6f * a->r[at] * sqrtf(((float)j + 0.5f) / (float)got), ang = 2.39996f * (float)j;
        cs->a.ves[k] = at;
        cs->a.x[k] = a->x[at] + rr * cosf(ang);   /* < 0.4 tile from the tile centre: no wrap */
        cs->a.y[k] = a->y[at] + rr * sinf(ang);
    }
    a->nChains[at] = got;
    a->abil[at] = ab;
    vs->enclosed += got;
    return got;
}

void VesStats(VesSys *vs) {
    int32_t wa[ABIL_COUNT][2] = { { 0 } };
    int64_t enc = 0;
    double sp[3] = { 0, 0, 0 }, ss[3] = { 0, 0, 0 };
    int nSyn = 0;
    const VesArrays *a = &vs->a;
    for (int i = 0; i < vs->count; i++) {
        enc += a->nChains[i];
        sp[0] += a->pN[i]; sp[1] += a->pM[i]; sp[2] += a->pL[i];
        if (ABIL_Q(a->abil[i], ABIL_SYNTHASE) == 2) {
            ss[0] += a->pN[i]; ss[1] += a->pM[i]; ss[2] += a->pL[i]; nSyn++;
        }
        for (int ab = 0; ab < ABIL_COUNT; ab++) {
            uint32_t q = ABIL_Q(a->abil[i], ab);
            if (q) wa[ab][q - 1]++;
        }
    }
    memcpy(vs->withAbility, wa, sizeof(wa));
    for (int k = 0; k < 3; k++) {
        vs->avgP[k]    = vs->count ? (float)(sp[k] / vs->count) : 0.0f;
        vs->avgPSyn[k] = nSyn ? (float)(ss[k] / nSyn) : 0.0f;
    }
    vs->enclosed = enc;
}
