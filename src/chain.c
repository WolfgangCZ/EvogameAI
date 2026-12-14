#include "chain.h"
#include "rng.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef _OPENMP
#include <omp.h>
#endif

/* Below this many chains the serial sort is faster than clearing per-thread histograms. */
#define PARALLEL_SORT_MIN 65536

/* ── Motif registry ──────────────────────────────────────────── */
/* Longer motifs are rarer by chance (≈ 4^-k per position, ~3k× more with
   one mismatch allowed). This table is the main "how lucky must the soup be" knob. */
static const Motif s_motifs[] = {
    { "Replicase",  "ACDBBAC", ABIL_REPLICASE  },   /* 7 letters */
    { "Synthase",   "DCCABD",  ABIL_SYNTHASE   },   /* 6 letters */
    { "Stabilizer", "BDADB",   ABIL_STABILIZER },   /* 5 letters */
};
#define MOTIF_COUNT ((int)(sizeof(s_motifs) / sizeof(s_motifs[0])))

static uint64_t s_motifBits[MOTIF_COUNT];
static int      s_motifLen[MOTIF_COUNT];

/* Row statistics layout */
enum {
    RS_DIMERS = 0, RS_ELONG, RS_BREAKS, RS_COPY_REP, RS_COPY_OTHER, RS_MUTANTS,
    RS_SYNTH, RS_DROPPED, RS_FRAY, RS_DN, RS_DM, RS_DL, RS_OUT, RS_LETTERS,
    RS_ABIL,                                  /* ABIL_COUNT * 2 entries follow */
    RS_COUNT = RS_ABIL + ABIL_COUNT * 2
};

static inline uint64_t LenMask(int k) {
    return k >= 32 ? ~0ull : ((1ull << (2 * k)) - 1ull);
}

static inline int Popcount64(uint64_t x) {
    x = x - ((x >> 1) & 0x5555555555555555ull);
    x = (x & 0x3333333333333333ull) + ((x >> 2) & 0x3333333333333333ull);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0Full;
    return (int)((x * 0x0101010101010101ull) >> 56);
}

static void CompileMotifs(void) {
    for (int m = 0; m < MOTIF_COUNT; m++) {
        const char *p = s_motifs[m].pattern;
        uint64_t bits = 0;
        int k = 0;
        for (; p[k]; k++) bits |= (uint64_t)((p[k] - 'A') & 3) << (2 * k);
        s_motifBits[m] = bits;
        s_motifLen[m]  = k;
    }
}

uint8_t ChainAbilities(uint64_t seq, int len) {
    uint8_t bits = 0;
    for (int m = 0; m < MOTIF_COUNT; m++) {
        int k = s_motifLen[m];
        if (len < k) continue;
        uint64_t mask = LenMask(k), pat = s_motifBits[m];
        int best = 99;
        for (int pos = 0; pos + k <= len && best > 0; pos++) {
            uint64_t t = ((seq >> (2 * pos)) & mask) ^ pat;
            int mism = Popcount64((t | (t >> 1)) & 0x5555555555555555ull & mask);
            if (mism < best) best = mism;
        }
        uint32_t q = best == 0 ? 2u : (best == 1 ? 1u : 0u);
        uint32_t a = (uint32_t)s_motifs[m].ability;
        if (q > ABIL_Q(bits, a)) bits = (uint8_t)((bits & ~(3u << (2 * a))) | (q << (2 * a)));
    }
    return bits;
}

uint32_t ChainMotifPositions(uint64_t seq, int len, AbilityId ab, int *quality) {
    int bestMism = 99, bestPos = -1, bestK = 0;
    for (int m = 0; m < MOTIF_COUNT; m++) {
        if (s_motifs[m].ability != ab) continue;
        int k = s_motifLen[m];
        uint64_t mask = LenMask(k), pat = s_motifBits[m];
        for (int pos = 0; pos + k <= len; pos++) {
            uint64_t t = ((seq >> (2 * pos)) & mask) ^ pat;
            int mism = Popcount64((t | (t >> 1)) & 0x5555555555555555ull & mask);
            if (mism < bestMism) { bestMism = mism; bestPos = pos; bestK = k; }
        }
    }
    int q = bestMism == 0 ? 2 : (bestMism == 1 ? 1 : 0);
    if (quality) *quality = q;
    if (q == 0) return 0;
    uint32_t bits = bestK >= 32 ? 0xFFFFFFFFu : ((1u << bestK) - 1u);
    return bits << bestPos;
}

int ChainParseSeq(const char *text, uint64_t *seq) {
    uint64_t v = 0;
    int len = 0;
    for (const char *p = text; *p; p++) {
        char c = *p;
        if (c == ' ') continue;
        if (c >= 'a' && c <= 'd') c = (char)(c - 'a' + 'A');
        if (c < 'A' || c > 'D' || len >= CHAIN_MAX_LEN) return 0;
        v |= (uint64_t)(c - 'A') << (2 * len);
        len++;
    }
    if (len < CHAIN_MIN_LEN) return 0;
    *seq = v;
    return len;
}

int MotifCount(void) { return MOTIF_COUNT; }
const Motif *MotifGet(int i) { return (i >= 0 && i < MOTIF_COUNT) ? &s_motifs[i] : NULL; }

const char *AbilityName(AbilityId a) {
    static const char *n[ABIL_COUNT] = { "Replicase", "Synthase", "Stabilizer" };
    return (a >= 0 && a < ABIL_COUNT) ? n[a] : "?";
}

void ChainSeqToString(uint64_t seq, int len, char *buf) {
    for (int i = 0; i < len; i++) buf[i] = (char)('A' + ((seq >> (2 * i)) & 3));
    buf[len] = '\0';
}

/* ── Lifetime ────────────────────────────────────────────────── */

void ChainParamsDefault(ChainParams *p) {
    p->polyRate   = 4.0e-7f;
    p->elongRate  = 1.5e-4f;
    p->breakRate  = 0.002f;
    p->lightBreak = 1.0f;
    p->fray       = 0.008f;
    p->copyRate   = 5.0f;
    p->selfCopy   = 0.1f;
    p->mutation   = 0.01f;
    p->synthRate  = 1.0f;
    p->stabilizer = 0.5f;
    p->tagLen     = 3.0f;
    p->tagMiss    = 0.05f;
    p->jiggle     = 0.5f;
    p->sink       = 0.0f;
}

static bool AllocArrays(ChainArrays *a, size_t n) {
    a->x    = malloc(sizeof(float) * n);
    a->y    = malloc(sizeof(float) * n);
    a->seq  = malloc(sizeof(uint64_t) * n);
    a->len  = malloc(n);
    a->abil = malloc(n);
    return a->x && a->y && a->seq && a->len && a->abil;
}

static void FreeArrays(ChainArrays *a) {
    free(a->x); free(a->y); free(a->seq); free(a->len); free(a->abil);
    memset(a, 0, sizeof(*a));
}

bool ChainSysCreate(ChainSys *cs, int capacity) {
    assert(cs != NULL && capacity > 0);
    memset(cs, 0, sizeof(*cs));
    CompileMotifs();
    ChainParamsDefault(&cs->p);
    cs->capacity = capacity;
    size_t n = (size_t)capacity;

    bool ok = AllocArrays(&cs->a, n) && AllocArrays(&cs->b, n);
    cs->cellStart = calloc(FIELD_CELLS + 1, sizeof(int32_t));
    cs->sortStart = calloc(FIELD_CELLS + 1, sizeof(int32_t));
    cs->cellOf    = malloc(sizeof(int32_t) * n);
    cs->alive     = malloc(n);
    cs->childSeq  = malloc(sizeof(uint64_t) * n);
    cs->childLen  = malloc(n);
    cs->dimer     = malloc(FIELD_CELLS);
    cs->rowStats  = malloc(sizeof(int64_t) * FIELD_H * RS_COUNT);
    cs->rowOut    = malloc(sizeof(int32_t) * (FIELD_H + 1));
#ifdef _OPENMP
    cs->sortThreads = omp_get_max_threads();
#else
    cs->sortThreads = 1;
#endif
    cs->sortHist  = malloc(sizeof(int32_t) * FIELD_CELLS * (size_t)cs->sortThreads);
    cs->sortBlock = malloc(sizeof(int32_t) * ((size_t)cs->sortThreads + 1));
    cs->sortRun   = malloc(sizeof(int32_t) * FIELD_CELLS);
    ok = ok && cs->sortHist && cs->sortBlock && cs->sortRun && cs->cellStart && cs->sortStart && cs->cellOf && cs->alive && cs->childSeq &&
         cs->childLen && cs->dimer && cs->rowStats && cs->rowOut;
    if (!ok) {
        ChainSysDestroy(cs);
        return false;
    }
    return true;
}

void ChainSysDestroy(ChainSys *cs) {
    if (!cs) return;
    FreeArrays(&cs->a);
    FreeArrays(&cs->b);
    free(cs->cellStart); free(cs->sortStart); free(cs->cellOf); free(cs->alive);
    free(cs->childSeq); free(cs->childLen); free(cs->dimer); free(cs->rowStats); free(cs->rowOut);
    free(cs->sortHist); free(cs->sortBlock); free(cs->sortRun);
    memset(cs, 0, sizeof(*cs));
}

/* ── Seed tool ───────────────────────────────────────────────── */

int ChainInject(ChainSys *cs, Env *e, int cell, uint64_t seq, int len, int count, uint32_t seed) {
    assert(cell >= 0 && cell < FIELD_CELLS);
    int32_t *M = e->field[FIELD_M], *N = e->field[FIELD_N];
    int room = cs->capacity - cs->count;
    if (count > room) count = room;
    int affordable = (M[cell] + N[cell]) / len;
    if (count > affordable) count = affordable;
    if (count <= 0) return 0;

    /* Pay letters: monomer first, then nutrient */
    int need = count * len;
    int fromM = need < M[cell] ? need : M[cell];
    M[cell] -= fromM;
    N[cell] -= need - fromM;
    e->total[FIELD_M] -= fromM;
    e->total[FIELD_N] -= need - fromM;

    /* Open a gap at the end of this cell's range; later cells shift by `count` */
    int at = cs->cellStart[cell + 1], tail = cs->count - at;
    ChainArrays *a = &cs->a;
    memmove(a->x + at + count,    a->x + at,    sizeof(float) * (size_t)tail);
    memmove(a->y + at + count,    a->y + at,    sizeof(float) * (size_t)tail);
    memmove(a->seq + at + count,  a->seq + at,  sizeof(uint64_t) * (size_t)tail);
    memmove(a->len + at + count,  a->len + at,  (size_t)tail);
    memmove(a->abil + at + count, a->abil + at, (size_t)tail);
    for (int c = cell + 1; c <= FIELD_CELLS; c++) cs->cellStart[c] += count;

    uint8_t abil = ChainAbilities(seq, len);
    float cx = (float)(cell % FIELD_W), cy = (float)(cell / FIELD_W);
    for (int i = 0; i < count; i++) {
        uint32_t h = Hash32((uint32_t)i, seed, 23u);
        a->x[at + i]    = cx + (float)(h & 0xFFFFu) / 65536.0f;
        a->y[at + i]    = cy + (float)(h >> 16) / 65536.0f;
        a->seq[at + i]  = seq;
        a->len[at + i]  = (uint8_t)len;
        a->abil[at + i] = abil;
    }
    cs->count   += count;
    cs->letters += need;
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        uint32_t q = ABIL_Q(abil, ab);
        if (q) cs->withAbility[ab][q - 1] += count;
    }
    return count;
}

/* ── Movement ────────────────────────────────────────────────── */

static inline int CellIndex(float x, float y) {
    int cx = (int)x, cy = (int)y;
    if (cx < 0) cx = 0; else if (cx >= FIELD_W) cx = FIELD_W - 1;
    if (cy < 0) cy = 0; else if (cy >= FIELD_H) cy = FIELD_H - 1;
    return cy * FIELD_W + cx;
}

void ChainMove(ChainSys *cs, const Env *e, uint32_t tick) {
    const float flow = e->p.currentStrength * FIXED_DT;
    /* Jiggle per length (table: no sqrt per chain). Uniform noise ×1.732 matches the std. */
    float jigLen[CHAIN_MAX_LEN + 1];
    for (int l = 0; l <= CHAIN_MAX_LEN; l++)
        jigLen[l] = cs->p.jiggle * sqrtf(FIXED_DT) * 1.732f * sqrtf(2.0f / (float)(l < 2 ? 2 : l));
    const float sink = cs->p.sink * FIXED_DT;
    const float yMax = (float)FIELD_H - 0.001f;
    ChainArrays *a = &cs->a;
    int n = cs->count, i;

#pragma omp parallel for schedule(static)
    for (i = 0; i < n; i++) {
        float x = a->x[i], y = a->y[i];
        int c  = CellIndex(x, y);
        int cx = c % FIELD_W, cy = c / FIELD_W;
        int cw = cy * FIELD_W + (cx == 0 ? FIELD_W - 1 : cx - 1);
        float u = 0.5f * (e->faceE[c] + e->faceE[cw]);
        float v = 0.5f * (e->faceS[c] + (cy > 0 ? e->faceS[c - FIELD_W] : 0.0f));

        uint32_t h = Hash32((uint32_t)i, tick, 7u);
        float jig = jigLen[a->len[i]];
        float jx = ((float)(h & 0xFFFFu) * (1.0f / 65535.0f) - 0.5f) * 2.0f * jig;
        float jy = ((float)(h >> 16)     * (1.0f / 65535.0f) - 0.5f) * 2.0f * jig;

        x += u * flow + jx;
        y += v * flow + jy + sink;
        if (x < 0.0f) x += FIELD_W;
        if (x >= (float)FIELD_W) x -= FIELD_W;
        if (x < 0.0f || x >= (float)FIELD_W) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
        if (y > yMax) y = yMax;
        a->x[i] = x;
        a->y[i] = y;
    }
}

/* ── Sort (counting sort by cell, a → b) ─────────────────────── */

static inline void CopyChain(ChainArrays *b, int p, const ChainArrays *a, int i) {
    b->x[p] = a->x[i]; b->y[p] = a->y[i];
    b->seq[p] = a->seq[i]; b->len[p] = a->len[i]; b->abil[p] = a->abil[i];
}

static void ChainSortSerial(ChainSys *cs) {
    int32_t *start = cs->sortStart;
    memset(start, 0, sizeof(int32_t) * (FIELD_CELLS + 1));
    const ChainArrays *a = &cs->a;
    int n = cs->count;

    for (int i = 0; i < n; i++) {
        int c = CellIndex(a->x[i], a->y[i]);
        cs->cellOf[i] = c;
        start[c]++;
    }
    for (int c = 1; c < FIELD_CELLS; c++) start[c] += start[c - 1];
    start[FIELD_CELLS] = n;
    for (int i = n - 1; i >= 0; i--) CopyChain(&cs->b, --start[cs->cellOf[i]], a, i);
}

/* Parallel stable counting sort:
   1. each thread counts the cells of its contiguous slice of chains (own histogram);
   2. each thread sums a block of cells over all histograms; a serial prefix over
      the few block sums gives each block's base; the block then turns the
      histograms into write offsets (cell-major, thread-minor = stable order);
   3. each thread scatters its slice using its own offsets.
   Output is identical to the serial sort for any thread count. */
void ChainSort(ChainSys *cs) {
    int n = cs->count;
    if (n < PARALLEL_SORT_MIN || cs->sortThreads < 2) {
        ChainSortSerial(cs);
        return;
    }
    const ChainArrays *a = &cs->a;
    ChainArrays *b = &cs->b;
    int32_t *start = cs->sortStart, *block = cs->sortBlock, *hist = cs->sortHist;
    int maxT = cs->sortThreads;

#pragma omp parallel num_threads(maxT)
    {
#ifdef _OPENMP
        int t = omp_get_thread_num(), nt = omp_get_num_threads();
#else
        int t = 0, nt = 1;
#endif
        int lo = (int)((int64_t)n * t / nt), hi = (int)((int64_t)n * (t + 1) / nt);
        int cLo = (int)((int64_t)FIELD_CELLS * t / nt), cHi = (int)((int64_t)FIELD_CELLS * (t + 1) / nt);
        int32_t *h = hist + (size_t)t * FIELD_CELLS;

        memset(h, 0, sizeof(int32_t) * FIELD_CELLS);
        for (int i = lo; i < hi; i++) {
            int c = CellIndex(a->x[i], a->y[i]);
            cs->cellOf[i] = c;
            h[c]++;
        }
#pragma omp barrier
        /* Block totals per cell. Loops run thread-outer / cell-inner so each
           histogram is streamed sequentially: the histograms are exactly
           FIELD_CELLS*4 bytes apart, so a cell-outer loop hits the same cache
           set 20 times in a row and thrashes (measured 2.9 ms vs 0.26 ms at 934k chains). */
        int32_t *run = cs->sortRun;
        for (int c = cLo; c < cHi; c++) run[c] = 0;
        for (int tt = 0; tt < nt; tt++) {
            const int32_t *ht = hist + (size_t)tt * FIELD_CELLS;
            for (int c = cLo; c < cHi; c++) run[c] += ht[c];
        }
        int32_t sum = 0;
        for (int c = cLo; c < cHi; c++) sum += run[c];
        block[t + 1] = sum;
#pragma omp barrier
#pragma omp single
        {
            block[0] = 0;
            for (int tt = 0; tt < nt; tt++) block[tt + 1] += block[tt];
        }
        /* Exclusive prefix: start of each cell; then each thread's write offset
           inside the cell (cell-major, thread-minor keeps the sort stable). */
        int32_t acc = block[t];
        for (int c = cLo; c < cHi; c++) {
            int32_t v = run[c];
            start[c] = run[c] = acc;
            acc += v;
        }
        for (int tt = 0; tt < nt; tt++) {
            int32_t *ht = hist + (size_t)tt * FIELD_CELLS;
            for (int c = cLo; c < cHi; c++) {
                int32_t v = ht[c];
                ht[c] = run[c];
                run[c] += v;
            }
        }
#pragma omp barrier
        for (int i = lo; i < hi; i++) CopyChain(b, h[cs->cellOf[i]]++, a, i);
    }
    start[FIELD_CELLS] = n;
}

/* ── Reactions (per cell, parallel over rows) ────────────────── */
/* Each cell touches only its own chains (contiguous in b) and its own field
   values, so rows can run in parallel without races. Births are limited by a
   per-row budget so the total never exceeds capacity. */

void ChainReact(ChainSys *cs, Env *e, uint32_t tick) {
    const ChainParams *p = &cs->p;
    const float dt = FIXED_DT;
    const int rowBudget = (cs->capacity - cs->count) / FIELD_H;
    const int tagLen = (int)p->tagLen;
    const uint64_t tagMask = LenMask(tagLen < 0 ? 0 : tagLen);
    ChainArrays *b = &cs->b;
    int32_t *N = e->field[FIELD_N], *M = e->field[FIELD_M], *L = e->field[FIELD_L];
    int y;

#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        int64_t *rs = &cs->rowStats[y * RS_COUNT];
        for (int i = 0; i < RS_COUNT; i++) rs[i] = 0;
        int births = 0, out = 0;

        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            int s = cs->sortStart[c], end = cs->sortStart[c + 1];
            int32_t n = N[c], m = M[c], l = L[c];
            float light = e->light[c];

            /* Spontaneous polymerization: rate ∝ M² */
            cs->dimer[c] = 0;
            if (m >= 2) {
                uint32_t h = Hash32((uint32_t)c, tick, 11u);
                float pd = p->polyRate * dt * (float)m * (float)m;
                if ((float)(h >> 8) * (1.0f / 16777216.0f) < pd) {
                    if (births < rowBudget) {
                        m -= 2;
                        cs->dimer[c] = (uint8_t)(0x10u | (h & 0xFu));
                        births++; out++;
                        rs[RS_DIMERS]++;
                    } else {
                        rs[RS_DROPPED]++;
                    }
                }
            }

            for (int k = s; k < end; k++) {
                cs->alive[k]    = 1;
                cs->childLen[k] = 0;
                int      len  = b->len[k];
                uint64_t seq  = b->seq[k];
                uint8_t  abil = b->abil[k];
                Rng r;
                RngSeed(&r, ((uint64_t)tick << 32) ^ (uint64_t)(uint32_t)k ^ 0xC0FFEEull);

                /* Breakage (hydrolysis, UV): splits at a random bond */
                float pb = p->breakRate * dt * (float)(len - 1) * (1.0f + p->lightBreak * light);
                uint32_t qs = ABIL_Q(abil, ABIL_STABILIZER);
                if (qs) pb *= qs == 2 ? p->stabilizer : 0.5f * (1.0f + p->stabilizer);
                if (RngFloat(&r) < pb) {
                    int cut = RngInt(&r, 1, len - 1);
                    int rl  = len - cut;
                    rs[RS_BREAKS]++;
                    if (cut < CHAIN_MIN_LEN) {
                        cs->alive[k] = 0;
                        n += cut;
                    } else {
                        b->seq[k]  = seq & LenMask(cut);
                        b->len[k]  = (uint8_t)cut;
                        b->abil[k] = ChainAbilities(b->seq[k], cut);
                        out++;
                    }
                    if (rl < CHAIN_MIN_LEN) {
                        n += rl;
                    } else if (births < rowBudget) {
                        cs->childSeq[k] = seq >> (2 * cut);
                        cs->childLen[k] = (uint8_t)rl;
                        births++; out++;
                    } else {
                        n += rl;
                        rs[RS_DROPPED]++;
                    }
                    continue;   /* one event per chain per tick */
                }
                /* End fraying: a terminal letter falls off (either end), back to N */
                float pf = p->fray * dt * 2.0f;
                if (qs) pf *= qs == 2 ? p->stabilizer : 0.5f * (1.0f + p->stabilizer);
                if (RngFloat(&r) < pf) {
                    n++;
                    if (len - 1 < CHAIN_MIN_LEN) {
                        cs->alive[k] = 0;
                        n += len - 1;
                    } else {
                        uint64_t ns = (RngU32(&r) & 1u) ? (seq >> 2) : (seq & LenMask(len - 1));
                        b->seq[k]  = ns;
                        b->len[k]  = (uint8_t)(len - 1);
                        b->abil[k] = ChainAbilities(ns, len - 1);
                        out++;
                    }
                    rs[RS_FRAY]++;
                    continue;   /* one event per chain per tick */
                }
                out++;   /* survives */

                /* Elongation: picks up a random letter from local monomer */
                if (len < CHAIN_MAX_LEN && m > 0 && RngFloat(&r) < p->elongRate * dt * (float)m) {
                    seq |= (uint64_t)(RngU32(&r) & 3u) << (2 * len);
                    len++;
                    m--;
                    b->seq[k] = seq; b->len[k] = (uint8_t)len;
                    b->abil[k] = abil = ChainAbilities(seq, len);
                    rs[RS_ELONG]++;
                }

                /* Synthase: M → L */
                uint32_t qy = ABIL_Q(abil, ABIL_SYNTHASE);
                if (qy && m > 0 && RngFloat(&r) < p->synthRate * dt * (qy == 2 ? 1.0f : 0.5f)) {
                    m--; l++;
                    rs[RS_SYNTH]++;
                }

                /* Replicase: copy a random chain of this cell (maybe itself) */
                uint32_t qr = ABIL_Q(abil, ABIL_REPLICASE);
                if (qr) {
                    int t  = s + RngInt(&r, 0, end - s - 1);
                    int tl = b->len[t];
                    float pc = p->copyRate * dt * (qr == 2 ? 1.0f : 0.5f) / (float)tl;
                    if (t == k) pc *= p->selfCopy;
                    else if (tagLen > 0 && (tl < tagLen || ((b->seq[t] ^ seq) & tagMask))) pc *= p->tagMiss;
                    if (m >= tl && RngFloat(&r) < pc) {
                        if (births < rowBudget) {
                            uint64_t cseq = b->seq[t];
                            int mutated = 0;
                            for (int i = 0; i < tl; i++) {
                                if (RngFloat(&r) < p->mutation) {
                                    cseq = (cseq & ~(3ull << (2 * i))) | ((uint64_t)(RngU32(&r) & 3u) << (2 * i));
                                    mutated = 1;
                                }
                            }
                            cs->childSeq[k] = cseq;
                            cs->childLen[k] = (uint8_t)tl;
                            m -= tl;
                            births++; out++;
                            if (ABIL_Q(b->abil[t], ABIL_REPLICASE)) rs[RS_COPY_REP]++;
                            else                                    rs[RS_COPY_OTHER]++;
                            if (mutated) rs[RS_MUTANTS]++;
                        } else {
                            rs[RS_DROPPED]++;
                        }
                    }
                }
            }

            rs[RS_DN] += n - N[c];
            rs[RS_DM] += m - M[c];
            rs[RS_DL] += l - L[c];
            N[c] = n; M[c] = m; L[c] = l;
        }
        rs[RS_OUT] = out;
    }
}

/* ── Commit (b + births → a, in cell order) ──────────────────── */

static inline void WriteChain(ChainArrays *a, int o, float x, float y, uint64_t seq, int len,
                              uint8_t abil, int64_t *rs) {
    a->x[o] = x; a->y[o] = y;
    a->seq[o] = seq; a->len[o] = (uint8_t)len; a->abil[o] = abil;
    rs[RS_LETTERS] += len;
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        uint32_t q = ABIL_Q(abil, ab);
        if (q) rs[RS_ABIL + ab * 2 + (q - 1)]++;
    }
}

void ChainCommit(ChainSys *cs, Env *e, uint32_t tick) {
    (void)e;
    /* Row output offsets (serial prefix over rows: deterministic) */
    cs->rowOut[0] = 0;
    for (int y = 0; y < FIELD_H; y++)
        cs->rowOut[y + 1] = cs->rowOut[y] + (int32_t)cs->rowStats[y * RS_COUNT + RS_OUT];
    int total = cs->rowOut[FIELD_H];
    assert(total <= cs->capacity);

    const ChainArrays *b = &cs->b;
    ChainArrays *a = &cs->a;
    int y;

#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        int64_t *rs = &cs->rowStats[y * RS_COUNT];
        int o = cs->rowOut[y];
        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            cs->cellStart[c] = o;
            for (int k = cs->sortStart[c]; k < cs->sortStart[c + 1]; k++) {
                if (cs->alive[k]) {
                    WriteChain(a, o++, b->x[k], b->y[k], b->seq[k], b->len[k], b->abil[k], rs);
                }
                if (cs->childLen[k]) {
                    /* Child appears next to its parent, kept inside the same cell */
                    uint32_t h = Hash32((uint32_t)k, tick, 17u);
                    float cx = (float)x, cy = (float)y;
                    float nx = b->x[k] + ((float)(h & 0xFFu) / 255.0f - 0.5f) * 0.4f;
                    float ny = b->y[k] + ((float)((h >> 8) & 0xFFu) / 255.0f - 0.5f) * 0.4f;
                    nx = fminf(fmaxf(nx, cx), cx + 0.999f);
                    ny = fminf(fmaxf(ny, cy), cy + 0.999f);
                    uint64_t sq = cs->childSeq[k];
                    int ln = cs->childLen[k];
                    WriteChain(a, o++, nx, ny, sq, ln, ChainAbilities(sq, ln), rs);
                }
            }
            if (cs->dimer[c]) {
                uint32_t h = Hash32((uint32_t)c, tick, 19u);
                uint64_t sq = (uint64_t)(cs->dimer[c] & 0xFu);
                WriteChain(a, o++, (float)x + (float)(h & 0xFFFFu) / 65536.0f,
                           (float)y + (float)(h >> 16) / 65536.0f, sq, 2, ChainAbilities(sq, 2), rs);
            }
        }
        assert(o == cs->rowOut[y + 1]);
    }
    cs->cellStart[FIELD_CELLS] = total;
    cs->count = total;

    /* Reduce row stats (fixed order) */
    int64_t sum[RS_COUNT] = { 0 };
    for (int yy = 0; yy < FIELD_H; yy++)
        for (int i = 0; i < RS_COUNT; i++) sum[i] += cs->rowStats[yy * RS_COUNT + i];
    cs->ev.dimers          = sum[RS_DIMERS];
    cs->ev.elongations     = sum[RS_ELONG];
    cs->ev.breaks          = sum[RS_BREAKS];
    cs->ev.copiesReplicase = sum[RS_COPY_REP];
    cs->ev.copiesOther     = sum[RS_COPY_OTHER];
    cs->ev.mutants         = sum[RS_MUTANTS];
    cs->ev.synth           = sum[RS_SYNTH];
    cs->ev.dropped         = sum[RS_DROPPED];
    cs->ev.frays           = sum[RS_FRAY];
    cs->fieldDelta[FIELD_N] = sum[RS_DN];
    cs->fieldDelta[FIELD_M] = sum[RS_DM];
    cs->fieldDelta[FIELD_L] = sum[RS_DL];
    cs->letters = sum[RS_LETTERS];
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        cs->withAbility[ab][0] = (int32_t)sum[RS_ABIL + ab * 2 + 0];
        cs->withAbility[ab][1] = (int32_t)sum[RS_ABIL + ab * 2 + 1];
    }
}
