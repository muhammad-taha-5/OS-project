#ifndef CUSTOMER_H
#define CUSTOMER_H

#include "queue.h"

#define MAX_CUSTOMERS 1000
#define CUSTOMER_NAME_SIZE 64

typedef struct {
    int id;
    char name[CUSTOMER_NAME_SIZE];
    int active;
    int submitting;
    size_t queued;
    uint64_t submitted;
    unsigned long thread;
} CustomerView;

typedef struct {
    size_t total, active, waiting_requests, submitting;
} CustomerStats;

int customer_exists(int id);
int customer_restore(int id, const char *name);
int customer_create(const char *name, int *id);
int customer_view(int id, CustomerView *view);
int customer_view_at(size_t index, CustomerView *view);
CustomerStats customers_stats(void);
void customers_submit_batch(const Transaction *requests, size_t count);
void customers_wait_idle(void);
int customers_shutdown(void);
int customers_destroy(void);

#endif
