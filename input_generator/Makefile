CC      ?= cc
CSTD    ?= -std=c11
WARN    ?= -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
OPT     ?= -O2
CFLAGS  ?= $(CSTD) $(OPT) $(WARN) -D_POSIX_C_SOURCE=200809L
LDLIBS  ?= -lm

SRC_DIR   := src
TEST_DIR  := tests
BUILD_DIR := build

BIN      := gpgen
TEST_BIN := $(BUILD_DIR)/expr_tests

.PHONY: all test clean asan help

all: $(BIN)

$(BIN): $(BUILD_DIR)/expr.o $(BUILD_DIR)/main.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

$(TEST_BIN): $(BUILD_DIR)/expr.o $(BUILD_DIR)/test_expr.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c -o $@ $<

$(BUILD_DIR)/%.o: $(TEST_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

test: $(TEST_BIN)
	$(TEST_BIN)

asan:
	$(MAKE) clean
	$(MAKE) test OPT="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"

clean:
	rm -rf $(BUILD_DIR) $(BIN)

help:
	@echo "make          build ./gpgen"
	@echo "make test     build and run the parser tests"
	@echo "make asan     run the tests under ASan/UBSan"
	@echo "make clean    remove build artefacts"
