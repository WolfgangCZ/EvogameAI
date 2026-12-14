#include "chain.h"
#include "rng.h"
#include "vesicle.h"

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
    { "Ligase",     "CBADAC",  ABIL_LIGASE     },   /* 6 letters */
};
#define MOTIF_COUNT ((int)(sizeof(s_motifs) / sizeof(s_motifs[0])))

static uint64_t s_motifBits[MOTIF_COUNT];
static int      s_motifLen[MOTIF_COUNT];

/* Row statistics layout */
enum {
    RS_DIMERS = 0, RS_ELONG, RS_BREAKS, RS_COPY_REP, RS_COPY_OTHER, RS_MUTANTS,
    RS_SYNTH, RS_DROPPED, RS_FRAY, RS_DN, RS_DM, RS_DL, RS_OUT, RS_LETTERS,
    RS_REPAIR, RS_MELT, RS_DUPLEX, RS_VFORM, RS_VDIV, RS_VBURST, RS_VDROP, RS_ENCLOSED,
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
    static const char *n[ABIL_COUNT] = { "Replicase", "Synthase", "Stabilizer", "Ligase" };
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
    p->ligase     = 1.0f;
    p->thermo     = 0.3f;
    p->complement = 0.0f;   /* off by default: complementary replicators did not ignite (2 h test) */
    p->melt       = 0.05f;
    p->meltExp    = 6.0f;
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
    a->ves  = malloc(sizeof(int32_t) * n);
    a->dup  = malloc(n);
    return a->x && a->y && a->seq && a->len && a->abil && a->ves && a->dup;
}

static void FreeArrays(ChainArrays *a) {
    free(a->x); free(a->y); free(a->seq); free(a->len); free(a->abil); free(a->ves); free(a->dup);
    memset(a, 0, sizeof(*a));
}

bool ChainSysCreate(ChainSys *cs, int capacity, int vesCapacity) {
    assert(cs != NULL && capacity > 0);
    memset(cs, 0, sizeof(*cs));
    CompileMotifs();
    ChainParamsDefault(&cs->p);
    cs->capacity = capacity;
    size_t n = (size_t)capacity;

    bool ok = AllocArrays(&cs->a, n) && AllocArrays(&cs->b, n);
    cs->tileStart = calloc(FIELD_TILES + 1, sizeof(int32_t));
    cs->maxKeys   = FIELD_TILES + vesCapacity;
    cs->sortStart = calloc((size_t)cs->maxKeys + 1, sizeof(int32_t));
    cs->vtag      = malloc(sizeof(int32_t) * n);
    cs->ctag      = malloc(sizeof(int32_t) * n);
    cs->tileOf    = malloc(sizeof(int32_t) * n);
    cs->alive     = malloc(n);
    cs->childSeq  = malloc(sizeof(uint64_t) * n);
    cs->childLen  = malloc(n);
    cs->childDup  = malloc(n);
    cs->dimer     = malloc(FIELD_TILES);
    cs->rowStats  = malloc(sizeof(int64_t) * FIELD_H * RS_COUNT);
    cs->rowOut    = malloc(sizeof(int32_t) * (FIELD_H + 1));
#ifdef _OPENMP
    cs->sortThreads = omp_get_max_threads();
#else
    cs->sortThreads = 1;
#endif
    cs->sortHist  = malloc(sizeof(int32_t) * (size_t)cs->maxKeys * (size_t)cs->sortThreads);
    cs->sortBlock = malloc(sizeof(int32_t) * ((size_t)cs->sortThreads + 1));
    cs->sortRun   = malloc(sizeof(int32_t) * (size_t)cs->maxKeys);
    ok = ok && cs->vtag && cs->ctag && cs->sortHist && cs->sortBlock && cs->sortRun && cs->tileStart && cs->sortStart && cs->tileOf && cs->alive && cs->childSeq &&
         cs->childLen && cs->childDup && cs->dimer && cs->rowStats && cs->rowOut;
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
    free(cs->tileStart); free(cs->sortStart); free(cs->tileOf); free(cs->alive);
    free(cs->childSeq); free(cs->childLen); free(cs->childDup); free(cs->dimer); free(cs->rowStats); free(cs->rowOut);
    free(cs->sortHist); free(cs->sortBlock); free(cs->sortRun);
    free(cs->vtag); free(cs->ctag);
    memset(cs, 0, sizeof(*cs));
}

/* ── Seed tool ───────────────────────────────────────────────── */

int ChainInject(ChainSys *cs, Env *e, int tile, uint64_t seq, int len, int count, uint32_t seed) {
    assert(tile >= 0 && tile < FIELD_TILES);
    int32_t *M = e->field[FIELD_M], *N = e->field[FIELD_N];
    int room = cs->capacity - cs->count;
    if (count > room) count = room;
    int affordable = (M[tile] + N[tile]) / len;
    if (count > affordable) count = affordable;
    if (count <= 0) return 0;

    /* Pay letters: monomer first, then nutrient */
    int need = count * len;
    int fromM = need < M[tile] ? need : M[tile];
    M[tile] -= fromM;
    N[tile] -= need - fromM;
    e->total[FIELD_M] -= fromM;
    e->total[FIELD_N] -= need - fromM;

    /* Open a gap at the end of this tile's range; later tiles shift by `count` */
    int at = cs->tileStart[tile + 1], tail = cs->count - at;
    ChainArrays *a = &cs->a;
    memmove(a->x + at + count,    a->x + at,    sizeof(float) * (size_t)tail);
    memmove(a->y + at + count,    a->y + at,    sizeof(float) * (size_t)tail);
    memmove(a->seq + at + count,  a->seq + at,  sizeof(uint64_t) * (size_t)tail);
    memmove(a->len + at + count,  a->len + at,  (size_t)tail);
    memmove(a->abil + at + count, a->abil + at, (size_t)tail);
    memmove(a->ves + at + count,  a->ves + at,  sizeof(int32_t) * (size_t)tail);
    memmove(a->dup + at + count,  a->dup + at,  (size_t)tail);
    for (int c = tile + 1; c <= FIELD_TILES; c++) cs->tileStart[c] += count;

    uint8_t abil = ChainAbilities(seq, len);
    float cx = (float)(tile % FIELD_W), cy = (float)(tile / FIELD_W);
    for (int i = 0; i < count; i++) {
        uint32_t h = Hash32((uint32_t)i, seed, 23u);
        a->x[at + i]    = cx + (float)(h & 0xFFFFu) / 65536.0f;
        a->y[at + i]    = cy + (float)(h >> 16) / 65536.0f;
        a->seq[at + i]  = seq;
        a->len[at + i]  = (uint8_t)len;
        a->abil[at + i] = abil;
        a->ves[at + i]  = -1;
        a->dup[at + i]  = 0;
    }
    cs->count   += count;
    cs->letters += need;
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        uint32_t q = ABIL_Q(abil, ab);
        if (q) cs->withAbility[ab][q - 1] += count;
    }
    return count;
}

/* ── Movement ──────────────────────────────────────────────── */

static inline int TileIndex(float x, float y) {
    int cx = (int)x, cy = (int)y;
    if (cx < 0) cx = 0; else if (cx >= FIELD_W) cx = FIELD_W - 1;
    if (cy < 0) cy = 0; else if (cy >= FIELD_H) cy = FIELD_H - 1;
    return cy * FIELD_W + cx;
}

static inline float WrapX(float x) {
    if (x < 0.0f) x += FIELD_W;
    if (x >= (float)FIELD_W) x -= FIELD_W;
    if (x < 0.0f || x >= (float)FIELD_W) x = 0.0f;
    return x;
}

void ChainMove(ChainSys *cs, const Env *e, const VesSys *vs, uint32_t tick) {
    const float flow = e->p.currentStrength * FIXED_DT;
    /* Jiggle per length (table: no sqrt per chain). Uniform noise ×1.732 matches the std. */
    float jigLen[CHAIN_MAX_LEN + 1];
    for (int l = 0; l <= CHAIN_MAX_LEN; l++)
        jigLen[l] = cs->p.jiggle * sqrtf(FIXED_DT) * 1.732f * sqrtf(2.0f / (float)(l < 2 ? 2 : l));
    const float sink = cs->p.sink * FIXED_DT;
    const float yMax = (float)FIELD_H - 0.001f;
    /* Thermophoresis: drift = -thermo · len · ∇heat. heat's gradient is the static
       plume/light gradients times this tick's global factors (see EnvHeat). */
    const float thA = cs->p.thermo * FIXED_DT * e->cyc.heat * e->p.ventHeat * e->cyc.vent;
    const float thB = cs->p.thermo * FIXED_DT * e->cyc.heat * e->p.sunHeat * e->cyc.day;
    const float thMax = 0.5f;   /* max drift per tick, tiles (stability) */
    const bool thermo = cs->p.thermo > 0.0f;
    const VesArrays *va = &vs->a;
    ChainArrays *a = &cs->a;
    int n = cs->count, i;

#pragma omp parallel for schedule(static)
    for (i = 0; i < n; i++) {
        float x = a->x[i], y = a->y[i];
        uint32_t h = Hash32((uint32_t)i, tick, 7u);
        float jig = jigLen[a->len[i]];
        float jx = ((float)(h & 0xFFFFu) * (1.0f / 65535.0f) - 0.5f) * 2.0f * jig;
        float jy = ((float)(h >> 16)     * (1.0f / 65535.0f) - 0.5f) * 2.0f * jig;
        int v = a->ves[i];
        if (v >= 0) {
            /* Enclosed: ride along with the vesicle, jiggle inside, stay within 0.7 r */
            float vx = va->x[v], vy = va->y[v], lim = 0.7f * va->r[v];
            float ox = x + va->dx[v] + jx - vx, oy = y + va->dy[v] + jy - vy;
            if (ox >  FIELD_W * 0.5f) ox -= FIELD_W;
            if (ox < -FIELD_W * 0.5f) ox += FIELD_W;
            float d2 = ox * ox + oy * oy;
            if (d2 > lim * lim) {   /* sqrt only for chains pushed against the membrane */
                float k = lim / sqrtf(d2);
                ox *= k; oy *= k;
            }
            x = WrapX(vx + ox);
            y = vy + oy;
        } else {
            int c  = TileIndex(x, y);
            int cx = c % FIELD_W, cy = c / FIELD_W;
            int cw = cy * FIELD_W + (cx == 0 ? FIELD_W - 1 : cx - 1);
            float u  = 0.5f * (e->faceE[c] + e->faceE[cw]);
            float vv = 0.5f * (e->faceS[c] + (cy > 0 ? e->faceS[c - FIELD_W] : 0.0f));
            float tx = 0.0f, ty = 0.0f;
            if (thermo) {
                float L = (float)a->len[i];
                tx = -L * thA * e->plumeGx[c];
                ty = -L * (thA * e->plumeGy[c] + thB * e->lightGy[c]);
                tx = fminf(fmaxf(tx, -thMax), thMax);
                ty = fminf(fmaxf(ty, -thMax), thMax);
            }
            x = WrapX(x + u * flow + jx + tx);
            y += vv * flow + jy + sink + ty;
        }
        if (y < 0.0f) y = 0.0f;
        if (y > yMax) y = yMax;
        a->x[i] = x;
        a->y[i] = y;
    }
}

/* ── Sort (counting sort by key, a → b) ──────────────────────── */
/* Key = tile for free chains, FIELD_TILES + (vesicle's b index) for enclosed
   chains, so each vesicle's chains are contiguous in b. */

static inline void CopyChain(ChainArrays *b, int p, const ChainArrays *a, int i) {
    b->x[p] = a->x[i]; b->y[p] = a->y[i];
    b->seq[p] = a->seq[i]; b->len[p] = a->len[i]; b->abil[p] = a->abil[i]; b->dup[p] = a->dup[i];
    b->ves[p] = a->ves[i];
}

static inline int SortKey(const ChainArrays *a, int i, const int32_t *posOf) {
    int v = a->ves[i];
    return v < 0 ? TileIndex(a->x[i], a->y[i]) : FIELD_TILES + posOf[v];
}

static void ChainSortSerial(ChainSys *cs, int nKeys, const int32_t *posOf) {
    int32_t *start = cs->sortStart;
    memset(start, 0, sizeof(int32_t) * ((size_t)nKeys + 1));
    const ChainArrays *a = &cs->a;
    int n = cs->count;

    for (int i = 0; i < n; i++) {
        int c = SortKey(a, i, posOf);
        cs->tileOf[i] = c;
        start[c]++;
    }
    for (int c = 1; c < nKeys; c++) start[c] += start[c - 1];
    start[nKeys] = n;
    for (int i = n - 1; i >= 0; i--) CopyChain(&cs->b, --start[cs->tileOf[i]], a, i);
}

/* Parallel stable counting sort:
   1. each thread counts the keys of its contiguous slice of chains (own histogram);
   2. each thread sums a block of keys over all histograms; a serial prefix over
      the few block sums gives each block's base; the block then turns the
      histograms into write offsets (key-major, thread-minor = stable order);
   3. each thread scatters its slice using its own offsets.
   Output is identical to the serial sort for any thread count. */
void ChainSort(ChainSys *cs, const VesSys *vs) {
    int n = cs->count;
    int nKeys = FIELD_TILES + vs->count;
    const int32_t *posOf = vs->posOf;
    if (n < PARALLEL_SORT_MIN || cs->sortThreads < 2) {
        ChainSortSerial(cs, nKeys, posOf);
        return;
    }
    const ChainArrays *a = &cs->a;
    ChainArrays *b = &cs->b;
    int32_t *start = cs->sortStart, *block = cs->sortBlock, *hist = cs->sortHist;
    const size_t stride = (size_t)cs->maxKeys;
    int maxT = cs->sortThreads;

#pragma omp parallel num_threads(maxT)
    {
#ifdef _OPENMP
        int t = omp_get_thread_num(), nt = omp_get_num_threads();
#else
        int t = 0, nt = 1;
#endif
        int lo = (int)((int64_t)n * t / nt), hi = (int)((int64_t)n * (t + 1) / nt);
        int cLo = (int)((int64_t)nKeys * t / nt), cHi = (int)((int64_t)nKeys * (t + 1) / nt);
        int32_t *h = hist + (size_t)t * stride;

        memset(h, 0, sizeof(int32_t) * (size_t)nKeys);
        for (int i = lo; i < hi; i++) {
            int c = SortKey(a, i, posOf);
            cs->tileOf[i] = c;
            h[c]++;
        }
#pragma omp barrier
        /* Block totals per key. Loops run thread-outer / key-inner so each
           histogram is streamed sequentially: histograms a power-of-two-ish
           distance apart make a key-outer loop hit the same cache set 20 times
           in a row and thrash (measured 2.9 ms vs 0.26 ms at 934k chains). */
        int32_t *run = cs->sortRun;
        for (int c = cLo; c < cHi; c++) run[c] = 0;
        for (int tt = 0; tt < nt; tt++) {
            const int32_t *ht = hist + (size_t)tt * stride;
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
        int32_t acc = block[t];
        for (int c = cLo; c < cHi; c++) {
            int32_t v = run[c];
            start[c] = run[c] = acc;
            acc += v;
        }
        for (int tt = 0; tt < nt; tt++) {
            int32_t *ht = hist + (size_t)tt * stride;
            for (int c = cLo; c < cHi; c++) {
                int32_t v = ht[c];
                ht[c] = run[c];
                run[c] += v;
            }
        }
#pragma omp barrier
        for (int i = lo; i < hi; i++) CopyChain(b, h[cs->tileOf[i]]++, a, i);
    }
    start[nKeys] = n;
}

/* ── Reactions (per tile, parallel over rows) ────────────────── */
/* Each tile touches only its own field values, its free chains, and the
   vesicles centred in it with their chains, so rows run in parallel without
   races. Births are limited by per-row budgets so totals never exceed capacity. */

typedef struct {
    const ChainParams *p;
    float    dt;
    int      tagLen;
    uint64_t tagMask;
    int      rowBudget;
    float    heat;       /* temperature cycle: breakage × heat */
    float    copyMul;    /* copying × (2 - heat) */
    float    conc;       /* wet/dry cycle: elongation × conc */
    float    melt;       /* duplex separation per tick at heat (before the vent factor) */
    bool     comp;       /* complementary copying on */
} ChemCtx;

/* Ligase strength of a group: exact motif 1, one mismatch 0.5 */
static float GroupLigase(const ChainArrays *b, int gs, int ge) {
    int q = 0;
    for (int i = gs; i < ge; i++) q += b->dup[i] ? 0 : (int)ABIL_Q(b->abil[i], ABIL_LIGASE);
    return 0.5f * (float)q;
}

/* Chemistry of chain k whose partners are b[gs..ge) (its tile's free chains or
   its vesicle's chains). Monomer comes from *pm, breakdown goes to *pn,
   synthase output to *psyn (tile L when free, vesicle membrane when enclosed).
   *lig caches the group's ligase strength (< 0 = not computed yet: counted
   lazily at the group's first break, so groups without breaks pay nothing). */
static inline void ChainChem(ChainSys *cs, const ChemCtx *cx, uint32_t tick, int k, int gs, int ge,
                             int32_t *pm, int32_t *pn, int32_t *psyn, float light, float breakMul,
                             float meltP, float *lig, int *births, int *out, int64_t *rs) {
    const ChainParams *p = cx->p;
    const float dt = cx->dt;
    ChainArrays *b = &cs->b;
    int      len  = b->len[k];
    uint64_t seq  = b->seq[k];
    uint8_t  abil = b->abil[k];
    int32_t  m = *pm;
    Rng r;
    RngSeed(&r, ((uint64_t)tick << 32) ^ (uint64_t)(uint32_t)k ^ 0xC0FFEEull);

    cs->alive[k]    = 1;
    cs->childLen[k] = 0;
    cs->childDup[k] = 0;

    /* Duplex: a paired strand comes free with heat (and near vents) */
    bool paired = b->dup[k] != 0;
    if (paired && RngFloat(&r) < meltP) {
        b->dup[k] = 0;
        paired = false;
        rs[RS_MELT]++;
    }

    /* Breakage (hydrolysis, UV): splits at a random bond */
    float pb = p->breakRate * breakMul * cx->heat * dt * (float)(len - 1) * (1.0f + p->lightBreak * light);
    uint32_t qs = ABIL_Q(abil, ABIL_STABILIZER);
    if (qs) pb *= qs == 2 ? p->stabilizer : 0.5f * (1.0f + p->stabilizer);
    if (RngFloat(&r) < pb) {
        /* Ligase repair: the nick is sealed before the pieces drift apart */
        if (p->ligase > 0.0f) {
            if (*lig < 0.0f) *lig = GroupLigase(b, gs, ge);
            float a = p->ligase * *lig;
            if (a > 0.0f && RngFloat(&r) * (a + 1.0f) < a) {
                rs[RS_REPAIR]++;
                (*out)++;
                return;   /* one event per chain per tick */
            }
        }
        int cut = RngInt(&r, 1, len - 1);
        int rl  = len - cut;
        rs[RS_BREAKS]++;
        if (cut < CHAIN_MIN_LEN) {
            cs->alive[k] = 0;
            *pn += cut;
        } else {
            b->seq[k]  = seq & LenMask(cut);
            b->len[k]  = (uint8_t)cut;
            b->abil[k] = ChainAbilities(b->seq[k], cut);
            (*out)++;
        }
        if (rl < CHAIN_MIN_LEN) {
            *pn += rl;
        } else if (*births < cx->rowBudget) {
            cs->childSeq[k] = seq >> (2 * cut);
            cs->childLen[k] = (uint8_t)rl;
            cs->childDup[k] = (uint8_t)paired;   /* pieces of a duplex stay paired */
            (*births)++; (*out)++;
        } else {
            *pn += rl;
            rs[RS_DROPPED]++;
        }
        return;   /* one event per chain per tick */
    }
    /* End fraying: a terminal letter falls off (either end), back to N */
    float pf = p->fray * dt * 2.0f;
    if (qs) pf *= qs == 2 ? p->stabilizer : 0.5f * (1.0f + p->stabilizer);
    if (RngFloat(&r) < pf) {
        (*pn)++;
        if (len - 1 < CHAIN_MIN_LEN) {
            cs->alive[k] = 0;
            *pn += len - 1;
        } else {
            uint64_t ns = (RngU32(&r) & 1u) ? (seq >> 2) : (seq & LenMask(len - 1));
            b->seq[k]  = ns;
            b->len[k]  = (uint8_t)(len - 1);
            b->abil[k] = ChainAbilities(ns, len - 1);
            (*out)++;
        }
        rs[RS_FRAY]++;
        return;
    }
    (*out)++;   /* survives */

    /* Elongation: picks up a random letter from local monomer */
    if (len < CHAIN_MAX_LEN && m > 0 && RngFloat(&r) < p->elongRate * cx->conc * dt * (float)m) {
        seq |= (uint64_t)(RngU32(&r) & 3u) << (2 * len);
        len++;
        m--;
        b->seq[k] = seq; b->len[k] = (uint8_t)len;
        b->abil[k] = abil = ChainAbilities(seq, len);
        rs[RS_ELONG]++;
    }

    /* A paired strand can't fold: no catalysis */
    if (paired) { *pm = m; return; }

    /* Synthase: M → L (into the membrane when enclosed) */
    uint32_t qy = ABIL_Q(abil, ABIL_SYNTHASE);
    if (qy && m > 0 && RngFloat(&r) < p->synthRate * dt * (qy == 2 ? 1.0f : 0.5f)) {
        m--; (*psyn)++;
        rs[RS_SYNTH]++;
    }

    /* Replicase: copy a random chain of the same group (maybe itself) */
    uint32_t qr = ABIL_Q(abil, ABIL_REPLICASE);
    if (qr) {
        int t  = gs + RngInt(&r, 0, ge - gs - 1);
        int tl = b->len[t];
        float pc = p->copyRate * cx->copyMul * dt * (qr == 2 ? 1.0f : 0.5f) / (float)tl;
        uint64_t ts = b->seq[t];
        if (t == k) pc *= p->selfCopy;
        else if (cx->tagLen > 0 &&
                 (tl < cx->tagLen ||
                  (((ts ^ seq) & cx->tagMask) &&                                   /* own tag */
                   (!cx->comp || ((ts ^ seq ^ 0x5555555555555555ull) & cx->tagMask)))))  /* or its complement */
            pc *= p->tagMiss;
        if (b->dup[t]) pc = 0.0f;   /* a paired template is not accessible */
        if (m >= tl && RngFloat(&r) < pc) {
            if (*births < cx->rowBudget) {
                uint64_t cseq = cx->comp ? ChainComplement(ts, tl) : ts;
                int mutated = 0;
                for (int i = 0; i < tl; i++) {
                    if (RngFloat(&r) < p->mutation) {
                        cseq = (cseq & ~(3ull << (2 * i))) | ((uint64_t)(RngU32(&r) & 3u) << (2 * i));
                        mutated = 1;
                    }
                }
                cs->childSeq[k] = cseq;
                cs->childLen[k] = (uint8_t)tl;
                if (cx->comp) {
                    /* The new strand stays paired to its template. Writing b->dup[t] is
                       race-free: t is in this group, processed by this thread. */
                    cs->childDup[k] = 1;
                    b->dup[t] = 1;
                }
                m -= tl;
                (*births)++; (*out)++;
                if (ABIL_Q(b->abil[t], ABIL_REPLICASE)) rs[RS_COPY_REP]++;
                else                                    rs[RS_COPY_OTHER]++;
                if (mutated) rs[RS_MUTANTS]++;
            } else {
                rs[RS_DROPPED]++;
            }
        }
    }
    *pm = m;
}

/* heat^meltExp lookup: heat in [0, HEAT_LUT_MAX] */
#define HEAT_LUT_N    1024
#define HEAT_LUT_MAX  8.0f

/* Stochastic integer amount for an expected value x >= 0 */
static inline int32_t SRound(float x, Rng *r) {
    return x <= 0.0f ? 0 : StochRound(x, RngU32(r));
}

void ChainReact(ChainSys *cs, VesSys *vs, Env *e, uint32_t tick) {
    const ChainParams *p = &cs->p;
    const VesParams *vp = &vs->p;
    const float dt = FIXED_DT;
    ChemCtx cx;
    cx.p = p; cx.dt = dt;
    cx.tagLen = (int)p->tagLen;
    cx.tagMask = LenMask(cx.tagLen < 0 ? 0 : cx.tagLen);
    cx.rowBudget = (cs->capacity - cs->count) / FIELD_H;
    cx.heat = 1.0f;      /* per tile below */
    cx.copyMul = 1.0f;
    cx.conc = e->cyc.conc;
    cx.comp = p->complement >= 0.5f;
    cx.melt = p->melt * dt;
    /* heat^meltExp lookup (rebuilt per tick: no powf per tile) */
    float meltLut[HEAT_LUT_N + 1];
    for (int i = 0; i <= HEAT_LUT_N; i++)
        meltLut[i] = cx.melt * powf((float)i * (HEAT_LUT_MAX / HEAT_LUT_N), p->meltExp);
    const float day = e->cyc.day;
    const int vesBudget = (vs->capacity - vs->count) / FIELD_H;
    const int32_t formL = (int32_t)vp->formL, formLipid = (int32_t)vp->formLipid;
    const int32_t divLipid = (int32_t)(vp->divide * vp->formLipid);
    const int32_t burstLipid = (int32_t)(vp->burst * vp->formLipid);
    const float decayM = e->p.reactions[RX_MONOMER_DECAY].rate;   /* × local heat */
    const float memDecay = vp->decay;                             /* × local heat */
    const float formP = vp->formRate * e->cyc.conc * dt;
    /* Short chains leak through the membrane; per vesicle the rate and the length
       limit scale with its pM (24-bit threshold on a hash) */
    const float leakDt = vp->leak * dt;
    const float costA = 1.0f - vp->permCost, costB = vp->permCost * (1.0f / 3.0f);
    VesArrays *vb = &vs->b;
    int32_t *N = e->field[FIELD_N], *M = e->field[FIELD_M], *L = e->field[FIELD_L];
    int y;

#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        int64_t *rs = &cs->rowStats[y * RS_COUNT];
        for (int i = 0; i < RS_COUNT; i++) rs[i] = 0;
        VesRowBegin(vs, y);
        int births = 0, out = 0, vBirths = 0, vOut = 0;

        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            int s = cs->sortStart[c], end = cs->sortStart[c + 1];
            int32_t n = N[c], m = M[c], l = L[c];
            float light = e->light[c] * day;   /* UV follows the day cycle */
            float ligF = -1.0f;   /* free group's ligase strength, lazy */
            /* Local temperature: hot plumes separate duplexes, cool water copies */
            const float heat = EnvHeat(e, c);
            ChemCtx tcx = cx;
            tcx.heat = heat;
            tcx.copyMul = EnvCopyFactor(heat);
            float hi = heat * (HEAT_LUT_N / HEAT_LUT_MAX);
            int hk = hi < (float)HEAT_LUT_N ? (int)hi : HEAT_LUT_N;
            float meltP = meltLut[hk];

            /* Vesicle formation: lipid self-assembles into a bubble where L is high */
            vs->formed[c] = 0;
            if (formLipid > 0 && l >= formL && l >= formLipid) {
                uint32_t h = Hash32((uint32_t)c, tick, 43u);
                if ((float)(h >> 8) * (1.0f / 16777216.0f) < formP) {
                    if (vBirths < vesBudget) {
                        l -= formLipid;
                        vs->formed[c] = 1;
                        vBirths++; vOut++;
                        rs[RS_VFORM]++;
                    } else {
                        rs[RS_VDROP]++;
                    }
                }
            }

            /* Spontaneous polymerization (free water only): rate ∝ M² */
            cs->dimer[c] = 0;
            if (m >= 2) {
                uint32_t h = Hash32((uint32_t)c, tick, 11u);
                float pd = p->polyRate * cx.conc * dt * (float)m * (float)m;
                if ((float)(h >> 8) * (1.0f / 16777216.0f) < pd) {
                    if (births < cx.rowBudget) {
                        m -= 2;
                        cs->dimer[c] = (uint8_t)(0x10u | (h & 0xFu));
                        births++; out++;
                        rs[RS_DIMERS]++;
                    } else {
                        rs[RS_DROPPED]++;
                    }
                }
            }

            /* Free chains */
            uint32_t capThresh = (uint32_t)(vp->capture * 16777216.0f);
            for (int k = s; k < end; k++) {
                cs->vtag[k] = VTAG_FREE;
                cs->ctag[k] = VTAG_FREE;
                if (vs->formed[c] && (Hash32((uint32_t)k, tick, 47u) >> 8) < capThresh) {
                    /* Captured by the new vesicle: no chemistry this tick */
                    cs->alive[k] = 1;
                    cs->childLen[k] = 0;
                    cs->vtag[k] = VTAG_FORMED | c;
                    out++;
                    continue;
                }
                ChainChem(cs, &tcx, tick, k, s, end, &m, &n, &l, light, 1.0f, meltP, &ligF, &births, &out, rs);
            }

            /* Vesicles centred in this tile, and their chains */
            for (int sv = vs->sortStart[c]; sv < vs->sortStart[c + 1]; sv++) {
                int32_t lip = vb->lipid[sv], vm = vb->m[sv], vn = vb->n[sv];
                const float pN = vb->pN[sv], pM = vb->pM[sv], pL = vb->pL[sv];
                Rng r;
                RngSeed(&r, ((uint64_t)tick << 32) ^ (uint64_t)(uint32_t)sv ^ 0xFE51C1Eull);

                /* Monomer and nutrient cross the membrane toward equal amounts,
                   each at this vesicle's own permeability */
                float d = vp->perm * pM * dt * (float)(m - vm);
                int32_t di = d >= 0.0f ? SRound(d, &r) : -SRound(-d, &r);
                if (di > m) di = m;
                if (di < -vm) di = -vm;
                m -= di; vm += di;
                d = vp->permN * pN * dt * (float)(n - vn);
                di = d >= 0.0f ? SRound(d, &r) : -SRound(-d, &r);
                if (di > n) di = n;
                if (di < -vn) di = -vn;
                n -= di; vn += di;
                /* Membrane takes up free lipid of the tile (× pL) */
                float nc = (float)vb->nChains[sv];   /* contents at the last commit */
                float osm = vp->osmotic > 0.0f ? nc / (nc + vp->osmotic) : 1.0f;
                int32_t up = SRound(vp->uptake * pL * osm * dt * (float)l, &r);
                if (up > l) up = l;
                l -= up; lip += up;
                /* Membrane decays to tile N, faster when leaky (stability trade-off);
                   internal monomer decays to internal N */
                float stab = costA + costB * (pN + pM + pL);
                int32_t dl = SRound(memDecay * heat * stab * dt * (float)lip, &r);
                int32_t dm = SRound(decayM * heat * dt * (float)vm, &r);
                lip -= dl; n += dl;
                vm -= dm; vn += dm;
                /* Leak of short chains: longer and more often through leaky membranes */
                const int leakLen = (int)(vp->leakLen * pM + 0.5f);
                float leakP = leakDt * pM; if (leakP > 1.0f) leakP = 1.0f;
                const uint32_t leakThresh = (uint32_t)(leakP * 16777215.0f);

                int gs = cs->sortStart[FIELD_TILES + sv], ge = cs->sortStart[FIELD_TILES + sv + 1];
                float ligV = -1.0f;
                vs->divides[sv] = 0;
                if (lip < burstLipid) {
                    /* Burst: membrane back to free lipid, contents released */
                    vs->alive[sv] = 0;
                    l += lip; m += vm; n += vn;
                    rs[RS_VBURST]++;
                    for (int k = gs; k < ge; k++) {
                        cs->alive[k] = 1; cs->childLen[k] = 0;
                        cs->vtag[k] = cs->ctag[k] = VTAG_FREE;
                        out++;
                    }
                    continue;
                }
                vs->alive[sv] = 1;
                vOut++;
                if (lip >= divLipid) {
                    if (vBirths < vesBudget) {
                        vs->divides[sv] = 1;
                        vBirths++; vOut++;
                        rs[RS_VDIV]++;
                    } else {
                        rs[RS_VDROP]++;
                    }
                }
                for (int k = gs; k < ge; k++) {
                    ChainChem(cs, &tcx, tick, k, gs, ge, &vm, &vn, &lip, light, vp->shield, meltP, &ligV, &births, &out, rs);
                    uint32_t h = Hash32((uint32_t)k, tick, 53u);
                    bool div = vs->divides[sv] != 0;
                    bool lk = (h >> 8) < leakThresh;
                    int cl = cs->childLen[k];
                    cs->vtag[k] = (lk && cs->b.len[k] <= leakLen) ? VTAG_FREE
                                : (div && (h & 1u)) ? (sv | VTAG_DAUGHTER) : sv;
                    cs->ctag[k] = (lk && cl > 0 && cl <= leakLen) ? VTAG_FREE
                                : (div && (h & 2u)) ? (sv | VTAG_DAUGHTER) : sv;
                }
                if (vs->divides[sv]) {
                    vs->dLipid[sv] = lip / 2;  lip -= vs->dLipid[sv];
                    vs->dM[sv]     = vm / 2;   vm  -= vs->dM[sv];
                    vs->dN[sv]     = vn / 2;   vn  -= vs->dN[sv];
                }
                vb->lipid[sv] = lip;
                vb->m[sv]     = vm;
                vb->n[sv]     = vn;
            }

            rs[RS_DN] += n - N[c];
            rs[RS_DM] += m - M[c];
            rs[RS_DL] += l - L[c];
            N[c] = n; M[c] = m; L[c] = l;
        }
        rs[RS_OUT] = out;
        VesRowOut(vs, y, vOut);
    }
}

/* ── Commit (b + births → a, in tile order) ──────────────────── */

static inline int32_t RemapVes(const VesSys *vs, int32_t tag) {
    if (tag < 0) return -1;
    if (tag & VTAG_FORMED)   return vs->formedIdx[tag & VTAG_INDEX];
    if (tag & VTAG_DAUGHTER) return vs->daughterIdx[tag & VTAG_INDEX];
    return vs->newIdx[tag];
}

static inline void WriteChain(ChainArrays *a, VesArrays *va, int o, float x, float y, uint64_t seq,
                              int len, uint8_t abil, int32_t ves, uint8_t dup, int64_t *rs) {
    a->x[o] = x; a->y[o] = y;
    a->seq[o] = seq; a->len[o] = (uint8_t)len; a->abil[o] = abil; a->ves[o] = ves; a->dup[o] = dup;
    rs[RS_LETTERS] += len;
    rs[RS_DUPLEX] += dup;
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        uint32_t q = ABIL_Q(abil, ab);
        if (q) rs[RS_ABIL + ab * 2 + (q - 1)]++;
    }
    if (ves >= 0) {
        /* Vesicle contents summary; the vesicle belongs to this row (race-free) */
        rs[RS_ENCLOSED]++;
        va->nChains[ves]++;
        uint8_t va0 = va->abil[ves], merged = va0;
        for (int ab = 0; ab < ABIL_COUNT; ab++) {
            uint32_t q = ABIL_Q(abil, ab);
            if (q > ABIL_Q(merged, ab)) merged = (uint8_t)((merged & ~(3u << (2 * ab))) | (q << (2 * ab)));
        }
        va->abil[ves] = merged;
    }
}

/* Write chain k of b (survivor and child) */
static inline void CommitChain(ChainSys *cs, VesSys *vs, int k, int x, int y, int *o,
                               uint32_t tick, int64_t *rs) {
    const ChainArrays *b = &cs->b;
    ChainArrays *a = &cs->a;
    if (cs->alive[k])
        WriteChain(a, &vs->a, (*o)++, b->x[k], b->y[k], b->seq[k], b->len[k], b->abil[k],
                   RemapVes(vs, cs->vtag[k]), b->dup[k], rs);
    if (cs->childLen[k]) {
        uint32_t h = Hash32((uint32_t)k, tick, 17u);
        float nx = b->x[k] + ((float)(h & 0xFFu) / 255.0f - 0.5f) * 0.4f;
        float ny = b->y[k] + ((float)((h >> 8) & 0xFFu) / 255.0f - 0.5f) * 0.4f;
        int32_t ves = RemapVes(vs, cs->ctag[k]);
        if (ves < 0) {   /* free child stays in its parent's tile */
            nx = fminf(fmaxf(nx, (float)x), (float)x + 0.999f);
            ny = fminf(fmaxf(ny, (float)y), (float)y + 0.999f);
        } else {         /* enclosed: the next move pulls it inside its vesicle */
            nx = WrapX(nx);
            ny = fminf(fmaxf(ny, 0.0f), (float)FIELD_H - 0.001f);
        }
        uint64_t sq = cs->childSeq[k];
        int ln = cs->childLen[k];
        WriteChain(a, &vs->a, (*o)++, nx, ny, sq, ln, ChainAbilities(sq, ln), ves, cs->childDup[k], rs);
    }
}

void ChainCommit(ChainSys *cs, VesSys *vs, uint32_t tick) {
    /* Row output offsets (serial prefix over rows: deterministic) */
    cs->rowOut[0] = 0;
    for (int y = 0; y < FIELD_H; y++)
        cs->rowOut[y + 1] = cs->rowOut[y] + (int32_t)cs->rowStats[y * RS_COUNT + RS_OUT];
    int total = cs->rowOut[FIELD_H];
    assert(total <= cs->capacity);
    ChainArrays *a = &cs->a;
    int y;

#pragma omp parallel for schedule(dynamic, 4)
    for (y = 0; y < FIELD_H; y++) {
        int64_t *rs = &cs->rowStats[y * RS_COUNT];
        int o = cs->rowOut[y];
        for (int x = 0; x < FIELD_W; x++) {
            int c = y * FIELD_W + x;
            cs->tileStart[c] = o;
            for (int k = cs->sortStart[c]; k < cs->sortStart[c + 1]; k++)
                CommitChain(cs, vs, k, x, y, &o, tick, rs);
            if (cs->dimer[c]) {
                uint32_t h = Hash32((uint32_t)c, tick, 19u);
                uint64_t sq = (uint64_t)(cs->dimer[c] & 0xFu);
                WriteChain(a, &vs->a, o++, (float)x + (float)(h & 0xFFFFu) / 65536.0f,
                           (float)y + (float)(h >> 16) / 65536.0f, sq, 2, ChainAbilities(sq, 2), -1, 0, rs);
            }
            for (int sv = vs->sortStart[c]; sv < vs->sortStart[c + 1]; sv++)
                for (int k = cs->sortStart[FIELD_TILES + sv]; k < cs->sortStart[FIELD_TILES + sv + 1]; k++)
                    CommitChain(cs, vs, k, x, y, &o, tick, rs);
        }
        assert(o == cs->rowOut[y + 1]);
    }
    cs->tileStart[FIELD_TILES] = total;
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
    cs->ev.repairs         = sum[RS_REPAIR];
    cs->ev.melts           = sum[RS_MELT];
    cs->duplexed           = sum[RS_DUPLEX];
    cs->ev.vesFormed       = sum[RS_VFORM];
    cs->ev.vesDivided      = sum[RS_VDIV];
    cs->ev.vesBurst        = sum[RS_VBURST];
    cs->ev.vesDropped      = sum[RS_VDROP];
    cs->fieldDelta[FIELD_N] = sum[RS_DN];
    cs->fieldDelta[FIELD_M] = sum[RS_DM];
    cs->fieldDelta[FIELD_L] = sum[RS_DL];
    cs->letters  = sum[RS_LETTERS];
    cs->enclosed = sum[RS_ENCLOSED];
    for (int ab = 0; ab < ABIL_COUNT; ab++) {
        cs->withAbility[ab][0] = (int32_t)sum[RS_ABIL + ab * 2 + 0];
        cs->withAbility[ab][1] = (int32_t)sum[RS_ABIL + ab * 2 + 1];
    }
}
