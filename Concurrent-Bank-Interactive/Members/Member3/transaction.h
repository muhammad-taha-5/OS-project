#ifndef TRANSACTION_H
#define TRANSACTION_H

#include "queue.h"

typedef enum {
    PENDING, PROCESSING, SUCCESS, REJECTED
} TransactionStatus;

typedef enum {
    NONE, INVALID_CUSTOMER, INVALID_ACCOUNT, NOT_OWNER, INVALID_AMOUNT,
    INSUFFICIENT_FUNDS, SAME_ACCOUNT, BALANCE_OVERFLOW, INVALID_TYPE,
    QUEUE_UNAVAILABLE, THREAD_FAILURE, INTERNAL_ERROR
} RejectReason;

typedef struct {
    TransactionStatus status;
    RejectReason reason;
} TransactionResult;

TransactionResult deposit(int customer_id, int account_id, int64_t amount);
TransactionResult withdraw(int customer_id, int account_id, int64_t amount);
TransactionResult transfer(int customer_id, int source_id, int destination_id,
                           int64_t amount);
TransactionResult process_transaction(const Transaction *transaction);
const char *transaction_status_name(TransactionStatus status);
const char *reject_reason_name(RejectReason reason);

#endif
