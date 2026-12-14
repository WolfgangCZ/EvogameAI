#pragma once

#define HISTORY_LEN          2000
#define HISTORY_SAMPLE_TICKS   10   /* record one sample every N ticks */
#define HISTORY_MAX_SERIES     24

/* Ring buffer of several time series for the UI charts.
   Series meaning is defined by the owner (see HistorySeries in sim.h). */
typedef struct {
    float data[HISTORY_MAX_SERIES][HISTORY_LEN];
    int   head;    /* index of next write position */
    int   count;   /* valid samples (0..HISTORY_LEN) */
} History;

/* Append one sample for each of the first n series. */
void HistoryRecord(History *h, const float *values, int n);
