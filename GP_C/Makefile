CC      ?= cc
CSTD    ?= -std=c11
WARN    ?= -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
OPT     ?= -O2
CFLAGS  ?= $(CSTD) $(OPT) $(WARN) -D_POSIX_C_SOURCE=200809L
LDLIBS  ?= -lm

SRC_DIR   := src
TEST_DIR  := tests
BUILD_DIR := build

LIB_SRC := \
	$(SRC_DIR)/gp_rng.c \
	$(SRC_DIR)/gp_function.c \
	$(SRC_DIR)/gp_tree.c \
	$(SRC_DIR)/gp_dataset.c \
	$(SRC_DIR)/gp_simplify.c \
	$(SRC_DIR)/gp_config.c \
	$(SRC_DIR)/gp_engine.c

LIB_OBJ  := $(LIB_SRC:$(SRC_DIR)/%.c=$(BUILD_DIR)/%.o)
MAIN_OBJ := $(BUILD_DIR)/main.o
TEST_OBJ := $(BUILD_DIR)/test_gp.o

BIN      := gp
TEST_BIN := $(BUILD_DIR)/gp_tests

.PHONY: all test run clean asan help

all: $(BIN)

$(BIN): $(LIB_OBJ) $(MAIN_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

$(TEST_BIN): $(LIB_OBJ) $(TEST_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c -o $@ $<

$(BUILD_DIR)/%.o: $(TEST_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

test: $(TEST_BIN)
	$(TEST_BIN)

# Same suite plus the demo run, under the address and UB sanitizers.
asan:
	$(MAKE) clean
	$(MAKE) test OPT="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
	$(MAKE) clean
	$(MAKE) all OPT="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
	./$(BIN) --generations 20 --pop-size 200 --report-every 0 data/quadratic.dat \
		|| test $$? -eq 2

run: $(BIN)
	./$(BIN) --runs 3 data/quadratic.dat || test $$? -eq 2

clean:
	rm -rf $(BUILD_DIR) $(BIN)

help:
	@echo "make          build ./gp"
	@echo "make test     build and run the unit tests"
	@echo "make asan     run the tests and a demo under ASan/UBSan"
	@echo "make run      solve the bundled quadratic dataset"
	@echo "make clean    remove build artefacts"
