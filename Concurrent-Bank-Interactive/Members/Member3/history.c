#include "history.h"

#include <pthread.h>
#include <stdlib.h>
#include <time.h>

static TransactionRecord *records;
static size_t capacity;
static HistoryStats counts;
static uint64_t last_id;
static pthread_mutex_t history_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;

static TransactionRecord *lookup(uint64_t id)
{
    size_t low = 0, high = counts.total;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (records[mid].transaction.id < id)
            low = mid + 1;
        else
            high = mid;
    }
    return low < counts.total && records[low].transaction.id == id
         ? &records[low] : NULL;
}

static int reserve(size_t extra)
{
    if (extra > SIZE_MAX / sizeof *records - counts.total)
        return -1;
    size_t needed = counts.total + extra;
    if (needed <= capacity)
        return 0;

    size_t next = capacity ? capacity : 64;
    while (next < needed) {
        if (next > SIZE_MAX / sizeof *records / 2) {
            next = needed;
            break;
        }
        next *= 2;
    }
    TransactionRecord *new_records = realloc(records, next * sizeof *records);
    if (!new_records)
        return -1;
    records = new_records;
    capacity = next;
    return 0;
}

int history_register(Transaction *requests, size_t count)
{
    if (!requests || count == 0)
        return -1;

    pthread_mutex_lock(&history_mutex);
    if (count > UINT64_MAX - last_id || reserve(count)) {
        pthread_mutex_unlock(&history_mutex);
        return -1;
    }
    int64_t now = (int64_t)time(NULL);
    if (now < 0)
        now = 0;
    for (size_t i = 0; i < count; ++i) {
        requests[i].id = ++last_id;
        requests[i].created_at = now;
        records[counts.total++] = (TransactionRecord){
            .transaction = requests[i], .status = PENDING, .reason = NONE
        };
        ++counts.pending;
    }
    pthread_mutex_unlock(&history_mutex);
    return 0;
}

int history_restore(const TransactionRecord *record)
{
    if (!record)
        return -1;

    pthread_mutex_lock(&history_mutex);
    int result = -1;
    if (record->transaction.id > last_id &&
        (record->status == SUCCESS || record->status == REJECTED) &&
        reserve(1) == 0) {
        records[counts.total++] = *record;
        last_id = record->transaction.id;
        if (record->status == SUCCESS)
            ++counts.successful;
        else
            ++counts.rejected;
        result = 0;
    }
    pthread_mutex_unlock(&history_mutex);
    return result;
}

int history_get(uint64_t id, TransactionRecord *record)
{
    pthread_mutex_lock(&history_mutex);
    TransactionRecord *stored = lookup(id);
    int result = stored && record ? 0 : -1;
    if (result == 0)
        *record = *stored;
    pthread_mutex_unlock(&history_mutex);
    return result;
}

int history_at(size_t index, TransactionRecord *record)
{
    pthread_mutex_lock(&history_mutex);
    int result = index < counts.total && record ? 0 : -1;
    if (!result)
        *record = records[index];
    pthread_mutex_unlock(&history_mutex);
    return result;
}

HistoryStats history_stats(void)
{
    pthread_mutex_lock(&history_mutex);
    HistoryStats result = counts;
    pthread_mutex_unlock(&history_mutex);
    return result;
}

void history_set_producer(uint64_t id, unsigned long thread)
{
    pthread_mutex_lock(&history_mutex);
    TransactionRecord *record = lookup(id);
    if (record && record->status == PENDING)
        record->producer_thread = thread;
    pthread_mutex_unlock(&history_mutex);
}

void history_set_processing(uint64_t id, int worker_id, unsigned long thread)
{
    pthread_mutex_lock(&history_mutex);
    TransactionRecord *record = lookup(id);
    if (record && record->status == PENDING) {
        record->worker_id = worker_id;
        record->worker_thread = thread;
        record->status = PROCESSING;
        --counts.pending;
        ++counts.processing;
    }
    pthread_mutex_unlock(&history_mutex);
}

int history_finish(uint64_t id, TransactionResult result, TransactionRecord *out)
{
    pthread_mutex_lock(&history_mutex);
    TransactionRecord *record = lookup(id);
    if (!record || (record->status != PENDING && record->status != PROCESSING) ||
        (result.status != SUCCESS && result.status != REJECTED)) {
        pthread_mutex_unlock(&history_mutex);
        return -1;
    }
    if (record->status == PENDING)
        --counts.pending;
    else
        --counts.processing;

    record->status = result.status;
    record->reason = result.reason;
    record->completed_at = (int64_t)time(NULL);
    if (record->completed_at < record->transaction.created_at)
        record->completed_at = record->transaction.created_at;
    if (result.status == SUCCESS)
        ++counts.successful;
    else
        ++counts.rejected;
    if (out)
        *out = *record;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&history_mutex);
    return 0;
}

int history_wait(uint64_t id, TransactionRecord *out)
{
    pthread_mutex_lock(&history_mutex);
    for (;;) {
        TransactionRecord *record = lookup(id);
        if (!record) {
            pthread_mutex_unlock(&history_mutex);
            return -1;
        }
        if (record->status == SUCCESS || record->status == REJECTED) {
            if (out)
                *out = *record;
            pthread_mutex_unlock(&history_mutex);
            return 0;
        }
        pthread_cond_wait(&changed, &history_mutex);
    }
}

void history_wait_idle(void)
{
    pthread_mutex_lock(&history_mutex);
    while (counts.pending || counts.processing)
        pthread_cond_wait(&changed, &history_mutex);
    pthread_mutex_unlock(&history_mutex);
}

void history_destroy(void)
{
    free(records);
    pthread_cond_destroy(&changed);
    pthread_mutex_destroy(&history_mutex);
}
