#include "timer.h"

/* Kept in its own translation unit: <windows.h> clashes with Raylib names. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

double TimerNow(void) {
    static double invFreq = 0.0;
    LARGE_INTEGER t;
    if (invFreq == 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        invFreq = 1.0 / (double)f.QuadPart;
    }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * invFreq;
}
#else
#include <time.h>

double TimerNow(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
#endif
