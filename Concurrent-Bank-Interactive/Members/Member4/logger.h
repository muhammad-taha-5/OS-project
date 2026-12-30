#ifndef LOGGER_H
#define LOGGER_H

#include "history.h"

#define LOG_FILE "transactions.log"

int logger_init(const char *path);
void finish_and_log(uint64_t id, TransactionResult result);
int logger_failed(void);
int logger_close(void);
void format_timestamp(int64_t timestamp, char text[32]);

#endif
