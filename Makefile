CC     := gcc
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -Iinclude
DEBUG  := -std=c11 -Wall -Wextra -Wpedantic -Werror -g -O0 -Iinclude

CORE_SRCS := src/store.c src/protocol.c src/server.c
TARGET    := build/memkv
TEST_BIN  := build/test_memkv

.PHONY: all test check valgrind clean

all: $(TARGET)

build:
	mkdir -p build

$(TARGET): build $(CORE_SRCS) src/main.c include/memkv.h
	$(CC) $(CFLAGS) $(CORE_SRCS) src/main.c -o $(TARGET)

$(TEST_BIN): build $(CORE_SRCS) tests/test_memkv.c include/memkv.h
	$(CC) $(DEBUG) $(CORE_SRCS) tests/test_memkv.c -o $(TEST_BIN)

test: $(TEST_BIN)
	./$(TEST_BIN)

check:
	cppcheck --enable=warning,style,performance,portability --error-exitcode=1 -Iinclude src tests

valgrind: $(TARGET) $(TEST_BIN)
	valgrind --leak-check=full --error-exitcode=1 ./$(TEST_BIN)
	valgrind --leak-check=full --error-exitcode=1 ./$(TARGET) demo > /dev/null

clean:
	rm -rf build
