<div align="center">

# Concurrent Bank Transaction System

### A Multithreaded, Menu-Driven Banking Application

**Operating Systems Project | C11 · POSIX Threads · Linux / WSL**

`Interactive CLI` · `Producer–Consumer` · `Mutex Synchronization` · `Persistent Storage`

| Menu operations | Worker pool | Shared queue | Stress-tested requests |
| :---: | :---: | :---: | :---: |
| **15** | **1–32 threads** | **5 slots** | **5,017** |

Create customers, open accounts, deposit, withdraw, transfer money and execute
multiple transactions concurrently — directly from the terminal.

</div>

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [Core Features](#2-core-features)
3. [System Context and Architecture](#3-system-context-and-architecture)
4. [Data Model and UML-Style Diagram](#4-data-model-and-uml-style-diagram)
5. [Transaction Workflows](#5-transaction-workflows)
6. [Multithreading and Synchronization](#6-multithreading-and-synchronization)
7. [Persistence and Shutdown](#7-persistence-and-shutdown)
8. [Technology Stack](#8-technology-stack)
9. [Project Structure and Member Responsibilities](#9-project-structure-and-member-responsibilities)
10. [Getting Started](#10-getting-started)
11. [Interactive Menu and Demonstration](#11-interactive-menu-and-demonstration)
12. [Testing and Results](#12-testing-and-results)
13. [Limitations and Future Scope](#13-limitations-and-future-scope)

---

## 1. Project Overview

The **Concurrent Bank Transaction System** is an interactive banking simulation
designed to demonstrate how operating systems handle concurrent access to shared
resources. The application is written in C and uses real POSIX threads rather
than simulated concurrent tasks.

A terminal operator can create customers and accounts at runtime, perform
banking operations, submit batches of requests, configure the worker pool and
inspect transaction histories. Customer producer threads submit requests into a
shared bounded circular queue. Worker consumer threads retrieve requests and
execute banking operations using account-level synchronization.

### The problem and our approach

| Operating systems challenge | Implementation |
| --- | --- |
| Several customers may submit transactions at the same time | Independent customer producer threads and a shared transaction queue |
| Two workers may access the same balance | A dedicated mutex for every account |
| A queue can become full or empty | Condition variables and a bounded circular buffer |
| Opposite transfers may deadlock | Acquire account locks in ascending account ID order |
| Concurrent log writes can interleave | A dedicated logging mutex |
| Bank records must survive a restart | File-based state, persistent IDs and orderly shutdown |

> **Project status:** The menu-driven application, member-wise integration and
> automated tests are implemented. Captured test results and terminal sessions
> are included in the project. This is an educational banking simulation, not
> a live financial service.

---

## 2. Core Features

| Feature | Description |
| --- | --- |
| 👤 **Customer management** | Create customers, generate unique IDs and search existing customer records. |
| 🏦 **Account management** | Open one or more accounts per customer, validate initial balances and search by account ID. |
| 💳 **Banking operations** | Deposit, withdraw and transfer whole-unit amounts with validation. |
| ⚙️ **Parallel requests** | Submit up to 10,000 transactions in a batch with multiple customer producers. |
| 🧵 **Configurable workers** | Start with 3 workers by default; configure between 1 and 32 at runtime. |
| 🔍 **Transaction tracking** | Unique transaction IDs, timestamps, statuses, rejection reasons and per-account history. |
| 📊 **Runtime monitoring** | Active producers, worker activity, queue occupancy, condition waits and peak concurrency. |
| 🔒 **Safe shared access** | Per-account locks, protected registries, queue conditions and consistent transfer lock order. |
| 💾 **Persistent storage** | Retain customers, accounts, history and unique IDs across orderly restarts. |

---

## 3. System Context and Architecture

### 3.1 System context diagram

The **terminal operator** is the external user of the application. Customer
threads represent customers internally; they are not separate terminal sessions.

```mermaid
flowchart LR
    U(["Terminal operator"])
    S["Concurrent Bank<br/>Transaction System"]
    D[("Local data directory<br/>Customers · Accounts · History")]
    L[("Transaction log")]

    U -->|"Menu choices, names, IDs, amounts"| S
    S -->|"Results, balances, thread statistics"| U
    D -->|"Restore saved state"| S
    S -->|"Save completed state"| D
    S -->|"Record transaction outcomes"| L

    classDef actor fill:#dbeafe,stroke:#2563eb,color:#172554
    classDef system fill:#0f766e,stroke:#115e59,color:#ffffff
    classDef data fill:#fef3c7,stroke:#d97706,color:#451a03
    class U actor
    class S system
    class D,L data
```

### 3.2 High-level system architecture

```mermaid
flowchart TD
    U(["Terminal operator"])
    M["Main thread<br/>Interactive menu and coordinator"]
    H["Transaction history<br/>Assign unique ID · PENDING"]
    C["Customer registry<br/>Distribute requests to mailboxes"]

    subgraph Producers["Member 2 · Customer producers"]
        direction LR
        P1["Customer 1<br/>pthread"]
        P2["Customer 2<br/>pthread"]
        PN["Customer N<br/>pthread"]
    end

    Q["Bounded circular queue · 5 slots<br/>Queue mutex · not_full · not_empty"]

    subgraph Consumers["Member 3 · Worker consumers"]
        direction LR
        W1["Worker 1"]
        W2["Worker 2"]
        WN["Worker N"]
    end

    T["Transaction processing<br/>Deposit · Withdraw · Transfer"]
    A["Member 1 · Account registry<br/>Individual account mutexes"]
    R["History update<br/>SUCCESS or REJECTED"]
    L[("Member 4 · Protected transaction log")]
    F[("Member 4 · State snapshot and exports")]

    U --> M --> H --> C
    C --> P1 & P2 & PN
    P1 & P2 & PN -->|"enqueue()"| Q
    Q -->|"dequeue()"| W1 & W2 & WN
    W1 & W2 & WN --> T
    T <-->|"Locked balance access"| A
    T --> R
    R --> L
    R -.->|"Search and history"| M
    M -->|"Save after joining threads"| F

    classDef control fill:#dbeafe,stroke:#2563eb,color:#172554
    classDef producer fill:#dcfce7,stroke:#16a34a,color:#14532d
    classDef buffer fill:#fef3c7,stroke:#d97706,color:#451a03
    classDef worker fill:#ede9fe,stroke:#7c3aed,color:#312e81
    classDef resource fill:#ccfbf1,stroke:#0f766e,color:#134e4a
    classDef storage fill:#f1f5f9,stroke:#64748b,color:#0f172a
    class U,M,H control
    class C,P1,P2,PN producer
    class Q buffer
    class W1,W2,WN,T worker
    class A,R resource
    class L,F storage
```

The main thread is the only thread reading terminal input. It registers
transaction requests and assigns them to customer mailboxes. The customer
threads call `enqueue()`, whereas worker threads call `dequeue()`.
Accounts are shared in memory and protected individually, allowing unrelated
accounts to be processed without a single global balance lock.

---

## 4. Data Model and UML-Style Diagram

The implementation uses **C structures and functions**, not object-oriented
classes. The following UML-style structural diagram represents the actual
core records and their logical relationships. The queue and worker pool are
module-level shared data, illustrated as components for clarity.

```mermaid
classDiagram
    direction TB

    class Customer {
        <<struct>>
        int id
        char name[64]
        pthread_t thread
        pthread_cond_t ready
        int active
        RequestNode* head
        RequestNode* tail
    }

    class Account {
        <<struct>>
        int id
        int customer_id
        int64_t balance
        pthread_mutex_t mutex
    }

    class Transaction {
        <<struct>>
        uint64_t id
        int customer_id
        TransactionType type
        int source_id
        int destination_id
        int64_t amount
        int64_t created_at
    }

    class TransactionRecord {
        <<struct>>
        Transaction transaction
        TransactionStatus status
        RejectReason reason
        int64_t completed_at
        unsigned long producer_thread
        int worker_id
        unsigned long worker_thread
    }

    class QueueModule {
        <<module>>
        Transaction buffer[5]
        int front
        int rear
        int count
        int closed
        pthread_mutex_t queue_mutex
        pthread_cond_t not_full
        pthread_cond_t not_empty
        enqueue()
        dequeue()
        queue_close()
    }

    class Worker {
        <<struct>>
        pthread_t thread
        WorkerView view
        int started
        int failed
    }

    Customer "1" --> "0..*" Account : owns
    Customer "1" --> "0..*" Transaction : submits
    Transaction --> Account : source
    Transaction --> Account : destination for transfer
    TransactionRecord "1" *-- "1" Transaction : embeds
    QueueModule "1" o-- "0..5" Transaction : stores queued copies
    Customer --> QueueModule : produces
    Worker --> QueueModule : consumes
    Worker --> TransactionRecord : completes
```

Ownership and transaction relationships are represented through IDs; the
diagram does not imply that customer records contain account pointers.
An invalid request may still have a history record referencing an ID that
does not exist.

| Record / resource | Purpose |
| --- | --- |
| `Customer` | Identity, name, producer thread and pending-request mailbox |
| `Account` | Account ID, owner ID, 64-bit balance and individual mutex |
| `Transaction` | Request ID, customer ID, type, accounts, amount and timestamp |
| `TransactionRecord` | Request plus processing status, reason, timestamps and thread identifiers |
| `QueueModule` | Five-slot circular buffer with mutex and condition variables |
| `Worker` | Consumer thread, identity and processing statistics |

The fixed account array keeps mutex-bearing account records at stable addresses
while new accounts are created.

---

## 5. Transaction Workflows

### 5.1 Transaction lifecycle

```mermaid
flowchart TD
    A(["User selects banking operation"]) --> B["Read customer ID, account ID and amount"]
    B --> C["Register unique transaction ID"]
    C --> D["PENDING<br/>Customer mailbox / queue"]
    D --> E["PROCESSING<br/>Worker retrieves request"]
    E --> F{"Request valid and<br/>balance operation allowed?"}
    F -->|"Yes"| G["Update balances under account locks"]
    F -->|"No"| H["Preserve balances"]
    G --> I["SUCCESS"]
    H --> J["REJECTED + reason"]
    D -.->|"Submission or thread failure"| J
    I & J --> K["Update protected history and write log"]
    K --> L(["Result available by transaction ID"])

    classDef normal fill:#dbeafe,stroke:#2563eb,color:#172554
    classDef pending fill:#fef3c7,stroke:#d97706,color:#451a03
    classDef good fill:#dcfce7,stroke:#16a34a,color:#14532d
    classDef bad fill:#fee2e2,stroke:#dc2626,color:#7f1d1d
    class A,B,C,E,K,L normal
    class D,F pending
    class G,I good
    class H,J bad
```

### 5.2 Sequence diagram — a deposit request

The main thread waits for a single transaction's final history result.
Batch requests can instead continue in the background.

```mermaid
sequenceDiagram
    autonumber
    actor User
    participant Main as Main / Menu
    participant Hist as History
    participant C as Customer producer
    participant Q as Bounded queue
    participant W as Worker
    participant A as Account
    participant L as Logger

    User->>Main: Select 6, enter IDs and amount
    Main->>Hist: history_register()
    Hist-->>Main: Unique ID (PENDING)
    Main->>C: Stage request and signal mailbox
    Main->>Hist: history_wait(transaction ID)
    Note over Main,Hist: Main waits until completion
    C->>Q: enqueue(request)
    W->>Q: dequeue()
    Q-->>W: Transaction
    W->>Hist: Set PROCESSING
    W->>A: Validate; acquire account mutex
    alt Valid and no overflow
        W->>A: Add amount and unlock
        W->>L: finish_and_log(SUCCESS)
    else Invalid request
        W->>L: finish_and_log(REJECTED)
    end
    L->>Hist: Set final status and signal waiters
    par Protected history result
        Hist-->>Main: Final record
        Main-->>User: Status, reason and account balance
    and Protected log output
        Note over L: Append and flush transaction log under mutex
    end
```

### 5.3 Banking operations and validation

| Operation | Protected balance action | Rejection examples |
| --- | --- | --- |
| Deposit | `balance += amount` | Invalid ID, wrong owner, nonpositive amount, overflow |
| Withdrawal | `balance -= amount` after checking funds | Insufficient funds, invalid amount, wrong owner |
| Transfer | Debit source and credit destination while holding both locks | Same account, insufficient funds, destination overflow |

Every submitted request has a recorded outcome. Malformed terminal input
is re-prompted before registration; validly parsed but invalid banking requests
are recorded as rejected with a reason. Rejected operations do not modify
balances. Deposit and withdrawal use the customer's own account. Transfers
may credit another customer's account, but the source must belong to the
requesting customer.

---

## 6. Multithreading and Synchronization

### 6.1 Producer–consumer and bounded circular queue

The queue is a fixed-size array of five transaction slots. The front and rear
indices wrap around using modulo arithmetic.

```mermaid
flowchart LR
    P["Customer producers"] -->|"enqueue at rear"| Q["Queue mutex protects indices and slots"]
    Q -->|"dequeue at front"| W["Worker consumers"]
    Q --- Ring
    subgraph Ring["Circular buffer · capacity = 5"]
        direction LR
        B0["0"] --> B1["1"] --> B2["2"] --> B3["3"] --> B4["4"]
        B4 -.->|"Wrap to 0"| B0
    end
    classDef slot fill:#fef3c7,stroke:#d97706,color:#451a03
    class B0,B1,B2,B3,B4 slot
```

The slot-to-slot arrows illustrate index progression, not fixed insertion or
removal slots. Producers insert at the current rear; workers remove from the current
front. The queue is FIFO, but concurrent worker completion order may differ.

```c
while (count == QUEUE_CAPACITY && !closed) {
    pthread_cond_wait(&not_full, &queue_mutex);
}
```

```c
while (count == 0 && !closed) {
    pthread_cond_wait(&not_empty, &queue_mutex);
}
```

| Buffer event | Synchronization behavior |
| --- | --- |
| Full queue | Producer waits on `not_full` |
| Empty, open queue | Worker waits on `not_empty` |
| Request inserted | Signal `not_empty` |
| Request removed | Signal `not_full` |
| Queue closed | Broadcast both conditions; drain remaining requests |
| Closed and empty | Worker leaves its processing loop |

Both waits recheck their conditions inside `while` loops to handle spurious
wakeups. The queue mutex protects the buffer, its indices and its count.
`pthread_cond_wait()` releases that mutex while sleeping and reacquires it
before returning.

### 6.2 Preventing race conditions

Consider two workers attempting to withdraw from an account containing 1,000.

| Step | Worker A | Worker B | Balance |
| --- | --- | --- | ---: |
| 1 | Acquires account mutex | Waits for mutex | 1,000 |
| 2 | Withdraws 700 | Waits | 300 |
| 3 | Unlocks | Acquires mutex | 300 |
| 4 | Finished successfully | Withdrawal of 500 rejected | 300 |

The balance check and update happen in the same critical section. The order
may be reversed by the scheduler, but both operations cannot spend the same
funds.

### 6.3 Deadlock prevention using ordered locks

Two workers may execute transfers in opposite directions. Both acquire the
account with the smaller ID first, regardless of the transfer direction.

```mermaid
flowchart TB
    subgraph A["Worker A: transfer 101 to 102"]
        direction TB
        A1["Lock account 101"] --> A2["Lock account 102"]
        A2 --> A3["Debit 101 · Credit 102"] --> A4["Unlock 102, then 101"]
    end
    subgraph B["Worker B: transfer 102 to 101"]
        direction TB
        B1["Lock account 101"] --> B2["Lock account 102"]
        B2 --> B3["Debit 102 · Credit 101"] --> B4["Unlock 102, then 101"]
    end
    A1 -.-> C["Same ascending lock order<br/>No circular account-lock dependency"]
    B1 -.-> C
    classDef lock fill:#dbeafe,stroke:#2563eb,color:#172554
    classDef update fill:#dcfce7,stroke:#16a34a,color:#14532d
    class A1,A2,B1,B2 lock
    class A3,B3,C update
```

Both balance updates occur while both mutexes are held. This prevents the
circular-wait pattern between account transfers, including opposite transfers.
The destination overflow and source availability checks precede both updates.

### 6.4 Synchronization map

| Shared resource | Synchronization | Purpose |
| --- | --- | --- |
| Customer registry / mailboxes | Registry mutex and condition variables | Producer lifecycle and request assignment |
| Account registry | Registry mutex | Stable lookup and dynamic creation |
| Each account | Individual mutex | Atomic balance validation and update |
| Circular queue | Mutex + `not_full` + `not_empty` | Safe bounded producer–consumer access |
| History registry | Mutex and history condition | Unique IDs, statuses and completion waits |
| Worker pool | Pool mutex | Worker identity, busy counts and statistics |
| Transaction log | Logging mutex | Serialized output of complete log entries |

New customers start actual `pthread_create()` producer threads. Restored
customers activate their producers upon first submitting a request. The worker
pool uses POSIX threads as well. Runtime resizing drains existing work, closes
the queue, joins the old workers and starts a new pool. Existing customers and
history are retained.

---

## 7. Persistence and Shutdown

### 7.1 Persistent storage design

```mermaid
flowchart TD
    S(["Application start"]) --> A["Acquire data-directory process lock"]
    A --> B{"Saved state exists?"}
    B -->|"Yes"| C[("Read bank_state.txt")]
    B -->|"No"| D["Import supported legacy data<br/>or initialize empty bank"]
    C & D --> E["In-memory registries and live menu"]
    E --> F["Completed transaction"]
    F --> L[("Append transactions.log")]
    F --> E
    E -->|"Option 15 / EOF"| G["Drain requests and join threads"]
    G --> H["Write temporary state, flush, fsync and rename"]
    H --> I[("bank_state.txt")]
    I --> J[("customers.txt<br/>accounts.txt<br/>transaction_history.txt")]
    classDef disk fill:#fef3c7,stroke:#d97706,color:#451a03
    classDef process fill:#dbeafe,stroke:#2563eb,color:#172554
    class C,L,I,J disk
    class A,D,E,F,G,H process
```

| File | Role |
| --- | --- |
| `bank_state.txt` | Authoritative versioned snapshot of customers, accounts and completed history |
| `customers.txt` | Human-readable customer export |
| `accounts.txt` | Account ID, owner ID and balance export |
| `transaction_history.txt` | Tab-separated full transaction history |
| `transactions.log` | Append-only log of successful and rejected outcomes |
| `bank.lock` | Application-managed advisory lock against overlapping instances |

Customer, account and transaction IDs continue above the maximum saved ID
after restart. The original account data is preserved, while the original
batch input is kept under `legacy/` and is not automatically replayed.

### 7.2 Graceful shutdown

```mermaid
flowchart TD
    A(["Save and Exit / orderly EOF"]) --> B["Finish customer mailboxes"]
    B --> C["Join customer producer threads"]
    C --> D["Close queue and broadcast conditions"]
    D --> E["Workers drain remaining queue"]
    E --> F["Join all worker threads"]
    F --> G["Save final balances, customers and history"]
    G --> H["Close log and destroy synchronization resources"]
    H --> I(["Release process lock and exit"])
    classDef done fill:#dcfce7,stroke:#16a34a,color:#14532d
    class A,I done
```

Saving only begins after the threads have finished. Mutexes and condition
variables are destroyed after threads no longer use them. File and logging
errors are reported; failed persistence returns a nonzero exit status.

> Use option **15** for normal shutdown. The snapshot is not a durable
> write-ahead journal and the application cannot guarantee recovery from
> forced termination or power failure. Back up the complete data directory
> before editing or restoring files manually.

---

## 8. Technology Stack

| Technology | Role |
| --- | --- |
| **C11** | Core programming language |
| **POSIX pthreads** | Customer threads, worker threads and joins |
| **POSIX mutexes** | Mutual exclusion in shared resources |
| **POSIX condition variables** | Queue waiting, signaling and coordination |
| **GCC + GNU Make** | Compilation and build automation |
| **Text files** | State storage, exports and transaction logs |
| **Python 3** | Automated terminal integration and stress tests only |
| **ThreadSanitizer** | Dynamic race-detection tests |
| **ASan / UBSan** | Dynamic memory and undefined-behavior checks |
| **Mermaid** | Renderable architecture and workflow documentation |

---

## 9. Project Structure and Member Responsibilities

```text
Concurrent-Bank-Interactive/
├── Members/
│   ├── Member1/
│   │   ├── account.c
│   │   └── account.h
│   ├── Member2/
│   │   ├── customer.c
│   │   ├── customer.h
│   │   ├── queue.c
│   │   └── queue.h
│   ├── Member3/
│   │   ├── history.c
│   │   ├── history.h
│   │   ├── transaction.c
│   │   ├── transaction.h
│   │   ├── worker.c
│   │   └── worker.h
│   └── Member4/
│       ├── main.c
│       ├── menu.c
│       ├── menu.h
│       ├── logger.c
│       ├── logger.h
│       ├── storage.c
│       ├── storage.h
│       └── tests/
│           ├── test_system.py
│           └── test_results.txt
├── accounts.txt
├── customers.txt
├── bank_state.txt
├── transaction_history.txt
├── transactions.log
├── Makefile
├── README.md
├── demo/
│   ├── terminal_session.txt
│   ├── menu_input.txt
│   ├── parallel_input.txt
│   ├── parallel_summary.txt
│   └── example_state/
├── docs/
│   └── MEMBERWISE_CHANGES.md
└── legacy/
```

| Member | Responsibility | Key contribution |
| --- | --- | --- |
| **1 — Account Management** | [Account module](Members/Member1/) | Account creation, lookup, stable records, account mutexes and safe balance views |
| **2 — Customer Threads & Queue** | [Producer and queue modules](Members/Member2/) | Dynamic customer threads, mailboxes, circular buffer and condition-variable synchronization |
| **3 — Transaction Processing** | [Worker, transaction and history modules](Members/Member3/) | Consumer threads, banking operations, lock ordering, transaction lifecycle and IDs |
| **4 — Integration & Testing** | [Main, menu, logger and storage modules](Members/Member4/) | Interactive menu, worker coordination, persistent files, synchronized logging and automated tests |

All C source and header files are organized inside their respective member
folders. The root `Makefile` includes all four member directories, and the
database files remain at the project root for easy execution. The test script
locates the root executable automatically or accepts an explicit path.

---

## 10. Getting Started

### Prerequisites

Ubuntu/Linux or Windows Subsystem for Linux (WSL) with GCC and GNU Make.
Python 3 is required for automated tests, not for the banking application.
Native Windows compilation has not been verified.

```bash
sudo apt update
sudo apt install -y build-essential gcc make python3 unzip
```

### Extract, compile and run

Open a terminal in the directory containing the ZIP:

```bash
unzip Concurrent-Bank-Interactive-Memberwise.zip
cd Concurrent-Bank-Interactive
make
./bank_system
```

Run commands from the project root, where the `Makefile` is located.

### Run options

```bash
# Default: 3 workers and the shipped sample database
./bank_system

# Start with 6 workers
./bank_system --workers 6

# Create a fresh, separate bank with no sample customers
./bank_system --data-dir my_bank --workers 6

# Reopen the same bank
./bank_system --data-dir my_bank

# Show supported command-line arguments
./bank_system --help
```

The shipped database contains three legacy placeholder customers and accounts
101, 102 and 103 with balances of 5,000, 8,000 and 12,000. For a fresh presentation
or demonstration, use an unused `--data-dir` directory to preserve this data.

### Manual build (without Make)

```bash
gcc -std=c11 -Wall -Wextra -Werror -pedantic -g \
  -I Members/Member1 -I Members/Member2 \
  -I Members/Member3 -I Members/Member4 \
  Members/Member1/*.c Members/Member2/*.c \
  Members/Member3/*.c Members/Member4/*.c \
  -pthread -o bank_system

./bank_system
```

---

## 11. Interactive Menu and Demonstration

### 11.1 Main terminal menu

```text
============================================
    CONCURRENT BANK TRANSACTION SYSTEM
============================================
 1. Create Customer
 2. Create Bank Account
 3. View / Search Customers
 4. View All Accounts
 5. Search Account by ID
 6. Deposit Money (Credit)
 7. Withdraw Money (Debit)
 8. Transfer Money
 9. Submit Multiple Transactions in Parallel
10. Search Transaction by ID
11. View Account Transaction History
12. View All Transactions
13. Configure Worker Threads
14. View Active Threads and Queue Status
15. Save and Exit
============================================
Enter your choice:
```

### 11.2 Hands-on demonstration

Start with an unused data directory:

```bash
./bank_system --data-dir presentation_bank
```

| Menu choice | Suggested input | Expected behavior |
| --- | --- | --- |
| 1 | Ali Khan | Customer 1 is created and its producer starts |
| 2 | Owner 1, balance 5000 | Account 101 is created |
| 1 | Sara Ahmed | Customer 2 is created |
| 2 | Owner 2, balance 3000 | Account 102 is created |
| 3 | 0 | List both customers |
| 4 | — | List both accounts |
| 5 | 101 | Search Ali's account |
| 6 | Customer 1, account 101, amount 1000 | Account 101 becomes 6000 |
| 7 | Customer 1, account 101, amount 200 | Account 101 becomes 5800 |
| 8 | Customer 1, source 101, destination 102, amount 300 | Balances become 5500 and 3300 |
| 13 | 6 | Configure six worker threads |
| 9 | Enter the parallel batch below | Both customer producers submit requests |
| 10 | Transaction ID 1 | Display the deposit record |
| 11 | Account 101 | Display incoming and outgoing history |
| 12 | — | List all transaction records |
| 14 | — | Inspect workers, customer threads and queue |
| 15 | — | Complete pending work, save and exit |

IDs in this example assume a fresh empty bank.

### 11.3 Example parallel batch

Select **9** and enter **4** for the number of transactions. Prepare these
requests when prompted, then enter **1** to wait for results.

| Type number | Customer ID | Source / account | Destination | Amount |
| ---: | ---: | ---: | ---: | ---: |
| 1 (Deposit) | 1 | 101 | — | 200 |
| 1 (Deposit) | 2 | 102 | — | 100 |
| 3 (Transfer) | 1 | 101 | 102 | 100 |
| 3 (Transfer) | 2 | 102 | 101 | 50 |

The batch's expected final balances are **5,650** for account 101 and
**3,450** for account 102. All four requests have sufficient funds regardless
of execution order. Individual completion order may differ. Choose **0**
instead of 1 if you want to return to the menu while a batch runs.

### 11.4 Captured parallel execution evidence

The following lines are extracted from the included real 600-request demo.
The program used three customer producers, six workers and a five-slot queue.

```text
[BATCH] Completed 600 successful, 0 rejected.
Customer threads: 3 active / 3 customers | Submitting=0 | Mailbox pending=0
Worker threads: 6 | Busy=0 | Peak concurrent workers=6 | Processed=600
Queue: 0/5 | OPEN | Peak occupancy=5 | Waiting producers=0 | Waiting workers=6
Condition waits: producer=187 | worker=172
History: total=600 | Pending=0 | Processing=0 | Successful=600 | Rejected=0
```

Peak concurrent workers counts workers handling requests, including those
waiting for account or logging locks. Native pthread IDs, wait counts and
worker scheduling vary from run to run.

[Full captured parallel results](demo/parallel_summary.txt) ·
[Complete interactive terminal session](demo/terminal_session.txt)

### 11.5 Replay the included demonstrations

The supplied prerecorded input files exercise the same interactive menu
used for manual operation. Choose a fresh directory for every replay.

```bash
./bank_system --data-dir demo_run_1 < demo/menu_input.txt
./bank_system --data-dir demo_run_2 --workers 6 < demo/parallel_input.txt
```

| Captured demo | Observed result |
| --- | --- |
| Interactive menu demonstration | 8 successful and 1 rejected transaction; balances 5600, 3500, 825 |
| Parallel workload | 600 successful transactions; balances 1150, 1000, 1150 |

The first demo uses different transaction inputs from the hands-on example
above. Its saved state is available in [demo/example_state](demo/example_state/).

### 11.6 Inspect saved data

For the hands-on demonstration:

```bash
cat presentation_bank/customers.txt
cat presentation_bank/accounts.txt
cat presentation_bank/transaction_history.txt
cat presentation_bank/transactions.log
cat presentation_bank/bank_state.txt
./bank_system --data-dir presentation_bank
```

If no custom data directory was used, inspect the files in the project root.

---

## 12. Testing and Results

### Automated test commands

```bash
make test
make test-tsan
make test-sanitize
```

To run the Python integration suite directly after compiling:

```bash
python3 Members/Member4/tests/test_system.py
```

The tests supply actual menu choices and inputs in isolated temporary
directories instead of replaying the original legacy transaction list.

### Recorded verification results

These results summarize the included verification of the member-wise build.
They are not new measurements produced by this README.

| Test area | Recorded result |
| --- | --- |
| All 15 menu options, dynamic creation and validation reasons | ✅ Passed |
| Concurrent transactions, opposite transfers and exact final balances | ✅ Passed |
| 5,017-request stress workload | ✅ Passed |
| Full queue and parallel worker activity | ✅ Peak occupancy 5; peak 6 busy workers |
| Background requests, worker resizing and graceful EOF | ✅ Passed |
| Persistent data and unique IDs after restart | ✅ Passed |
| Legacy import, malformed data, duplicate IDs and file failures | ✅ Passed |
| Conflicting processes, stale saved state and failed atomic saves | ✅ Passed |
| ThreadSanitizer run | ✅ Passed in the verification environment |
| AddressSanitizer / UndefinedBehaviorSanitizer run | ✅ Passed with leak detection disabled |

Detailed recorded output: [Members/Member4/tests/test_results.txt](Members/Member4/tests/test_results.txt).

The project was verified with GCC on Linux. ThreadSanitizer and other
sanitizers are testing aids; passing a suite does not prove correctness under
every possible thread schedule or on every operating system. Sanitizer support
also depends on the installed compiler and runtime.

To remove compiled executables without deleting account data or logs:

```bash
make clean
```

---

## 13. Limitations and Future Scope

### Current technical boundaries

- Single-process, local terminal simulation; no network customers or real bank integration.
- Up to 1,000 customers and 1,000 accounts, 32 workers, 5 queue slots and 10,000 requests per submitted batch.
- Customer names are limited to 63 bytes; balances use signed 64-bit whole units.
- No password-based authentication, real currency settlement or production-grade access control.
- Balance persistence occurs on orderly shutdown; there is no automatic crash or power-loss recovery.
- Native Windows builds have not been tested. Linux/WSL is recommended.

### Possible future improvements

- Database-backed storage and durable transaction journaling.
- Customer authentication and role-based access control.
- Account statements, transaction filtering by date and richer reports.
- Configurable queue capacity and workload benchmarking.
- A graphical interface or network API while retaining the concurrency architecture.

---

<div align="center">

**Concurrent Bank Transaction System**

*An operating systems project demonstrating thread lifecycle, shared memory,
critical sections, bounded buffers, race-condition prevention and deadlock
avoidance in a practical banking workflow.*

</div>


---

<a name="author-license"></a>
## 👤 Author & License

**Muhammad Taha Khuwaja**

[![GitHub](https://img.shields.io/badge/GitHub-181717?style=for-the-badge&logo=github&logoColor=white)](https://github.com/muhammad-taha-5 "Visit my GitHub profile")
[![LinkedIn](https://img.shields.io/badge/LinkedIn-FFFFFF?style=for-the-badge&logo=linkedin&logoColor=0A66C2)](https://www.linkedin.com/in/muhammad-taha-khuwaja-/ "Connect with me on LinkedIn")

Released under the **MIT License**. See the `LICENSE` file for details.
Released under the **MIT License**. See the `LICENSE` file for details.

<div align="center">

*Amaanat: Every Act of Kindness, Verified & Delivered.* 🤍

</div>

