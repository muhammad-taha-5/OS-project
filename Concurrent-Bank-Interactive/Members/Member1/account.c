#include "account.h"

#include <limits.h>

static Account accounts[MAX_ACCOUNTS];
static size_t count;
static int last_id = 100;
static pthread_mutex_t registry_mutex = PTHREAD_MUTEX_INITIALIZER;

static Account *lookup(int id)
{
    for (size_t i = 0; i < count; ++i)
        if (accounts[i].id == id)
            return &accounts[i];
    return NULL;
}

Account *find_account(int id)
{
    pthread_mutex_lock(&registry_mutex);
    Account *account = lookup(id);
    pthread_mutex_unlock(&registry_mutex);
    return account;
}

size_t account_count(void)
{
    pthread_mutex_lock(&registry_mutex);
    size_t result = count;
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

/* Array ki jagah fixed hai, is liye account mutex kabhi move nahin hota. */
static int add_account(int id, int customer_id, int64_t balance)
{
    if (id <= 0 || customer_id <= 0 || balance < 0 ||
        count == MAX_ACCOUNTS || lookup(id))
        return -1;

    Account *account = &accounts[count];
    if (pthread_mutex_init(&account->mutex, NULL))
        return -1;

    account->id = id;
    account->customer_id = customer_id;
    account->balance = balance;
    ++count;
    if (id > last_id)
        last_id = id;
    return 0;
}

int account_create(int customer_id, int64_t balance, int *id)
{
    pthread_mutex_lock(&registry_mutex);
    int result = -1;
    if (last_id < INT_MAX) {
        int next = last_id + 1;
        result = add_account(next, customer_id, balance);
        if (result == 0)
            *id = next;
    }
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

int account_restore(int id, int customer_id, int64_t balance)
{
    pthread_mutex_lock(&registry_mutex);
    int result = add_account(id, customer_id, balance);
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

static int read_account(Account *account, AccountView *view)
{
    if (!account || !view || pthread_mutex_lock(&account->mutex))
        return -1;
    *view = (AccountView){account->id, account->customer_id, account->balance};
    pthread_mutex_unlock(&account->mutex);
    return 0;
}

int account_view(int id, AccountView *view)
{
    return read_account(find_account(id), view);
}

int account_view_at(size_t index, AccountView *view)
{
    pthread_mutex_lock(&registry_mutex);
    Account *account = index < count ? &accounts[index] : NULL;
    pthread_mutex_unlock(&registry_mutex);
    return read_account(account, view);
}

int destroy_accounts(void)
{
    int result = 0;
    for (size_t i = 0; i < count; ++i)
        if (pthread_mutex_destroy(&accounts[i].mutex))
            result = -1;
    count = 0;
    if (pthread_mutex_destroy(&registry_mutex))
        result = -1;
    return result;
}
