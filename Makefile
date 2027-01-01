CC ?= cc
PKG_CONFIG ?= pkg-config

CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags libusb-1.0)
LDLIBS += $(shell $(PKG_CONFIG) --libs libusb-1.0)

BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj
TEST_OBJ_DIR := $(BUILD_DIR)/test-obj

CORE_SRC := \
	src/sha256.c \
	src/protocol.c \
	src/firmware.c \
	src/transport.c \
	src/device.c \
	src/input.c \
	src/init_seq.c \
	src/session.c \
	src/platform_posix.c

CLI_SRC := src/cli.c src/usb_libusb.c

CORE_OBJ := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(CORE_SRC))
CLI_OBJ := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(CLI_SRC))
TEST_CORE_OBJ := $(patsubst src/%.c,$(TEST_OBJ_DIR)/%.o,$(CORE_SRC))
TEST_SRC := $(wildcard tests/*.c)
TEST_OBJ := $(patsubst tests/%.c,$(TEST_OBJ_DIR)/%.o,$(TEST_SRC))

.PHONY: all test clean

all: hd60

hd60: $(CORE_OBJ) $(CLI_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(OBJ_DIR)/%.o: src/%.c | $(OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(TEST_OBJ_DIR)/%.o: tests/%.c tests/test.h | $(TEST_OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Itests -Isrc -c -o $@ $<

$(TEST_OBJ_DIR)/%.o: src/%.c | $(TEST_OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Itests -Isrc -c -o $@ $<

$(OBJ_DIR) $(TEST_OBJ_DIR):
	mkdir -p $@

$(BUILD_DIR)/hd60-tests: $(TEST_CORE_OBJ) $(TEST_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test: $(BUILD_DIR)/hd60-tests
	./$(BUILD_DIR)/hd60-tests

clean:
	rm -rf $(BUILD_DIR) hd60 hd60.exe
