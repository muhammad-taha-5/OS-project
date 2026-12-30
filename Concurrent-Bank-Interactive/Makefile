CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -g
MEMBER4 = Members/Member4
INCLUDES = -I. -I Members/Member1 -I Members/Member2 -I Members/Member3 -I $(MEMBER4)
THREADS = -pthread

SRCS = $(MEMBER4)/main.c $(MEMBER4)/menu.c $(MEMBER4)/storage.c $(MEMBER4)/logger.c \
       Members/Member1/account.c Members/Member2/queue.c Members/Member2/customer.c \
       Members/Member3/transaction.c Members/Member3/history.c Members/Member3/worker.c
HEADERS = $(MEMBER4)/menu.h $(MEMBER4)/storage.h $(MEMBER4)/logger.h Members/Member1/account.h \
          Members/Member2/queue.h Members/Member2/customer.h \
          Members/Member3/transaction.h Members/Member3/history.h Members/Member3/worker.h
TARGET = bank_system
TEST_SCRIPT = $(MEMBER4)/tests/test_system.py

.PHONY: all run test tsan test-tsan sanitize test-sanitize clean

all: $(TARGET)

$(TARGET): $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) $(INCLUDES) $(THREADS) $(SRCS) -o $@

run: $(TARGET)
	./$(TARGET)

test: $(TARGET)
	python3 $(TEST_SCRIPT) ./$(TARGET)

bank_system_tsan: $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) -O1 -fsanitize=thread $(INCLUDES) $(THREADS) $(SRCS) -o $@

tsan: bank_system_tsan

test-tsan: bank_system_tsan
	TSAN_OPTIONS=halt_on_error=1 python3 $(TEST_SCRIPT) ./bank_system_tsan

bank_system_sanitize: $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) -fsanitize=address,undefined $(INCLUDES) $(THREADS) $(SRCS) -o $@

sanitize: bank_system_sanitize

test-sanitize: bank_system_sanitize
	ASAN_OPTIONS=detect_leaks=0 python3 $(TEST_SCRIPT) ./bank_system_sanitize

clean:
	rm -f $(TARGET) bank_system_tsan bank_system_sanitize
