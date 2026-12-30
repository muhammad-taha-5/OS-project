# Member-wise implementation in the interactive version

## Member 1
Retains fixed-address shared account records and their mutexes. Adds the
owner customer ID and functions for dynamic account creation and thread-safe
account lookup/listing. Account locks are never copied or relocated. The
account snapshot written during shutdown is coordinated through storage.c.

## Member 2
Extends Transaction with an ID and timestamp. Preserves the circular queue,
mutex, two condition variables, while-loop waits and queue closure. Adds
measured queue stats. Customers now have a persistent registry, a private
request mailbox, a real producer pthread and an assigned name/ID. New
customers start threads during menu execution. Restored customers activate
when they submit their first request. All requests in a batch are assigned
before producers are signaled.

## Member 3
Retains account-level critical sections and ascending ID transfer lock order.
Adds account ownership checks, rejection reasons and overflow protection.
Workers are sized dynamically and record processing state, worker IDs,
and actual pthread identifiers. The history registry allocates unique
transaction IDs and supports synchronized search and account history views.

## Member 4
All seven source and header files are in Members/Member4, alongside tests/.
The root Makefile references the member directories, including Member 4.
Replaces the original batch-only main with a persistent 15-option menu.
Coordinates queue, logger, active producers, worker creation/reconfiguration
and graceful shutdown. Implements canonical file storage and readable
exports, protected append-only logs, build targets, actual menu tests and
demo evidence. The original project specifications and sample inputs are
preserved in legacy for reference.

## Viva workflow

- Explain why all console input belongs to main.
- Show a created customer producer and two linked accounts.
- Submit deposits and opposite transfers for different customers via option 9.
- Use option 14 to explain queue limits and the measured number of active workers.
- Show the transaction IDs, reasons and account history using options 10 and 11.
- Exit using option 15 and reopen the same data directory to demonstrate persistence.
- Run make test and make test-tsan to show the automated verification results.
