#define _POSIX_C_SOURCE 200809L
#include "logger.h"

#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>

static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *log_file;
static int write_failed;

void format_timestamp(int64_t timestamp, char text[32])
{
    time_t value = (time_t)timestamp;
    struct tm parts;
    if (!gmtime_r(&value, &parts) ||
        !strftime(text, 32, "%Y-%m-%d %H:%M:%S UTC", &parts))
        snprintf(text, 32, "%" PRId64, timestamp);
}

int logger_init(const char *path)
{
    log_file = fopen(path, "a");
    if (!log_file) {
        perror(path);
        return -1;
    }
    return 0;
}

void finish_and_log(uint64_t id, TransactionResult result)
{
    TransactionRecord record;
    int found = history_finish(id, result, &record);
    pthread_mutex_lock(&log_mutex);
    if (found || !log_file) {
        write_failed = 1;
    } else {
        const Transaction *t = &record.transaction;
        char timestamp[32];
        format_timestamp(record.completed_at, timestamp);

        // Mukammal record ek hi mutex ke andar file mein likha jata hai.
        if (fprintf(log_file,
                    "TX=%" PRIu64 " | %s | Customer=%d | %s | "
                    "Source=%d | Destination=%d | Amount=%" PRId64
                    " | %s | Reason=%s | Producer=%lu | Worker=%d/%lu\n",
                    t->id, timestamp, t->customer_id, transaction_type_name(t->type),
                    t->source_id, t->destination_id, t->amount,
                    transaction_status_name(record.status), reject_reason_name(record.reason),
                    record.producer_thread, record.worker_id, record.worker_thread) < 0 ||
            fflush(log_file) == EOF)
            write_failed = 1;
    }
    pthread_mutex_unlock(&log_mutex);
}

int logger_failed(void)
{
    pthread_mutex_lock(&log_mutex);
    int failed = write_failed;
    pthread_mutex_unlock(&log_mutex);
    return failed;
}

int logger_close(void)
{
    int failed = write_failed;
    if (log_file && fclose(log_file))
        failed = 1;
    if (pthread_mutex_destroy(&log_mutex))
        failed = 1;
    log_file = NULL;
    return failed ? -1 : 0;
}
