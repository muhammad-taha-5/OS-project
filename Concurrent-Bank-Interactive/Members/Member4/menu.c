#define _POSIX_C_SOURCE 200809L
#include "menu.h"
#include "account.h"
#include "customer.h"
#include "history.h"
#include "logger.h"
#include "queue.h"
#include "worker.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BATCH 10000

static int input_line(const char *prompt, char *value, size_t capacity)
{
    for (;;) {
        printf("%s", prompt);
        fflush(stdout);
        char *line = NULL;
        size_t size = 0;
        ssize_t length = getline(&line, &size, stdin);
        if (length < 0) {
            free(line);
            return 0;
        }

        if (memchr(line, '\0', (size_t)length)) {
            free(line);
            puts("[ERROR] Invalid input.");
            continue;
        }
        while (length && isspace((unsigned char)line[length - 1]))
            line[--length] = '\0';
        char *start = line;
        while (isspace((unsigned char)*start))
            ++start;

        if (strlen(start) >= capacity) {
            free(line);
            puts("[ERROR] Input is too long.");
            continue;
        }
        strcpy(value, start);
        free(line);
        return 1;
    }
}

static int input_number(const char *prompt, int64_t minimum, int64_t maximum,
                        int64_t *value)
{
    char text[64];
    while (input_line(prompt, text, sizeof text)) {
        char *end;
        errno = 0;
        intmax_t number = strtoimax(text, &end, 10);
        if (!errno && end != text && !*end &&
            number >= minimum && number <= maximum) {
            *value = (int64_t)number;
            return 1;
        }
        printf("[ERROR] Enter a whole number from %" PRId64 " to %" PRId64 ".\n",
               minimum, maximum);
    }
    return 0;
}

static int input_id(const char *prompt, int *id)
{
    int64_t value;
    if (!input_number(prompt, INT_MIN, INT_MAX, &value))
        return 0;
    *id = (int)value;
    return 1;
}

static int input_transaction_id(uint64_t *id)
{
    char text[64];
    while (input_line("Transaction ID: ", text, sizeof text)) {
        char *end;
        errno = 0;
        uintmax_t value = strtoumax(text, &end, 10);
        if (text[0] >= '0' && text[0] <= '9' && !errno && !*end &&
            value > 0 && value <= UINT64_MAX) {
            *id = (uint64_t)value;
            return 1;
        }
        puts("[ERROR] Enter a positive transaction ID.");
    }
    return 0;
}

static void show_menu(void)
{
    puts("\n============================================");
    puts("    CONCURRENT BANK TRANSACTION SYSTEM");
    puts("============================================");
    puts(" 1. Create Customer");
    puts(" 2. Create Bank Account");
    puts(" 3. View / Search Customers");
    puts(" 4. View All Accounts");
    puts(" 5. Search Account by ID");
    puts(" 6. Deposit Money (Credit)");
    puts(" 7. Withdraw Money (Debit)");
    puts(" 8. Transfer Money");
    puts(" 9. Submit Multiple Transactions in Parallel");
    puts("10. Search Transaction by ID");
    puts("11. View Account Transaction History");
    puts("12. View All Transactions");
    puts("13. Configure Worker Threads");
    puts("14. View Active Threads and Queue Status");
    puts("15. Save and Exit");
    puts("============================================");
}

static void print_customer(const CustomerView *customer)
{
    printf("Customer ID=%d | Name=%s | Producer=%s | pthread=%lu"
           " | Waiting=%zu | Submitted=%" PRIu64 "\n",
           customer->id, customer->name, customer->active ? "ACTIVE" : "INACTIVE",
           customer->thread, customer->queued, customer->submitted);
}

static void print_account(const AccountView *account)
{
    CustomerView owner;
    const char *name = customer_view(account->customer_id, &owner) == 0
                     ? owner.name : "Unknown";
    printf("Account ID=%d | Customer ID=%d (%s) | Balance=%" PRId64 "\n",
           account->id, account->customer_id, name, account->balance);
}

static void print_transaction(const TransactionRecord *record)
{
    const Transaction *t = &record->transaction;
    char created[32], completed[32];
    format_timestamp(t->created_at, created);
    printf("TX=%" PRIu64 " | Customer=%d | %s | Source=%d | Destination=%d"
           " | Amount=%" PRId64 " | %s | Reason=%s\n",
           t->id, t->customer_id, transaction_type_name(t->type),
           t->source_id, t->destination_id, t->amount,
           transaction_status_name(record->status), reject_reason_name(record->reason));
    printf("  Created=%s | Producer pthread=%lu | Worker=%d/pthread=%lu",
           created, record->producer_thread, record->worker_id, record->worker_thread);
    if (record->status == SUCCESS || record->status == REJECTED) {
        format_timestamp(record->completed_at, completed);
        printf(" | Completed=%s", completed);
    }
    putchar('\n');
}

static void create_customer(void)
{
    char name[CUSTOMER_NAME_SIZE];
    if (!input_line("Customer name: ", name, sizeof name))
        return;

    int id;
    if (customer_create(name, &id)) {
        puts("[ERROR] Could not create customer (invalid name, capacity or thread error).");
        return;
    }
    printf("[CREATED] Customer ID=%d. Customer producer thread started.\n", id);
    CustomerView customer;
    if (customer_view(id, &customer) == 0)
        print_customer(&customer);
}

static void create_account(void)
{
    int owner, id;
    int64_t balance;
    if (!input_id("Customer ID (owner): ", &owner))
        return;
    if (!customer_exists(owner)) {
        puts("[ERROR] Customer not found.");
        return;
    }
    if (!input_number("Initial balance: ", 0, INT64_MAX, &balance))
        return;
    if (account_create(owner, balance, &id)) {
        puts("[ERROR] Could not create account (capacity or initialization error).");
        return;
    }
    printf("[CREATED] Account ID=%d | Customer ID=%d | Balance=%" PRId64 "\n",
           id, owner, balance);
}

static void view_customers(void)
{
    int id;
    if (!input_id("Customer ID (0 = view all): ", &id))
        return;
    if (id != 0) {
        CustomerView customer;
        if (customer_view(id, &customer))
            puts("[ERROR] Customer not found.");
        else
            print_customer(&customer);
        return;
    }
    CustomerStats stats = customers_stats();
    printf("Customers: %zu\n", stats.total);
    for (size_t i = 0; i < stats.total; ++i) {
        CustomerView customer;
        if (customer_view_at(i, &customer) == 0)
            print_customer(&customer);
    }
}

static void view_accounts(void)
{
    size_t count = account_count();
    printf("Accounts: %zu\n", count);
    for (size_t i = 0; i < count; ++i) {
        AccountView account;
        if (account_view_at(i, &account) == 0)
            print_account(&account);
    }
}

static void search_account(void)
{
    int id;
    if (!input_id("Account ID: ", &id))
        return;
    AccountView account;
    if (account_view(id, &account))
        puts("[ERROR] Account not found.");
    else
        print_account(&account);
}

static int read_transaction(TransactionType type, Transaction *t)
{
    *t = (Transaction){.type = type};
    if (!input_id("Customer ID: ", &t->customer_id) ||
        !input_id(type == TRANSFER ? "Source account ID: " : "Account ID: ",
                  &t->source_id))
        return 0;
    if (type == TRANSFER && !input_id("Destination account ID: ", &t->destination_id))
        return 0;
    return input_number("Amount: ", INT64_MIN, INT64_MAX, &t->amount);
}

static int register_and_submit(Transaction *requests, size_t count)
{
    if (history_register(requests, count)) {
        puts("[ERROR] Could not allocate transaction IDs or history.");
        return -1;
    }
    if (count == 1)
        printf("[SUBMITTED] Transaction ID=%" PRIu64 "\n", requests[0].id);
    else
        printf("[SUBMITTED] %zu transactions. IDs=%" PRIu64 " to %" PRIu64 "\n",
               count, requests[0].id, requests[count - 1].id);
    customers_submit_batch(requests, count);
    return 0;
}

static void single_transaction(TransactionType type)
{
    Transaction request;
    if (!read_transaction(type, &request) || register_and_submit(&request, 1))
        return;
    TransactionRecord record;
    if (history_wait(request.id, &record) == 0)
        print_transaction(&record);

    // User ko transaction ke baad updated balance nazar aayega.
    AccountView account;
    if (account_view(request.source_id, &account) == 0)
        print_account(&account);
    if (type == TRANSFER && request.source_id != request.destination_id &&
        account_view(request.destination_id, &account) == 0)
        print_account(&account);
}

static void submit_parallel(void)
{
    int64_t size, type, wait;
    if (!input_number("Number of transactions [1-10000]: ", 1, MAX_BATCH, &size))
        return;

    Transaction *requests = calloc((size_t)size, sizeof *requests);
    if (!requests) {
        puts("[ERROR] Cannot allocate the batch.");
        return;
    }

    for (size_t i = 0; i < (size_t)size; ++i) {
        printf("\nPrepare transaction %zu/%" PRId64 "\n", i + 1, size);
        if (!input_number("Type (1 Deposit, 2 Withdraw, 3 Transfer): ", 1, 3, &type) ||
            !read_transaction((TransactionType)(type - 1), &requests[i])) {
            puts("[SYSTEM] Incomplete batch cancelled.");
            free(requests);
            return;
        }
    }

    if (register_and_submit(requests, (size_t)size)) {
        free(requests);
        return;
    }
    if (input_number("Wait for batch? (1 Yes, 0 Continue in background): ", 0, 1, &wait) &&
        wait) {
        size_t successful = 0, rejected = 0;
        for (size_t i = 0; i < (size_t)size; ++i) {
            TransactionRecord record;
            if (history_wait(requests[i].id, &record) == 0) {
                if (record.status == SUCCESS)
                    ++successful;
                else
                    ++rejected;
                if (size <= 20)
                    print_transaction(&record);
            }
        }
        printf("[BATCH] Completed %zu successful, %zu rejected.\n", successful, rejected);
    } else {
        puts("[BATCH] Processing concurrently. Use options 10, 12 or 14 to check progress.");
    }
    free(requests);
}

static void search_transaction(void)
{
    uint64_t id;
    if (!input_transaction_id(&id))
        return;
    TransactionRecord record;
    if (history_get(id, &record))
        puts("[ERROR] Transaction not found.");
    else
        print_transaction(&record);
}

static void account_history(void)
{
    int id;
    if (!input_id("Account ID: ", &id))
        return;
    if (!find_account(id)) {
        puts("[ERROR] Account not found.");
        return;
    }

    HistoryStats stats = history_stats();
    size_t matches = 0;
    printf("Transaction history for Account %d\n", id);
    for (size_t i = 0; i < stats.total; ++i) {
        TransactionRecord record;
        if (history_at(i, &record) == 0 &&
            (record.transaction.source_id == id ||
             (record.transaction.type == TRANSFER &&
              record.transaction.destination_id == id))) {
            print_transaction(&record);
            ++matches;
        }
    }
    printf("Matching transactions: %zu\n", matches);
}

static void view_transactions(void)
{
    HistoryStats stats = history_stats();
    printf("Transactions: %zu\n", stats.total);
    for (size_t i = 0; i < stats.total; ++i) {
        TransactionRecord record;
        if (history_at(i, &record) == 0)
            print_transaction(&record);
    }
}

static void show_status(void)
{
    QueueStats queue = queue_stats();
    HistoryStats history = history_stats();
    CustomerStats customers = customers_stats();
    WorkerStats workers = workers_stats();

    printf("Customer threads: %zu active / %zu customers | Submitting=%zu | Mailbox pending=%zu\n",
           customers.active, customers.total, customers.submitting, customers.waiting_requests);
    printf("Worker threads: %zu | Busy=%zu | Peak concurrent workers=%zu | Processed=%" PRIu64 "\n",
           workers.count, workers.busy, workers.peak_busy, workers.processed);
    printf("Queue: %d/%d | %s | Peak occupancy=%d | Waiting producers=%d | Waiting workers=%d\n",
           queue.count, QUEUE_CAPACITY, queue.closed ? "CLOSED" : "OPEN",
           queue.peak, queue.waiting_producers, queue.waiting_workers);
    printf("Condition waits: producer=%" PRIu64 " | worker=%" PRIu64 "\n",
           queue.producer_waits, queue.worker_waits);
    printf("History: total=%zu | Pending=%zu | Processing=%zu | Successful=%zu | Rejected=%zu\n",
           history.total, history.pending, history.processing,
           history.successful, history.rejected);

    for (size_t i = 0; i < customers.total; ++i) {
        CustomerView customer;
        if (customer_view_at(i, &customer) == 0 && customer.active)
            print_customer(&customer);
    }
    for (size_t i = 0; i < workers.count; ++i) {
        WorkerView worker;
        if (worker_view_at(i, &worker) == 0)
            printf("Worker %d | pthread=%lu | %s | Processed=%" PRIu64 "\n",
                   worker.id, worker.thread, worker.busy ? "BUSY" : "IDLE", worker.processed);
    }
    if (logger_failed())
        puts("[WARNING] Transaction log has a write error.");
}

static int configure_workers(int *queue_ready)
{
    int64_t desired;
    if (!input_number("New worker count [1-32]: ", 1, MAX_WORKERS, &desired))
        return 0;
    size_t previous = workers_stats().count;
    if (previous == (size_t)desired) {
        printf("[SYSTEM] Already using %zu workers.\n", previous);
        return 0;
    }

    puts("[SYSTEM] Waiting for pending requests before changing worker count.");
    customers_wait_idle();
    history_wait_idle();
    if (queue_close() || join_workers())
        return -1;

    *queue_ready = 0;
    if (queue_destroy() || queue_init())
        return -1;
    *queue_ready = 1;
    int actual = start_workers((size_t)desired);
    if (actual <= 0)
        actual = start_workers(previous);
    if (actual <= 0)
        return -1;
    printf("[SYSTEM] Worker threads configured: %d (requested %" PRId64 ").\n",
           actual, desired);
    return 0;
}

int run_menu(int *queue_ready)
{
    for (;;) {
        show_menu();
        int64_t choice;
        if (!input_number("Enter your choice: ", 1, 15, &choice)) {
            puts("\n[SYSTEM] Input closed. Saving and exiting.");
            return ferror(stdin) ? -1 : 0;
        }

        switch (choice) {
        case 1: create_customer(); break;
        case 2: create_account(); break;
        case 3: view_customers(); break;
        case 4: view_accounts(); break;
        case 5: search_account(); break;
        case 6: single_transaction(DEPOSIT); break;
        case 7: single_transaction(WITHDRAW); break;
        case 8: single_transaction(TRANSFER); break;
        case 9: submit_parallel(); break;
        case 10: search_transaction(); break;
        case 11: account_history(); break;
        case 12: view_transactions(); break;
        case 13:
            if (configure_workers(queue_ready))
                return -1;
            break;
        case 14: show_status(); break;
        case 15: return 0;
        }
        if (feof(stdin) || ferror(stdin))
            return ferror(stdin) ? -1 : 0;
    }
}
