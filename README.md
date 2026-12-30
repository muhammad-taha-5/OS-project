# Concurrent Bank Transaction System (Interactive)

C11 and POSIX threads | Linux / Windows Subsystem for Linux (WSL)

This is the upgraded version of the uploaded OS project. It keeps the
member-wise source directories, bounded circular queue, per-account mutexes,
ordered transfer locks and protected logging. A menu now creates and
processes real requests during the run. The program does not execute the
old demonstration transaction file at startup.

## 1. Build and run

Extract the ZIP, open a Linux or WSL terminal inside the project folder,
and run:

    make
    ./bank_system

GCC, GNU Make and POSIX pthreads are required. The automated tests also use
Python 3. Native Windows builds have not been verified.

The main menu remains available until option 15 is selected or input ends.
The default worker count is 3. Change it with option 13 or launch with:

    ./bank_system --workers 6

The shipped dataset retains the original account IDs 101, 102 and 103 and
balances 5000, 8000 and 12000. The old format did not include ownership, so
one placeholder customer is assigned to each account in original file
order (customer IDs 1, 2 and 3). New customers and accounts receive the next
available ID automatically. Original input files are in the legacy folder.

For a completely empty bank, without modifying the shipped data, use a
new directory name:

    ./bank_system --data-dir my_first_bank

The directory is created if it does not exist. Run the same command again
to reopen that bank. Do not point two running instances at the same
directory. The program uses a file lock to reject an overlapping instance.

## 2. Menu

| Option | Operation |
| --- | --- |
| 1 | Create a customer and start a real producer thread |
| 2 | Create a bank account linked to an existing customer |
| 3 | View or search customers (enter customer ID, or 0 for all) |
| 4 | View all accounts and their current balances |
| 5 | Search one account by ID |
| 6 | Deposit / credit |
| 7 | Withdraw / debit |
| 8 | Transfer between two accounts |
| 9 | Prepare and submit a batch of parallel requests |
| 10 | Search a transaction by its unique ID |
| 11 | View an account's incoming and outgoing transaction history |
| 12 | View all transactions and their current statuses |
| 13 | Configure 1-32 workers |
| 14 | View active threads, queue occupancy, wait counts and peak busy workers |
| 15 | Finish pending requests, save and exit |

Choose a customer ID and their source account when making a transaction.
A transfer may credit an account owned by a different customer.
Balances and amounts are signed 64-bit whole units, consistent with the
original project. Initial balances cannot be negative. Invalid transaction
amounts, missing IDs, ownership violations, insufficient funds, equal
transfer IDs and balance overflow produce REJECTED history entries.

Single requests wait for their final result and show updated balances.
Option 9 accepts up to 10,000 requests. First prepare the complete batch;
then each relevant customer producer delivers requests into the five-slot
queue. Choose 1 to wait for completion, or 0 to return to the menu and
observe pending/processing/completed records. The same customer's queued
requests are submitted in order. Worker completion order may vary.

## 3. How the threads work

Main is the only thread that reads terminal input.

Each new customer gets an actual pthread. Customers restored from disk start
their producer lazily when first submitting a request. Their mailboxes hold
staged requests. Under the customer registry mutex, batch requests are assigned
to the appropriate mailboxes before producers are signaled. Each producer
releases that mutex before entering enqueue().

The shared circular queue maintains front, rear and count. Its five slots,
mutex and not_full/not_empty condition variables coordinate the producers and
worker threads. Both queue waits use while loops.

Workers call dequeue(), update transaction history to PROCESSING, validate and
execute the operation, and record SUCCESS or REJECTED with the reason. The
account registry protects lookup and creation. Account records stay at fixed
addresses, and their own mutexes protect balance checks and updates. A transfer
takes the lower account ID lock first and then the higher ID lock.

The history registry protects the record array and transaction sequence.
The logger writes each completed record under a separate mutex. Native Linux
pthread identifiers, logical worker IDs and measured queue/worker statistics
are displayed by the menu. A native pthread identifier may be reused when
threads are joined and recreated. Peak busy workers counts workers handling
requests, including time spent waiting on account or log locks.

Worker reconfiguration waits for existing customer mailboxes and history to
drain, closes the queue, joins the old pool, and creates a new pool. Existing
customers and their history remain available. On exit, producers finish and
join before the queue closes. Workers process the remaining requests and
join before the state is saved and synchronization resources are destroyed.

## 4. Persistence

All data paths are relative to the current working directory or --data-dir.

| File | Purpose |
| --- | --- |
| bank_state.txt | Authoritative versioned snapshot of customers, accounts and completed history |
| customers.txt | Readable customer export (customer ID, name) |
| accounts.txt | Readable account export (account ID, customer ID, balance) |
| transaction_history.txt | Tab-separated full transaction history |
| transactions.log | Append-only log of accepted and rejected outcomes |
| bank.lock | Advisory process lock, managed by the application |

The application reads bank_state.txt on startup. If no state exists, it can
import the original two-column account file and assign placeholder owners.
Old transaction input is preserved but never replayed automatically. A
missing authoritative state with new-format exports, malformed or duplicate
data, or a log with transaction IDs beyond the saved state causes a clear
error. These checks avoid silently overwriting data or reusing logged IDs.

The snapshot is written to a temporary file, flushed and atomically renamed
after joining threads on Save and Exit (or an orderly EOF). Readable exports
are regenerated from the saved snapshot. IDs continue above the maximum
saved customer, account and transaction ID after restart. Use option 15 rather
than terminating the process forcibly. File errors produce a nonzero exit
status. If the log fails during execution, completed balance changes are
still saved and the error is reported.

The project is a single-process educational simulation. It is not a
production banking database and does not implement authentication, a durable
write-ahead journal or automatic recovery after a crash/power failure. Back
up the entire data directory before manually editing or restoring files.
Names are limited to 63 bytes, customers and accounts to 1,000 each, and
workers to 32. The default queue capacity is 5. A log record is written
when an operation completes; balances persist on graceful shutdown.

## 5. Demo

For hands-on use, create a new data directory and enter choices manually.
A captured terminal session using real prompts is in demo/terminal_session.txt.
To reproduce it, use an unused directory:

    ./bank_system --data-dir demo_run_1 < demo/menu_input.txt

This creates three customers and three accounts, resizes the worker pool,
performs three single transactions, submits six batch requests (one
rejected), searches history and saves. Expected final balances are 5600,
3500 and 825. The actual saved output is in demo/example_state.

For a larger parallel example, choose another unused directory:

    ./bank_system --data-dir demo_run_2 --workers 6 < demo/parallel_input.txt

The 600-request workload is generated through the interactive batch menu.
It records measured worker/queue statistics and saves balances of 1150,
1000 and 1150. The captured results are in demo/parallel_summary.txt.
Use a fresh directory for each scripted replay because IDs and balances
persist.

## 6. Tests

    make test
    make test-tsan
    make test-sanitize

The suite submits actual menu inputs in isolated temporary directories.
It covers all 15 options, live creation, multiple accounts per owner,
deposit, withdrawal, opposite transfers, background batch drain, worker
pool resizing, unique IDs on restart, full/empty queue behavior, exact
history/log counts, numeric validation, duplicate records, legacy import,
file failures, simultaneous instances and failed atomic saves.

The 5,017-request stress case uses five independent customer producer
threads and six workers, and verifies that the queue reaches its capacity,
at least two workers are busy concurrently, and final balances/logs match.
The suite has also been run under ThreadSanitizer and AddressSanitizer/
UndefinedBehaviorSanitizer. LeakSanitizer is disabled for the sanitizer target
because the execution environment may not support leak tracing. Sanitizers
are testing aids and do not prove correctness for every possible schedule.
Actual results are in Members/Member4/tests/test_results.txt.

    make clean

This removes executables only. Data and logs are preserved.

## 7. Source ownership

| Member | Main files | Responsibility |
| --- | --- | --- |
| 1 | Members/Member1/account.c, account.h | Dynamic account registry, account-level mutexes and safe balance snapshots |
| 2 | Members/Member2/customer.c, customer.h, queue.c, queue.h | Dynamic producer threads, mailboxes, bounded circular queue |
| 3 | Members/Member3/transaction.c, transaction.h, worker.c, worker.h, history.c, history.h | Workers, transaction validation, lock ordering, history |
| 4 | Members/Member4/main.c, menu.c, menu.h, storage.c, storage.h, logger.c, logger.h, tests/ | Menu, integration, persistence, logging, worker coordination and tests |
| Shared | Makefile, README.md and root data files | Build configuration, documentation and persistent runtime data |

Each member's source files are now grouped under their own Members/MemberN
directory, including Member 4. The root Makefile compiles these files with
the correct source and header paths. Run make and ./bank_system from the
project root so the default data files are found. The test script accepts an
explicit executable path, or can locate bank_system in the project root
automatically when invoked without an argument.

Additional member-wise notes are in docs/MEMBERWISE_CHANGES.md.
