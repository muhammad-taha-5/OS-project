#define _POSIX_C_SOURCE 200809L
#include "account.h"
#include "customer.h"
#include "history.h"
#include "logger.h"
#include "menu.h"
#include "queue.h"
#include "storage.h"
#include "worker.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void usage(const char *program)
{
    printf("Usage: %s [--workers 1-32] [--data-dir DIRECTORY]\n", program);
}

int main(int argc, char **argv)
{
    size_t desired = 3;
    const char *directory = ".";
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return EXIT_SUCCESS;
        }
        if (strcmp(argv[i], "--data-dir") == 0 && i + 1 < argc) {
            directory = argv[++i];
        } else if (strcmp(argv[i], "--workers") == 0 && i + 1 < argc) {
            char *end;
            errno = 0;
            long n = strtol(argv[++i], &end, 10);
            if (errno || *end || n < 1 || n > MAX_WORKERS) {
                usage(argv[0]);
                return EXIT_FAILURE;
            }
            desired = (size_t)n;
        } else {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    if (mkdir(directory, 0777) && errno != EEXIST) {
        perror(directory);
        return EXIT_FAILURE;
    }
    if (chdir(directory)) {
        perror(directory);
        return EXIT_FAILURE;
    }
    if (storage_lock())
        return EXIT_FAILURE;

    int failed = 0, queue_ready = 0, logger_ready = 0, state_ready = 0;
    if (load_state()) {
        fprintf(stderr, "[ERROR] Could not load data. Existing files were left unchanged.\n");
        failed = 1;
        goto cleanup;
    }
    state_ready = 1;

    if (queue_init()) {
        failed = 1;
        goto cleanup;
    }
    queue_ready = 1;

    if (logger_init(LOG_FILE)) {
        failed = 1;
        goto cleanup;
    }
    logger_ready = 1;

    int actual = start_workers(desired);
    if (actual <= 0) {
        fprintf(stderr, "[ERROR] No worker threads could start.\n");
        failed = 1;
        goto shutdown;
    }

    printf("[SYSTEM] Loaded %zu customers, %zu accounts, %zu past transactions.\n",
           customers_stats().total, account_count(), history_stats().total);
    printf("[SYSTEM] Started %d worker threads (queue capacity %d).\n",
           actual, QUEUE_CAPACITY);

    if (run_menu(&queue_ready))
        failed = 1;

shutdown:
    puts("[SYSTEM] Finishing pending transactions.");
    // Pehle producer threads join, phir queue close aur workers join.
    if (customers_shutdown()) {
        fprintf(stderr, "[ERROR] Customer join failed. State not saved.\n");
        return EXIT_FAILURE;
    }
    if (queue_ready) {
        if (queue_close()) {
            fprintf(stderr, "[ERROR] Queue close failed. State not saved.\n");
            return EXIT_FAILURE;
        }
        int joined = join_workers();
        if (joined == -2) {
            fprintf(stderr, "[ERROR] Worker join failed. State not saved.\n");
            return EXIT_FAILURE;
        }
        if (joined)
            failed = 1;
    }

    HistoryStats stats = history_stats();
    if (stats.pending || stats.processing) {
        failed = 1;
        for (size_t i = 0; i < stats.total; ++i) {
            TransactionRecord record;
            if (history_at(i, &record) == 0 &&
                (record.status == PENDING || record.status == PROCESSING))
                finish_and_log(record.transaction.id,
                               (TransactionResult){REJECTED, INTERNAL_ERROR});
        }
        stats = history_stats();
    }

    if (state_ready && save_state()) {
        fprintf(stderr, "[ERROR] Final persistence failed. Check the data directory.\n");
        failed = 1;
    } else {
        printf("[SAVING] Saved customers, accounts and transaction history.\n");
    }
    printf("[SYSTEM] Total history: %zu successful, %zu rejected.\n",
           stats.successful, stats.rejected);

cleanup:
    if (logger_ready && logger_close()) {
        fprintf(stderr, "[ERROR] Transaction log write/close failed.\n");
        failed = 1;
    }
    if (queue_ready && queue_destroy())
        failed = 1;
    if (workers_destroy())
        failed = 1;
    if (customers_destroy())
        failed = 1;
    if (destroy_accounts())
        failed = 1;
    history_destroy();
    storage_unlock();
    puts(failed ? "[SYSTEM] Finished with errors." : "[SYSTEM] Shutdown complete.");
    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
