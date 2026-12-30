#ifndef ACCOUNT_H
#define ACCOUNT_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_ACCOUNTS 1000

typedef struct {
    int id;
    int customer_id;
    int64_t balance;
    pthread_mutex_t mutex;
} Account;

typedef struct {
    int id;
    int customer_id;
    int64_t balance;
} AccountView;

Account *find_account(int id);
size_t account_count(void);
int account_create(int customer_id, int64_t balance, int *id);
int account_restore(int id, int customer_id, int64_t balance);
int account_view(int id, AccountView *view);
int account_view_at(size_t index, AccountView *view);
int destroy_accounts(void);

#endif
