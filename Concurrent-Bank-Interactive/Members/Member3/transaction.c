#include "transaction.h"
#include "account.h"
#include "customer.h"

static TransactionResult accepted(void)
{
    return (TransactionResult){SUCCESS, NONE};
}

static TransactionResult rejected(RejectReason reason)
{
    return (TransactionResult){REJECTED, reason};
}

TransactionResult deposit(int customer_id, int account_id, int64_t amount)
{
    if (amount <= 0)
        return rejected(INVALID_AMOUNT);
    Account *account = find_account(account_id);
    if (!account)
        return rejected(INVALID_ACCOUNT);
    if (account->customer_id != customer_id)
        return rejected(NOT_OWNER);
    if (pthread_mutex_lock(&account->mutex))
        return rejected(INTERNAL_ERROR);

    TransactionResult result = rejected(BALANCE_OVERFLOW);
    if (account->balance <= INT64_MAX - amount) {
        account->balance += amount;
        result = accepted();
    }
    pthread_mutex_unlock(&account->mutex);
    return result;
}

TransactionResult withdraw(int customer_id, int account_id, int64_t amount)
{
    if (amount <= 0)
        return rejected(INVALID_AMOUNT);
    Account *account = find_account(account_id);
    if (!account)
        return rejected(INVALID_ACCOUNT);
    if (account->customer_id != customer_id)
        return rejected(NOT_OWNER);
    if (pthread_mutex_lock(&account->mutex))
        return rejected(INTERNAL_ERROR);

    TransactionResult result = rejected(INSUFFICIENT_FUNDS);
    if (account->balance >= amount) {
        account->balance -= amount;
        result = accepted();
    }
    pthread_mutex_unlock(&account->mutex);
    return result;
}

TransactionResult transfer(int customer_id, int source_id, int destination_id,
                           int64_t amount)
{
    if (amount <= 0)
        return rejected(INVALID_AMOUNT);
    if (source_id == destination_id)
        return rejected(SAME_ACCOUNT);

    Account *source = find_account(source_id);
    Account *destination = find_account(destination_id);
    if (!source || !destination)
        return rejected(INVALID_ACCOUNT);
    if (source->customer_id != customer_id)
        return rejected(NOT_OWNER);

    // Dono transfers mein choti account ID ka lock pehle lagega.
    Account *first = source_id < destination_id ? source : destination;
    Account *second = first == source ? destination : source;
    if (pthread_mutex_lock(&first->mutex))
        return rejected(INTERNAL_ERROR);
    if (pthread_mutex_lock(&second->mutex)) {
        pthread_mutex_unlock(&first->mutex);
        return rejected(INTERNAL_ERROR);
    }

    TransactionResult result;
    if (source->balance < amount) {
        result = rejected(INSUFFICIENT_FUNDS);
    } else if (destination->balance > INT64_MAX - amount) {
        result = rejected(BALANCE_OVERFLOW);
    } else {
        source->balance -= amount;
        destination->balance += amount;
        result = accepted();
    }
    pthread_mutex_unlock(&second->mutex);
    pthread_mutex_unlock(&first->mutex);
    return result;
}

TransactionResult process_transaction(const Transaction *t)
{
    if (!t || !customer_exists(t->customer_id))
        return rejected(INVALID_CUSTOMER);
    switch (t->type) {
    case DEPOSIT: return deposit(t->customer_id, t->source_id, t->amount);
    case WITHDRAW: return withdraw(t->customer_id, t->source_id, t->amount);
    case TRANSFER: return transfer(t->customer_id, t->source_id,
                                    t->destination_id, t->amount);
    default: return rejected(INVALID_TYPE);
    }
}

const char *transaction_status_name(TransactionStatus status)
{
    switch (status) {
    case PENDING: return "PENDING";
    case PROCESSING: return "PROCESSING";
    case SUCCESS: return "SUCCESS";
    case REJECTED: return "REJECTED";
    default: return "UNKNOWN";
    }
}

const char *reject_reason_name(RejectReason reason)
{
    switch (reason) {
    case NONE: return "NONE";
    case INVALID_CUSTOMER: return "INVALID_CUSTOMER";
    case INVALID_ACCOUNT: return "INVALID_ACCOUNT";
    case NOT_OWNER: return "ACCOUNT_NOT_OWNED";
    case INVALID_AMOUNT: return "INVALID_AMOUNT";
    case INSUFFICIENT_FUNDS: return "INSUFFICIENT_FUNDS";
    case SAME_ACCOUNT: return "SAME_ACCOUNT";
    case BALANCE_OVERFLOW: return "BALANCE_OVERFLOW";
    case INVALID_TYPE: return "INVALID_TYPE";
    case QUEUE_UNAVAILABLE: return "QUEUE_UNAVAILABLE";
    case THREAD_FAILURE: return "THREAD_FAILURE";
    case INTERNAL_ERROR: return "INTERNAL_ERROR";
    default: return "UNKNOWN";
    }
}
