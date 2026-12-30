# Member 4 demonstration

Prepare the project using the Makefile and instructions in README.md.
Use copies of the input files so the original balances remain available.

    cat accounts.txt
    cat transactions.txt
    make
    ./bank_system
    cat transactions.log
    cat accounts.txt
    make test
    make test-tsan

Explain the sequence in main.c, including initialization, worker creation,
customer creation, producer joins, queue closure, worker joins and saving.
Show logger.c and its dedicated mutex, then compare the console and log.
The four-request demo has three successes and one rejection. ThreadSanitizer
found no race during the tested runs, but does not prove all schedules safe.

For repeated demonstrations, restore the original input copies before running.
