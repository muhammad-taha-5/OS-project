#include "worker.h"
#include "logger.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    pthread_t thread;
    WorkerView view;
    int started, failed;
} Worker;

static Worker workers[MAX_WORKERS];
static size_t count, busy, peak_busy;
static uint64_t processed;
static pthread_mutex_t pool_mutex = PTHREAD_MUTEX_INITIALIZER;

static void *worker_thread(void *arg)
{
    Worker *worker = arg;
    unsigned long token = (unsigned long)pthread_self();
    pthread_mutex_lock(&pool_mutex);
    worker->view.thread = token;
    pthread_mutex_unlock(&pool_mutex);
    Transaction request;
    int result;

    while ((result = dequeue(&request)) == 1) {
        pthread_mutex_lock(&pool_mutex);
        worker->view.busy = 1;
        if (++busy > peak_busy)
            peak_busy = busy;
        pthread_mutex_unlock(&pool_mutex);

        history_set_processing(request.id, worker->view.id, token);
        TransactionResult outcome = process_transaction(&request);
        finish_and_log(request.id, outcome);

        pthread_mutex_lock(&pool_mutex);
        worker->view.busy = 0;
        --busy;
        ++worker->view.processed;
        ++processed;
        pthread_mutex_unlock(&pool_mutex);
    }

    if (result < 0) {
        worker->failed = 1;
        queue_close();
    }
    return NULL;
}

int start_workers(size_t desired)
{
    if (!desired || desired > MAX_WORKERS || count)
        return -1;

    pthread_mutex_lock(&pool_mutex);
    busy = peak_busy = 0;
    processed = 0;
    for (size_t i = 0; i < desired; ++i) {
        Worker *worker = &workers[i];
        memset(worker, 0, sizeof *worker);
        worker->view.id = (int)i + 1;
        int error = pthread_create(&worker->thread, NULL, worker_thread, worker);
        if (error) {
            fprintf(stderr, "Worker %zu: %s\n", i + 1, strerror(error));
            break;
        }
        worker->view.thread = (unsigned long)worker->thread;
        worker->started = 1;
        ++count;
    }
    int actual = (int)count;
    pthread_mutex_unlock(&pool_mutex);
    return actual;
}

int join_workers(void)
{
    int failed = 0;
    int unjoined = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!workers[i].started)
            continue;
        if (pthread_join(workers[i].thread, NULL)) {
            unjoined = 1;
            continue;
        }
        workers[i].started = 0;
        if (workers[i].failed)
            failed = 1;
    }
    if (unjoined)
        return -2;
    pthread_mutex_lock(&pool_mutex);
    count = 0;
    pthread_mutex_unlock(&pool_mutex);
    return failed ? -1 : 0;
}

WorkerStats workers_stats(void)
{
    pthread_mutex_lock(&pool_mutex);
    WorkerStats stats = {count, busy, peak_busy, processed};
    pthread_mutex_unlock(&pool_mutex);
    return stats;
}

int worker_view_at(size_t index, WorkerView *view)
{
    pthread_mutex_lock(&pool_mutex);
    int result = -1;
    if (index < count) {
        *view = workers[index].view;
        result = 0;
    }
    pthread_mutex_unlock(&pool_mutex);
    return result;
}

int workers_destroy(void)
{
    if (count)
        return -1;
    return pthread_mutex_destroy(&pool_mutex) ? -1 : 0;
}
