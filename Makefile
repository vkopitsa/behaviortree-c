CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror
BUILD   := build

ARM_CC    ?= arm-none-eabi-gcc
ARM_CXX   ?= arm-none-eabi-g++
ARM_SIZE  ?= arm-none-eabi-size
ARM_FLAGS ?= -std=c99 -Os -mcpu=cortex-m0plus -mthumb -ffreestanding \
             -Wall -Wextra -Wpedantic -Werror -fstack-usage

CXX     ?= c++

.PHONY: all test examples cxx bench size clean

all: test examples

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/test_bt: tests/test_bt.c src/bt.c include/bt.h | $(BUILD)
	$(CC) $(CFLAGS) -Iinclude tests/test_bt.c src/bt.c -o $@

$(BUILD)/%: examples/%.c src/bt.c include/bt.h | $(BUILD)
	$(CC) $(CFLAGS) -Iinclude $< src/bt.c -o $@

test: $(BUILD)/test_bt
	./$(BUILD)/test_bt

examples: $(BUILD)/running $(BUILD)/guard_dog $(BUILD)/vacuum

# time per tick on this machine
$(BUILD)/bench: bench/bench.c src/bt.c include/bt.h | $(BUILD)
	$(CC) $(CFLAGS) -Iinclude bench/bench.c src/bt.c -o $@

bench: $(BUILD)/bench
	./$(BUILD)/bench

# the tree macros must also work from C++11 (Arduino)
cxx: | $(BUILD)
	$(CXX) -std=c++11 -Wall -Wextra -Wpedantic -Werror -Iinclude \
	    -c tests/cxx_check.cpp -o $(BUILD)/cxx_check.o

# flash, RAM and stack use of the library on a Cortex-M0+
size: | $(BUILD)
	$(ARM_CC) $(ARM_FLAGS) -Iinclude -c src/bt.c -o $(BUILD)/bt_arm.o
	$(ARM_SIZE) $(BUILD)/bt_arm.o
	cat $(BUILD)/bt_arm.su

clean:
	rm -rf $(BUILD)
