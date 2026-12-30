#ifndef WORKER_H
#define WORKER_H

#include "history.h"

#define MAX_WORKERS 32

typedef struct {
    int id;
    unsigned long thread;
    int busy;
    uint64_t processed;
} WorkerView;

typedef struct {
    size_t count, busy, peak_busy;
    uint64_t processed;
} WorkerStats;

int start_workers(size_t desired);
int join_workers(void);
int workers_destroy(void);
WorkerStats workers_stats(void);
int worker_view_at(size_t index, WorkerView *view);

#endif
