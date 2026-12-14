#include "bench.h"
#include "simulation.h"
#include "timer.h"

#include <assert.h>
#include <stdio.h>

#ifdef _OPENMP
#include <omp.h>
#endif

int BenchRun(const BenchArgs *a) {
    assert(a != NULL);

#ifdef _OPENMP
    if (a->threads > 0) omp_set_num_threads(a->threads);
    int threads = omp_get_max_threads();
#else
    int threads = 1;
#endif

    SimConfig cfg;
    SimConfigDefault(&cfg);
    cfg.creatureCap      = a->creatures;
    cfg.foodCap          = a->food;
    cfg.initialCreatures = a->creatures;
    cfg.initialFood      = a->food;
    cfg.seed             = a->seed;

    Simulation *s = SimulationCreate(&cfg);
    if (!s) {
        fprintf(stderr, "bench: out of memory\n");
        return 1;
    }

    /* Hold population at N via the respawn floor; keep food saturated. */
    SimSettings st;
    SimSettingsDefault(&st);
    st.minPopulation = a->creatures;
    st.foodTarget    = a->food;
    st.foodSpawnRate = 1e9f;

    for (int t = 0; t < a->warmup; t++) SimulationStep(s, &st);
    SimulationResetProfile(s);

    long long popSum = 0, foodSum = 0;
    double t0 = TimerNow();
    for (int t = 0; t < a->ticks; t++) {
        SimulationStep(s, &st);
        popSum  += s->count;
        foodSum += s->world.count;
    }
    double total = TimerNow() - t0;

    double perTick = total * 1000.0 / a->ticks;
    printf("bench: creatures=%d food=%d ticks=%d threads=%d\n",
           a->creatures, a->food, a->ticks, threads);
    printf("  avg pop %.0f, avg food %.0f, births %lld, deaths %lld\n",
           (double)popSum / a->ticks, (double)foodSum / a->ticks,
           s->totalBirths, s->totalDeaths);
    printf("  total   %8.3f ms/tick  (%.0f ticks/s, %.1f ns/creature)\n",
           perTick, 1000.0 / perTick, perTick * 1e6 / ((double)popSum / a->ticks));
    for (int p = 0; p < PHASE_COUNT; p++) {
        double ms = s->phaseSec[p] * 1000.0 / (double)s->phaseTicks;
        printf("  %-7s %8.3f ms/tick  %5.1f%%\n", SimPhaseName((SimPhase)p), ms,
               100.0 * ms / perTick);
    }

    SimulationDestroy(s);
    return 0;
}
