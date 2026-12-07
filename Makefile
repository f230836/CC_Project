# Makefile for trqc, the TORQUE compiler (CS 4031 project).
# Toolchain: GCC (MSYS2 UCRT64) + GNU Make on Windows. See docs/PROJECT_GUIDE.md §1.
#
#   make          build trqc.exe and tools/grammar_lab/grammar_lab.exe
#   make test     build, then run the whole test suite (tests/run_tests.sh)
#   make clean    delete build output

CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -Wpedantic -Werror -g
LDLIBS  := -lm

SRC_DIR   := src
BUILD_DIR := build
TARGET    := trqc.exe
GRAMMAR_LAB := tools/grammar_lab/grammar_lab.exe

SOURCES := $(wildcard $(SRC_DIR)/*.c)
OBJECTS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(SOURCES))

.PHONY: all test clean

all: $(TARGET) $(GRAMMAR_LAB)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

# -MMD -MP write a .d file per object so header changes trigger rebuilds.
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# grammar_lab (Phase 3): the parsing-theory tool, a separate program that
# shares only the checked allocators of src/util.c.
$(GRAMMAR_LAB): tools/grammar_lab/grammar_lab.c $(SRC_DIR)/util.c $(SRC_DIR)/util.h
	$(CC) $(CFLAGS) -o $@ tools/grammar_lab/grammar_lab.c $(SRC_DIR)/util.c

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

test: $(TARGET) $(GRAMMAR_LAB)
	bash tests/run_tests.sh

clean:
	rm -rf $(BUILD_DIR) $(TARGET) $(GRAMMAR_LAB)

-include $(OBJECTS:.o=.d)
