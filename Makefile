CC ?= cc
PKG_CONFIG ?= pkg-config

CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -pthread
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
	src/file_writer.c \
	src/platform_posix.c

CLI_SRC := src/cli.c src/usb_libusb.c

WIN_CC ?= x86_64-w64-mingw32-gcc
WIN_LIBUSB_DIR ?= ../hd60-refs/libusb-1.0.30
WIN_BUILD_DIR := $(BUILD_DIR)/windows
WIN_OBJ_DIR := $(WIN_BUILD_DIR)/obj
WIN_CFLAGS ?= -O2 -g
WIN_CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
WIN_CPPFLAGS += -I$(WIN_LIBUSB_DIR)/include
WIN_LDLIBS += $(WIN_LIBUSB_DIR)/MinGW64/static/libusb-1.0.a
WIN_CORE_SRC := $(filter-out src/platform_posix.c,$(CORE_SRC)) src/platform_win32.c

CORE_OBJ := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(CORE_SRC))
CLI_OBJ := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(CLI_SRC))
WIN_OBJ := $(patsubst src/%.c,$(WIN_OBJ_DIR)/%.o,$(WIN_CORE_SRC) $(CLI_SRC))
TEST_CORE_OBJ := $(patsubst src/%.c,$(TEST_OBJ_DIR)/%.o,$(CORE_SRC))
TEST_SRC := $(wildcard tests/*.c)
TEST_OBJ := $(patsubst tests/%.c,$(TEST_OBJ_DIR)/%.o,$(TEST_SRC))

.PHONY: all test windows clean

all: hd60

hd60: $(CORE_OBJ) $(CLI_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

windows: hd60.exe

hd60.exe: $(WIN_OBJ)
	$(WIN_CC) $(WIN_CFLAGS) -static -o $@ $^ $(WIN_LDLIBS)

$(OBJ_DIR)/%.o: src/%.c | $(OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(WIN_OBJ_DIR)/%.o: src/%.c | $(WIN_OBJ_DIR)
	$(WIN_CC) $(WIN_CPPFLAGS) $(WIN_CFLAGS) -c -o $@ $<

$(TEST_OBJ_DIR)/%.o: tests/%.c tests/test.h | $(TEST_OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Itests -Isrc -c -o $@ $<

$(TEST_OBJ_DIR)/%.o: src/%.c | $(TEST_OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Itests -Isrc -c -o $@ $<

$(OBJ_DIR) $(WIN_OBJ_DIR) $(TEST_OBJ_DIR):
	mkdir -p $@

$(BUILD_DIR)/hd60-tests: $(TEST_CORE_OBJ) $(TEST_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test: $(BUILD_DIR)/hd60-tests
	./$(BUILD_DIR)/hd60-tests

clean:
	rm -rf $(BUILD_DIR) hd60 hd60.exe
