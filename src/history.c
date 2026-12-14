#include "history.h"

#include <assert.h>
#include <stddef.h>

void HistoryRecord(History *h, const float *values, int n) {
    assert(h != NULL && values != NULL && n <= HISTORY_MAX_SERIES);
    for (int i = 0; i < n; i++) h->data[i][h->head] = values[i];
    h->head = (h->head + 1) % HISTORY_LEN;
    if (h->count < HISTORY_LEN) h->count++;
}
