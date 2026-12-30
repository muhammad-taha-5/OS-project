#include "customer.h"
#include "history.h"
#include "logger.h"

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct RequestNode {
    Transaction request;
    struct RequestNode *next;
} RequestNode;

typedef struct {
    int id;
    char name[CUSTOMER_NAME_SIZE];
    pthread_t thread;
    pthread_cond_t ready;
    int active, stop, submitting;
    unsigned long thread_number;
    RequestNode *head, *tail;
    size_t queued;
    uint64_t submitted;
} Customer;

static Customer customers[MAX_CUSTOMERS];
static size_t count, waiting_requests, submitting;
static int last_id;
static pthread_mutex_t registry_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t idle = PTHREAD_COND_INITIALIZER;

static Customer *lookup(int id)
{
    for (size_t i = 0; i < count; ++i)
        if (customers[i].id == id)
            return &customers[i];
    return NULL;
}

static int name_valid(const char *name)
{
    if (!name || !*name || strlen(name) >= CUSTOMER_NAME_SIZE)
        return 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
        if (*p < 32 || *p == 127)
            return 0;
    return 1;
}

static void *customer_thread(void *arg)
{
    Customer *customer = arg;
    pthread_mutex_lock(&registry_mutex);
    customer->thread_number = (unsigned long)pthread_self();

    for (;;) {
        while (!customer->head && !customer->stop)
            pthread_cond_wait(&customer->ready, &registry_mutex);
        if (!customer->head && customer->stop)
            break;

        RequestNode *node = customer->head;
        customer->head = node->next;
        if (!customer->head)
            customer->tail = NULL;
        --customer->queued;
        --waiting_requests;
        customer->submitting = 1;
        ++submitting;
        pthread_mutex_unlock(&registry_mutex);

        history_set_producer(node->request.id, (unsigned long)pthread_self());
        int result = enqueue(&node->request);
        if (result != 0)
            finish_and_log(node->request.id,
                           (TransactionResult){REJECTED, QUEUE_UNAVAILABLE});
        free(node);

        pthread_mutex_lock(&registry_mutex);
        if (!result)
            ++customer->submitted;
        customer->submitting = 0;
        --submitting;
        pthread_cond_broadcast(&idle);
    }
    pthread_mutex_unlock(&registry_mutex);
    return NULL;
}

static int activate(Customer *customer)
{
    if (customer->active)
        return 0;
    int error = pthread_create(&customer->thread, NULL, customer_thread, customer);
    if (error) {
        fprintf(stderr, "Customer %d thread: %s\n", customer->id, strerror(error));
        return -1;
    }
    customer->thread_number = (unsigned long)customer->thread;
    customer->active = 1;
    return 0;
}

static int add_customer(int id, const char *name, int start)
{
    if (id <= 0 || !name_valid(name) || count == MAX_CUSTOMERS || lookup(id))
        return -1;

    Customer *customer = &customers[count];
    memset(customer, 0, sizeof *customer);
    customer->id = id;
    strcpy(customer->name, name);
    if (pthread_cond_init(&customer->ready, NULL))
        return -1;
    if (start && activate(customer)) {
        pthread_cond_destroy(&customer->ready);
        return -1;
    }
    ++count;
    if (id > last_id)
        last_id = id;
    return 0;
}

int customer_restore(int id, const char *name)
{
    pthread_mutex_lock(&registry_mutex);
    int result = add_customer(id, name, 0);
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

int customer_create(const char *name, int *id)
{
    pthread_mutex_lock(&registry_mutex);
    int result = -1;
    if (last_id < INT_MAX) {
        int next = last_id + 1;
        result = add_customer(next, name, 1);
        if (result == 0)
            *id = next;
    }
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

int customer_exists(int id)
{
    pthread_mutex_lock(&registry_mutex);
    int found = lookup(id) != NULL;
    pthread_mutex_unlock(&registry_mutex);
    return found;
}

static void copy_view(const Customer *customer, CustomerView *view)
{
    *view = (CustomerView){
        .id = customer->id, .active = customer->active,
        .submitting = customer->submitting, .queued = customer->queued,
        .submitted = customer->submitted, .thread = customer->thread_number
    };
    strcpy(view->name, customer->name);
}

int customer_view(int id, CustomerView *view)
{
    pthread_mutex_lock(&registry_mutex);
    Customer *customer = lookup(id);
    if (customer)
        copy_view(customer, view);
    pthread_mutex_unlock(&registry_mutex);
    return customer ? 0 : -1;
}

int customer_view_at(size_t index, CustomerView *view)
{
    pthread_mutex_lock(&registry_mutex);
    int result = -1;
    if (index < count) {
        copy_view(&customers[index], view);
        result = 0;
    }
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

CustomerStats customers_stats(void)
{
    pthread_mutex_lock(&registry_mutex);
    CustomerStats result = {count, 0, waiting_requests, submitting};
    for (size_t i = 0; i < count; ++i)
        if (customers[i].active)
            ++result.active;
    pthread_mutex_unlock(&registry_mutex);
    return result;
}

void customers_submit_batch(const Transaction *requests, size_t size)
{
    pthread_mutex_lock(&registry_mutex);

    // Saari mailboxes bharne ke baad hi producers ko chalne dein.
    for (size_t i = 0; i < size; ++i) {
        const Transaction *t = &requests[i];
        Customer *customer = lookup(t->customer_id);
        if (!customer) {
            finish_and_log(t->id, (TransactionResult){REJECTED, INVALID_CUSTOMER});
            continue;
        }
        if (activate(customer)) {
            finish_and_log(t->id, (TransactionResult){REJECTED, THREAD_FAILURE});
            continue;
        }
        RequestNode *node = malloc(sizeof *node);
        if (!node) {
            finish_and_log(t->id, (TransactionResult){REJECTED, INTERNAL_ERROR});
            continue;
        }
        node->request = *t;
        node->next = NULL;
        if (customer->tail)
            customer->tail->next = node;
        else
            customer->head = node;
        customer->tail = node;
        ++customer->queued;
        ++waiting_requests;
    }

    for (size_t i = 0; i < count; ++i)
        if (customers[i].head)
            pthread_cond_signal(&customers[i].ready);
    pthread_mutex_unlock(&registry_mutex);
}

void customers_wait_idle(void)
{
    pthread_mutex_lock(&registry_mutex);
    while (waiting_requests || submitting)
        pthread_cond_wait(&idle, &registry_mutex);
    pthread_mutex_unlock(&registry_mutex);
}

int customers_shutdown(void)
{
    pthread_mutex_lock(&registry_mutex);
    for (size_t i = 0; i < count; ++i) {
        customers[i].stop = 1;
        pthread_cond_signal(&customers[i].ready);
    }
    pthread_mutex_unlock(&registry_mutex);

    int result = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!customers[i].active)
            continue;
        if (pthread_join(customers[i].thread, NULL)) {
            result = -1;
        } else {
            pthread_mutex_lock(&registry_mutex);
            customers[i].active = 0;
            pthread_mutex_unlock(&registry_mutex);
        }
    }
    return result;
}

int customers_destroy(void)
{
    int failed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (customers[i].active)
            return -1;
        while (customers[i].head) {
            RequestNode *node = customers[i].head;
            customers[i].head = node->next;
            free(node);
        }
        if (pthread_cond_destroy(&customers[i].ready))
            failed = 1;
    }
    if (pthread_cond_destroy(&idle))
        failed = 1;
    if (pthread_mutex_destroy(&registry_mutex))
        failed = 1;
    return failed ? -1 : 0;
}
