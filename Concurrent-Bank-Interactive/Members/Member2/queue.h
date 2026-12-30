#ifndef QUEUE_H
#define QUEUE_H

#include <stdint.h>
#include <stddef.h>

#define QUEUE_CAPACITY 5

typedef enum {
    DEPOSIT, WITHDRAW, TRANSFER
} TransactionType;

typedef struct {
    uint64_t id;
    int customer_id;
    TransactionType type;
    int source_id;
    int destination_id;
    int64_t amount;
    int64_t created_at;
} Transaction;

typedef struct {
    int count, closed, peak, waiting_producers, waiting_workers;
    uint64_t producer_waits, worker_waits;
} QueueStats;

int queue_init(void);
int enqueue(const Transaction *transaction);
int dequeue(Transaction *transaction);
int queue_close(void);
int queue_destroy(void);
QueueStats queue_stats(void);
const char *transaction_type_name(TransactionType type);

#endif
