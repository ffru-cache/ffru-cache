# ffru-cache: build the static library, the tests and the example.
#
#   make            build build/libffru.a
#   make test       build and run the test suite
#   make test SANITIZE=1   same, under AddressSanitizer and UBSan
#   make example    build build/memo_fibonacci
#   make clean

CC      ?= cc
AR      ?= ar
CSTD    := -std=c11
WARN    := -Wall -Wextra -Wpedantic -Wshadow
OPT     ?= -O2
CFLAGS  += $(CSTD) $(WARN) $(OPT) -g -Iinclude
BUILD   := build

ifeq ($(SANITIZE),1)
CFLAGS  += -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
BUILD   := build/sanitize
endif

LIB_SRC := $(wildcard src/*.c)
LIB_OBJ := $(patsubst src/%.c,$(BUILD)/obj/%.o,$(LIB_SRC))
LIB     := $(BUILD)/libffru.a
TESTS   := test_hash test_api test_invariants test_golden
TEST_BIN := $(addprefix $(BUILD)/,$(TESTS))

.PHONY: all test example clean
all: $(LIB)

$(BUILD)/obj/%.o: src/%.c $(wildcard src/*.h) $(wildcard include/ffru/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(LIB): $(LIB_OBJ)
	$(AR) rcs $@ $^

$(BUILD)/test_%: tests/test_%.c $(LIB) $(wildcard tests/support/*.h)
	$(CC) $(CFLAGS) -Itests $< $(LIB) $(LDFLAGS) -o $@

test: $(TEST_BIN)
	@for t in $(TEST_BIN); do ./$$t || exit 1; done

example: $(BUILD)/memo_fibonacci
$(BUILD)/memo_fibonacci: examples/memo_fibonacci.c $(LIB)
	$(CC) $(CFLAGS) $< $(LIB) $(LDFLAGS) -o $@

clean:
	rm -rf build
