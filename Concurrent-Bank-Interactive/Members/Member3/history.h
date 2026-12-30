#ifndef HISTORY_H
#define HISTORY_H

#include "transaction.h"

typedef struct {
    Transaction transaction;
    TransactionStatus status;
    RejectReason reason;
    int64_t completed_at;
    unsigned long producer_thread;
    int worker_id;
    unsigned long worker_thread;
} TransactionRecord;

typedef struct {
    size_t total, pending, processing, successful, rejected;
} HistoryStats;

int history_register(Transaction *requests, size_t count);
int history_restore(const TransactionRecord *record);
int history_get(uint64_t id, TransactionRecord *record);
int history_at(size_t index, TransactionRecord *record);
HistoryStats history_stats(void);
void history_set_producer(uint64_t id, unsigned long thread);
void history_set_processing(uint64_t id, int worker_id, unsigned long thread);
int history_finish(uint64_t id, TransactionResult result, TransactionRecord *record);
int history_wait(uint64_t id, TransactionRecord *record);
void history_wait_idle(void);
void history_destroy(void);

#endif
