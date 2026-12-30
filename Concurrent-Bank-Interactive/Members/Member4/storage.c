#define _POSIX_C_SOURCE 200809L
#include "storage.h"
#include "account.h"
#include "customer.h"
#include "history.h"
#include "logger.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CUSTOMERS_FILE "customers.txt"
#define ACCOUNTS_FILE "accounts.txt"
#define HISTORY_FILE "transaction_history.txt"

static int lock_fd = -1;

int storage_lock(void)
{
    lock_fd = open("bank.lock", O_CREAT | O_RDWR, 0600);
    if (lock_fd < 0) {
        perror("bank.lock");
        return -1;
    }
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    if (fcntl(lock_fd, F_SETLK, &lock) == -1) {
        fprintf(stderr, "Cannot lock data directory: %s\n", strerror(errno));
        close(lock_fd);
        lock_fd = -1;
        return -1;
    }
    return 0;
}

void storage_unlock(void)
{
    if (lock_fd >= 0)
        close(lock_fd);
    lock_fd = -1;
}

static int number(const char *text, int64_t minimum, int64_t maximum,
                  int64_t *result)
{
    if (!text || !*text)
        return -1;
    char *end;
    errno = 0;
    intmax_t value = strtoimax(text, &end, 10);
    if (errno || end == text || *end || value < minimum || value > maximum)
        return -1;
    *result = (int64_t)value;
    return 0;
}

static int unsigned_number(const char *text, uintmax_t maximum, uintmax_t *result)
{
    if (!text || *text < '0' || *text > '9')
        return -1;
    char *end;
    errno = 0;
    uintmax_t value = strtoumax(text, &end, 10);
    if (errno || *end || value > maximum)
        return -1;
    *result = value;
    return 0;
}

static size_t split_tabs(char *line, char **fields, size_t capacity)
{
    size_t count = 0;
    char *part = line;
    for (;;) {
        if (count == capacity)
            return capacity + 1;
        fields[count++] = part;
        char *tab = strchr(part, '\t');
        if (!tab)
            return count;
        *tab = '\0';
        part = tab + 1;
    }
}

static int restore_transaction(char **f)
{
    uintmax_t id, producer, worker;
    int64_t customer, type, source, destination, amount, created, completed;
    int64_t status, reason, worker_id;

    if (unsigned_number(f[1], UINT64_MAX, &id) || id == 0 ||
        number(f[2], INT_MIN, INT_MAX, &customer) ||
        number(f[3], DEPOSIT, TRANSFER, &type) ||
        number(f[4], INT_MIN, INT_MAX, &source) ||
        number(f[5], INT_MIN, INT_MAX, &destination) ||
        number(f[6], INT64_MIN, INT64_MAX, &amount) ||
        number(f[7], 0, INT64_MAX, &created) ||
        number(f[8], SUCCESS, REJECTED, &status) ||
        number(f[9], NONE, INTERNAL_ERROR, &reason) ||
        number(f[10], created, INT64_MAX, &completed) ||
        unsigned_number(f[11], ULONG_MAX, &producer) ||
        number(f[12], 0, INT_MAX, &worker_id) ||
        unsigned_number(f[13], ULONG_MAX, &worker) ||
        (status == SUCCESS && reason != NONE) ||
        (status == REJECTED && reason == NONE))
        return -1;

    TransactionRecord record = {
        .transaction = {
            .id = (uint64_t)id, .customer_id = (int)customer,
            .type = (TransactionType)type, .source_id = (int)source,
            .destination_id = (int)destination, .amount = amount,
            .created_at = created
        },
        .status = (TransactionStatus)status, .reason = (RejectReason)reason,
        .completed_at = completed, .producer_thread = (unsigned long)producer,
        .worker_id = (int)worker_id, .worker_thread = (unsigned long)worker
    };

    if (record.status == SUCCESS) {
        Account *account = find_account(record.transaction.source_id);
        if (!customer_exists(record.transaction.customer_id) || !account ||
            account->customer_id != record.transaction.customer_id || amount <= 0 ||
            (type == TRANSFER && (source == destination ||
                                 !find_account((int)destination))))
            return -1;
    }
    return history_restore(&record);
}

static int restore_line(char *line)
{
    char *fields[14];
    size_t n = split_tabs(line, fields, 14);
    int64_t id, owner, balance;

    if (n == 3 && strcmp(fields[0], "C") == 0 &&
        number(fields[1], 1, INT_MAX, &id) == 0)
        return customer_restore((int)id, fields[2]);

    if (n == 4 && strcmp(fields[0], "A") == 0 &&
        number(fields[1], 1, INT_MAX, &id) == 0 &&
        number(fields[2], 1, INT_MAX, &owner) == 0 &&
        number(fields[3], 0, INT64_MAX, &balance) == 0 &&
        customer_exists((int)owner))
        return account_restore((int)id, (int)owner, balance);

    if (n == 14 && strcmp(fields[0], "T") == 0)
        return restore_transaction(fields);

    return -1;
}

static int trim_line(char *line, ssize_t length)
{
    if (memchr(line, '\0', (size_t)length))
        return -1;
    while (length && (line[length - 1] == '\n' || line[length - 1] == '\r'))
        line[--length] = '\0';
    return 0;
}

static int load_snapshot(FILE *file)
{
    char *line = NULL;
    size_t capacity = 0, line_no = 0;
    ssize_t length;
    int failed = 0;
    while ((length = getline(&line, &capacity, file)) != -1) {
        ++line_no;
        if (trim_line(line, length) ||
            (line_no == 1 ? strcmp(line, "BANK_STATE\t1") != 0 :
             (*line && restore_line(line)))) {
            fprintf(stderr, "%s:%zu: invalid or duplicate data\n", STATE_FILE, line_no);
            failed = 1;
            break;
        }
    }
    if (!line_no || ferror(file) || (!failed && !feof(file)))
        failed = 1;
    free(line);
    return failed ? -1 : 0;
}

static int migrate_accounts(void)
{
    struct stat info;
    if (stat(CUSTOMERS_FILE, &info) == 0 || stat(HISTORY_FILE, &info) == 0) {
        fprintf(stderr, "%s is missing but exported data exists. Restore the state file.\n",
                STATE_FILE);
        return -1;
    }

    FILE *file = fopen(ACCOUNTS_FILE, "r");
    if (!file) {
        if (errno == ENOENT)
            return 0;
        perror(ACCOUNTS_FILE);
        return -1;
    }

    char *line = NULL;
    size_t capacity = 0, line_no = 0, imported = 0;
    ssize_t length;
    int failed = 0;
    while ((length = getline(&line, &capacity, file)) != -1) {
        ++line_no;
        char *state;
        if (trim_line(line, length)) {
            failed = 1;
            break;
        }
        char *id_text = strtok_r(line, " \t", &state);
        if (!id_text)
            continue;
        char *balance_text = strtok_r(NULL, " \t", &state);
        int64_t id, balance;
        if (number(id_text, 1, INT_MAX, &id) ||
            number(balance_text, 0, INT64_MAX, &balance) ||
            strtok_r(NULL, " \t", &state) || imported >= MAX_CUSTOMERS) {
            failed = 1;
            break;
        }
        int customer_id = (int)imported + 1;
        char name[CUSTOMER_NAME_SIZE];
        snprintf(name, sizeof name, "Legacy Customer %d", customer_id);
        if (customer_restore(customer_id, name) ||
            account_restore((int)id, customer_id, balance)) {
            failed = 1;
            break;
        }
        ++imported;
    }
    if (ferror(file) || (!failed && !feof(file)))
        failed = 1;
    free(line);
    if (fclose(file))
        failed = 1;
    if (failed) {
        fprintf(stderr, "%s:%zu: invalid legacy account file\n", ACCOUNTS_FILE, line_no);
        return -1;
    }
    if (imported)
        printf("[SYSTEM] Preserved %zu legacy accounts with assigned customer IDs.\n",
               imported);
    return 0;
}

static int check_log_checkpoint(void)
{
    struct stat info;
    if (stat(LOG_FILE, &info) != 0) {
        if (errno == ENOENT)
            return 0;
        perror(LOG_FILE);
        return -1;
    }
    if (!S_ISREG(info.st_mode))
        return 0;

    HistoryStats stats = history_stats();
    uint64_t last = 0;
    if (stats.total) {
        TransactionRecord record;
        if (history_at(stats.total - 1, &record))
            return -1;
        last = record.transaction.id;
    }

    FILE *file = fopen(LOG_FILE, "r");
    if (!file) {
        perror(LOG_FILE);
        return -1;
    }
    char *line = NULL;
    size_t capacity = 0;
    int failed = 0;
    while (getline(&line, &capacity, file) != -1) {
        if (strncmp(line, "TX=", 3) != 0)
            continue;
        char *end;
        errno = 0;
        const char *start = line + 3;
        uintmax_t id = strtoumax(start, &end, 10);
        if (errno || start == end || id > last) {
            fprintf(stderr, "%s contains transactions beyond the saved checkpoint. "
                    "Restore matching data or use a new data directory.\n", LOG_FILE);
            failed = 1;
            break;
        }
    }
    if (ferror(file) || (!failed && !feof(file)))
        failed = 1;
    free(line);
    if (fclose(file))
        failed = 1;
    return failed ? -1 : 0;
}

int load_state(void)
{
    FILE *file = fopen(STATE_FILE, "r");
    if (!file) {
        if (errno == ENOENT) {
            if (migrate_accounts())
                return -1;
            return check_log_checkpoint();
        }
        perror(STATE_FILE);
        return -1;
    }
    int result = load_snapshot(file);
    if (fclose(file))
        result = -1;
    return result ? -1 : check_log_checkpoint();
}

static int write_customers(FILE *file, int snapshot)
{
    CustomerStats stats = customers_stats();
    for (size_t i = 0; i < stats.total; ++i) {
        CustomerView customer;
        if (customer_view_at(i, &customer) ||
            fprintf(file, "%s%d\t%s\n", snapshot ? "C\t" : "",
                    customer.id, customer.name) < 0)
            return -1;
    }
    return 0;
}

static int write_accounts(FILE *file, int snapshot)
{
    size_t count = account_count();
    for (size_t i = 0; i < count; ++i) {
        AccountView account;
        if (account_view_at(i, &account) ||
            fprintf(file, "%s%d\t%d\t%" PRId64 "\n", snapshot ? "A\t" : "",
                    account.id, account.customer_id, account.balance) < 0)
            return -1;
    }
    return 0;
}

static int write_history(FILE *file, int snapshot)
{
    HistoryStats stats = history_stats();
    if (stats.pending || stats.processing)
        return -1;

    for (size_t i = 0; i < stats.total; ++i) {
        TransactionRecord r;
        if (history_at(i, &r))
            return -1;
        const Transaction *t = &r.transaction;
        if (snapshot) {
            if (fprintf(file, "T\t%" PRIu64 "\t%d\t%d\t%d\t%d\t%" PRId64
                        "\t%" PRId64 "\t%d\t%d\t%" PRId64 "\t%lu\t%d\t%lu\n",
                        t->id, t->customer_id, t->type, t->source_id, t->destination_id,
                        t->amount, t->created_at, r.status, r.reason, r.completed_at,
                        r.producer_thread, r.worker_id, r.worker_thread) < 0)
                return -1;
        } else {
            char created[32], completed[32];
            format_timestamp(t->created_at, created);
            format_timestamp(r.completed_at, completed);
            if (fprintf(file, "%" PRIu64 "\t%d\t%s\t%d\t%d\t%" PRId64
                        "\t%s\t%s\t%s\t%s\t%lu\t%d\t%lu\n",
                        t->id, t->customer_id, transaction_type_name(t->type),
                        t->source_id, t->destination_id, t->amount, created, completed,
                        transaction_status_name(r.status), reject_reason_name(r.reason),
                        r.producer_thread, r.worker_id, r.worker_thread) < 0)
                return -1;
        }
    }
    return 0;
}

static int write_snapshot(FILE *file)
{
    return fprintf(file, "BANK_STATE\t1\n") < 0 ||
           write_customers(file, 1) || write_accounts(file, 1) ||
           write_history(file, 1) ? -1 : 0;
}

static int export_customers(FILE *file)
{
    return write_customers(file, 0);
}

static int export_accounts(FILE *file)
{
    return write_accounts(file, 0);
}

static int export_history(FILE *file)
{
    if (fputs("ID\tCustomer\tType\tSource\tDestination\tAmount\tCreated UTC\tCompleted UTC\tStatus\tReason\tProducer pthread\tWorker\tWorker pthread\n", file) == EOF)
        return -1;
    return write_history(file, 0);
}

static int atomic_write(const char *path, int (*writer)(FILE *))
{
    char temp[128];
    int length = snprintf(temp, sizeof temp, "%s.tmp.XXXXXX", path);
    if (length < 0 || (size_t)length >= sizeof temp)
        return -1;

    int fd = mkstemp(temp);
    if (fd < 0) {
        perror(path);
        return -1;
    }
    FILE *file = fdopen(fd, "w");
    if (!file) {
        perror(path);
        close(fd);
        unlink(temp);
        return -1;
    }

    int failed = writer(file) != 0;
    if (fflush(file) || fsync(fd))
        failed = 1;
    if (fclose(file))
        failed = 1;
    if (!failed && rename(temp, path))
        failed = 1;
    if (failed) {
        fprintf(stderr, "Could not save %s.\n", path);
        unlink(temp);
        return -1;
    }
    return 0;
}

int save_state(void)
{
    // Pehle ek mukammal snapshot save hota hai, phir readable reports.
    if (atomic_write(STATE_FILE, write_snapshot))
        return -1;

    int failed = 0;
    if (atomic_write(CUSTOMERS_FILE, export_customers))
        failed = 1;
    if (atomic_write(ACCOUNTS_FILE, export_accounts))
        failed = 1;
    if (atomic_write(HISTORY_FILE, export_history))
        failed = 1;
    if (failed)
        fprintf(stderr, "State saved, but one or more readable exports failed.\n");
    return failed ? -1 : 0;
}
