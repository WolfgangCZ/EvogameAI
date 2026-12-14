#include "bench.h"
#include "sim.h"
#include "params.h"
#include "rng.h"
#include "timer.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#ifdef _OPENMP
#include <omp.h>
#endif

/* Copies accumulated since the last report line (averaged over the interval). */
static long long s_copyRep, s_copyOther, s_reportTicks, s_vesDiv, s_breaks, s_repairs, s_melts;

static void AccumulateReport(const Simulation *s) {
    s_copyRep   += s->chains.ev.copiesReplicase;
    s_copyOther += s->chains.ev.copiesOther;
    s_vesDiv    += s->chains.ev.vesDivided;
    s_breaks    += s->chains.ev.breaks;
    s_repairs   += s->chains.ev.repairs;
    s_melts     += s->chains.ev.melts;
    s_reportTicks++;
}

/* One progress line: sim time, chain population, ability counts, copy rates. */
static void PrintReport(const Simulation *s) {
    const ChainSys *cs = &s->chains;
    double sec = s_reportTicks > 0 ? s_reportTicks * FIXED_DT : 1.0;
    printf("  t=%6.0fs chains %8d len %.2f | rep %5d/%6d syn %5d/%6d stab %6d/%7d lig %6d/%7d | copies/s rep %5.0f other %5.0f"
           " | break/s %5.0f repaired %5.0f | paired %4.1f%% melt/s %5.0f\n",
           s->tick * FIXED_DT, cs->count, cs->count ? (double)cs->letters / cs->count : 0.0,
           cs->withAbility[ABIL_REPLICASE][1], cs->withAbility[ABIL_REPLICASE][0],
           cs->withAbility[ABIL_SYNTHASE][1], cs->withAbility[ABIL_SYNTHASE][0],
           cs->withAbility[ABIL_STABILIZER][1], cs->withAbility[ABIL_STABILIZER][0],
           cs->withAbility[ABIL_LIGASE][1], cs->withAbility[ABIL_LIGASE][0],
           s_copyRep / sec, s_copyOther / sec, s_breaks / sec, s_repairs / sec,
           cs->count ? 100.0 * (double)cs->duplexed / cs->count : 0.0, s_melts / sec);
    const VesSys *vs = &s->ves;
    printf("           vesicles %6d enclosed %7lld | with rep %4d/%5d syn %4d/%5d lig %4d/%5d | divisions/s %.1f"
           " | pNML %.2f %.2f %.2f syn %.2f %.2f %.2f\n",
           vs->count, (long long)vs->enclosed,
           vs->withAbility[ABIL_REPLICASE][1], vs->withAbility[ABIL_REPLICASE][0],
           vs->withAbility[ABIL_SYNTHASE][1], vs->withAbility[ABIL_SYNTHASE][0],
           vs->withAbility[ABIL_LIGASE][1], vs->withAbility[ABIL_LIGASE][0],
           s_vesDiv / sec, vs->avgP[0], vs->avgP[1], vs->avgP[2],
           vs->avgPSyn[0], vs->avgPSyn[1], vs->avgPSyn[2]);
    s_vesDiv = s_breaks = s_repairs = s_melts = 0;
    s_copyRep = s_copyOther = s_reportTicks = 0;
    fflush(stdout);
}

/* Densest tile: how many chains, and what they are (identical copies =
   replication; many different short ones = spontaneous junk). */
static void PrintDensestTile(const Simulation *s) {
    const ChainSys *cs = &s->chains;
    int best = 0, bestN = -1;
    for (int t = 0; t < FIELD_TILES; t++) {
        int n = cs->tileStart[t + 1] - cs->tileStart[t];
        if (n > bestN) { bestN = n; best = t; }
    }
    /* A negative amount anywhere would mean matter was created (a bug) */
    int32_t minV[FIELD_COUNT];
    int64_t mSum = 0;
    for (int f = 0; f < FIELD_COUNT; f++) {
        minV[f] = INT32_MAX;
        for (int t = 0; t < FIELD_TILES; t++) if (s->env.field[f][t] < minV[f]) minV[f] = s->env.field[f][t];
    }
    for (int t = 0; t < FIELD_TILES; t++) mSum += s->env.field[FIELD_M][t];
    printf("  field minimum N %d M %d L %d (negative = bug); average M per tile %.1f\n",
           minV[FIELD_N], minV[FIELD_M], minV[FIELD_L], (double)mSum / FIELD_TILES);
    if (bestN <= 0) return;
    int k0 = cs->tileStart[best], rep = 0, letters = 0, topCount = 0;
    uint64_t topSeq = 0; int topLen = 0;
    for (int k = k0; k < k0 + bestN; k++) {
        letters += cs->a.len[k];
        if (ABIL_Q(cs->a.abil[k], ABIL_REPLICASE)) rep++;
        int same = 0;   /* O(n^2) on one tile only: diagnostic, not per tick */
        for (int j = k0; j < k0 + bestN; j++)
            same += cs->a.seq[j] == cs->a.seq[k] && cs->a.len[j] == cs->a.len[k];
        if (same > topCount) { topCount = same; topSeq = cs->a.seq[k]; topLen = cs->a.len[k]; }
    }
    char buf[CHAIN_MAX_LEN + 1];
    ChainSeqToString(topSeq, topLen, buf);
    int tagSame = 0;
    for (int k = k0; k < k0 + bestN; k++) tagSame += cs->a.len[k] >= 3 && ((cs->a.seq[k] ^ topSeq) & 63u) == 0;
    printf("  densest tile (%d,%d): %d chains (avg %.0f/tile), avg len %.1f, with replicase motif %d,\n"
           "    most common %s x%d, sharing its 3-letter tag %d, M here %d, light %.2f, vent %.2f\n",
           best % FIELD_W, best / FIELD_W, bestN, (double)cs->count / FIELD_TILES, (double)letters / bestN, rep,
           buf, topCount, tagSame, s->env.field[FIELD_M][best], s->env.light[best], s->env.vent[best]);
}

int BenchRun(const BenchArgs *a) {
    assert(a != NULL);
#ifdef _OPENMP
    if (a->threads > 0) omp_set_num_threads(a->threads);
    int threads = omp_get_max_threads();
#else
    int threads = 1;
#endif

    Simulation *s = SimCreate(a->seed, a->chainCap, a->vesCap);
    if (!s) { fprintf(stderr, "bench: out of memory\n"); return 1; }
    if (a->preset && ParamLoadPreset(s, a->preset) < 0) {
        fprintf(stderr, "bench: cannot read preset '%s'\n", a->preset);
        SimDestroy(s);
        return 2;
    }
    for (int i = 0; i < a->setCount; i++) {
        if (!ParamSet(s, a->sets[i])) {
            fprintf(stderr, "bench: bad --set '%s'\n", a->sets[i]);
            SimDestroy(s);
            return 2;
        }
    }
    if (a->protocells > 0) {
        uint64_t seq;
        const char *txt = a->protoSeq ? a->protoSeq : "ACDBBACDCCABDBDADB";
        int len = ChainParseSeq(txt, &seq);
        if (!len) { fprintf(stderr, "bench: bad --protoseq '%s'\n", txt); SimDestroy(s); return 2; }
        int made = 0;
        for (int i = 0; i < a->protocells; i++) {
            uint32_t h = Hash32((uint32_t)i, 0xB10Bu, 3u);
            int tx = (int)(h % FIELD_W), ty = 5 + (int)((h >> 16) % (FIELD_H / 3));
            if (VesInject(&s->ves, &s->chains, &s->env, ty * FIELD_W + tx,
                          (int)(s->ves.p.formLipid * 1.5f), seq, len, 10, (uint32_t)i) >= 0) made++;
        }
        printf("seeded %d protocells with %s x10\n", made, txt);
    }
    printf("params: ");
    ParamPrint(s, stdout);

    for (int t = 0; t < a->warmup; t++) {
        SimStep(s);
        AccumulateReport(s);
        if (a->report > 0 && s->tick % a->report == 0) PrintReport(s);
    }
    SimResetProfile(s);

    long long worstError = 0;
    double t0 = TimerNow();
    for (int t = 0; t < a->ticks; t++) {
        SimStep(s);
        AccumulateReport(s);
        if (a->report > 0 && s->tick % a->report == 0) PrintReport(s);
        long long err = s->matterError < 0 ? -s->matterError : s->matterError;
        if (err > worstError) worstError = err;
    }
    double total = TimerNow() - t0;
    double perTick = total * 1000.0 / a->ticks;

    const Env *e = &s->env;
    printf("bench: field %dx%d (%d tiles), ticks=%d (+%d warmup), threads=%d\n",
           FIELD_W, FIELD_H, FIELD_TILES, a->ticks, a->warmup, threads);
    printf("  total      %8.3f ms/tick  (%.0f ticks/s, %.2f ns/tile)\n",
           perTick, 1000.0 / perTick, perTick * 1e6 / FIELD_TILES);
    for (int p = 0; p < PHASE_COUNT; p++) {
        double ms = s->phaseSec[p] * 1000.0 / (double)s->phaseTicks;
        printf("  %-9s  %8.3f ms/tick  %5.1f%%\n", SimPhaseName((SimPhase)p), ms, 100.0 * ms / perTick);
    }
    printf("  sim time %.0f s; matter N=%lld M=%lld L=%lld chains=%lld vesicles=%lld (total %lld)\n",
           s->tick * FIXED_DT, (long long)e->total[FIELD_N], (long long)e->total[FIELD_M],
           (long long)e->total[FIELD_L], (long long)s->chains.letters,
           (long long)(s->ves.lipidTotal + s->ves.mTotal), (long long)e->initialMatter);
    const ChainSys *cs = &s->chains;
    printf("  chains %d (cap %d), letters %lld, avg len %.2f\n", cs->count, cs->capacity,
           (long long)cs->letters, cs->count ? (double)cs->letters / cs->count : 0.0);
    for (int ab = 0; ab < ABIL_COUNT; ab++)
        printf("    %-10s exact %d, partial %d\n", AbilityName((AbilityId)ab),
               cs->withAbility[ab][1], cs->withAbility[ab][0]);
    printf("  last tick: dimers %lld, breaks %lld, copies rep %lld / other %lld, dropped %lld\n",
           (long long)cs->ev.dimers, (long long)cs->ev.breaks, (long long)cs->ev.copiesReplicase,
           (long long)cs->ev.copiesOther, (long long)cs->ev.dropped);
    const VesSys *vs = &s->ves;
    printf("  vesicles %d (cap %d), enclosed chains %lld, membrane %lld, inner M+N %lld\n",
           vs->count, vs->capacity, (long long)vs->enclosed, (long long)vs->lipidTotal, (long long)vs->mTotal);
    printf("    containing exact replicase %d, exact synthase %d; last tick formed %lld divided %lld burst %lld\n",
           vs->withAbility[ABIL_REPLICASE][1], vs->withAbility[ABIL_SYNTHASE][1],
           (long long)cs->ev.vesFormed, (long long)cs->ev.vesDivided, (long long)cs->ev.vesBurst);
    printf("  energy in %.0f/s, out %.0f/s (last tick)\n", e->energyIn / FIXED_DT, e->energyOut / FIXED_DT);
    PrintDensestTile(s);
    printf("  matter conservation: %s (worst error %lld)\n", worstError == 0 ? "OK" : "VIOLATED", worstError);

    SimDestroy(s);
    return worstError == 0 ? 0 : 3;
}
