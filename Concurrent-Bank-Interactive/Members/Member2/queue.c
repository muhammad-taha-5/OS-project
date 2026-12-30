#include "queue.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

static Transaction buffer[QUEUE_CAPACITY];
static int front, rear, count;
static int closed;
static int initialized;
static int peak, waiting_producers, waiting_workers;
static uint64_t producer_waits, worker_waits;

static pthread_mutex_t queue_mutex;
static pthread_cond_t not_full;
static pthread_cond_t not_empty;

int queue_init(void)
{
    if (initialized)
        return -1;

    int error = pthread_mutex_init(&queue_mutex, NULL);
    if (error)
        goto failed;

    error = pthread_cond_init(&not_full, NULL);
    if (error) {
        pthread_mutex_destroy(&queue_mutex);
        goto failed;
    }

    error = pthread_cond_init(&not_empty, NULL);
    if (error) {
        pthread_cond_destroy(&not_full);
        pthread_mutex_destroy(&queue_mutex);
        goto failed;
    }

    front = rear = count = 0;
    closed = 0;
    peak = waiting_producers = waiting_workers = 0;
    producer_waits = worker_waits = 0;
    initialized = 1;
    return 0;

failed:
    fprintf(stderr, "Queue initialization: %s\n", strerror(error));
    return -1;
}

int enqueue(const Transaction *transaction)
{
    if (!transaction || !initialized || pthread_mutex_lock(&queue_mutex))
        return -1;

    // Jagah milne tak customer wait karega.
    while (count == QUEUE_CAPACITY && !closed) {
        ++waiting_producers;
        ++producer_waits;
        int error = pthread_cond_wait(&not_full, &queue_mutex);
        --waiting_producers;
        if (error) {
            pthread_mutex_unlock(&queue_mutex);
            return -1;
        }
    }

    if (closed) {
        pthread_mutex_unlock(&queue_mutex);
        return -1;
    }

    buffer[rear] = *transaction;
    rear = (rear + 1) % QUEUE_CAPACITY;
    ++count;
    if (count > peak)
        peak = count;

    pthread_cond_signal(&not_empty);
    pthread_mutex_unlock(&queue_mutex);
    return 0;
}

int dequeue(Transaction *transaction)
{
    if (!transaction || !initialized || pthread_mutex_lock(&queue_mutex))
        return -1;

    while (count == 0 && !closed) {
        ++waiting_workers;
        ++worker_waits;
        int error = pthread_cond_wait(&not_empty, &queue_mutex);
        --waiting_workers;
        if (error) {
            pthread_mutex_unlock(&queue_mutex);
            return -1;
        }
    }

    // Band queue mein bhi baqi requests process karni hain.
    if (count == 0) {
        pthread_mutex_unlock(&queue_mutex);
        return 0;
    }

    *transaction = buffer[front];
    front = (front + 1) % QUEUE_CAPACITY;
    --count;

    pthread_cond_signal(&not_full);
    pthread_mutex_unlock(&queue_mutex);
    return 1;
}

int queue_close(void)
{
    if (!initialized || pthread_mutex_lock(&queue_mutex))
        return -1;

    closed = 1;
    pthread_cond_broadcast(&not_empty);
    pthread_cond_broadcast(&not_full);
    pthread_mutex_unlock(&queue_mutex);
    return 0;
}

int queue_destroy(void)
{
    if (!initialized)
        return -1;

    int first = pthread_cond_destroy(&not_empty);
    int second = pthread_cond_destroy(&not_full);
    int third = pthread_mutex_destroy(&queue_mutex);

    if (first || second || third)
        return -1;

    initialized = 0;
    return 0;
}

const char *transaction_type_name(TransactionType type)
{
    switch (type) {
    case DEPOSIT:  return "DEPOSIT";
    case WITHDRAW: return "WITHDRAW";
    case TRANSFER: return "TRANSFER";
    default:       return "UNKNOWN";
    }
}

QueueStats queue_stats(void)
{
    pthread_mutex_lock(&queue_mutex);
    QueueStats stats = {count, closed, peak, waiting_producers, waiting_workers,
                        producer_waits, worker_waits};
    pthread_mutex_unlock(&queue_mutex);
    return stats;
}
