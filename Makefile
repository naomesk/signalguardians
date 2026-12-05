# ==========================================================================
# PriorityLink - Makefile
# Builds:
#   - build/prioritylink : the full FreeRTOS application (POSIX port)
#   - build/test_security: PC unit test for the security module (no RTOS)
# ==========================================================================

FREERTOS  := freertos-kernel
PORT      := $(FREERTOS)/portable/ThirdParty/GCC/Posix

CC        := gcc
CFLAGS    := -std=c99 -Wall -Wextra -pedantic -O2 -g -pthread \
             -D_POSIX_C_SOURCE=200809L \
             -Iinclude -Isrc -I$(FREERTOS)/include -I$(PORT) -I$(PORT)/utils
LDFLAGS   := -pthread

KERNEL_SRC := \
    $(FREERTOS)/tasks.c \
    $(FREERTOS)/queue.c \
    $(FREERTOS)/list.c \
    $(PORT)/port.c \
    $(PORT)/utils/wait_for_event.c \
    $(FREERTOS)/portable/MemMang/heap_4.c

APP_SRC := \
    src/main.c \
    src/queues.c \
    src/security.c \
    src/senders.c \
    src/receiver.c \
    src/retry.c \
    src/logger.c \
    src/msg.c \
    src/hooks.c

BUILD := build
APP     := $(BUILD)/prioritylink
SECTEST := $(BUILD)/test_security

.PHONY: all test check demo clean

all: $(APP) $(SECTEST)

$(APP): $(APP_SRC) $(KERNEL_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $(APP_SRC) $(KERNEL_SRC) $(LDFLAGS)

# PC unit test: security + msg only, no FreeRTOS objects.
$(SECTEST): test/test_security.c src/security.c src/msg.c | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test/test_security.c src/security.c src/msg.c

$(BUILD):
	mkdir -p $(BUILD)

test: $(SECTEST)
	./$(SECTEST)

# Full proof: unit tests + the three integration scenarios.
# Each scenario exits non-zero unless every acceptance check passed.
check: $(APP) $(SECTEST)
	./$(SECTEST)
	@echo
	@echo "=== Integration: default scenario (20% injected failures) ==="
	./$(APP) --log $(BUILD)/run_default.log
	@echo
	@echo "=== Integration: no failures (pure priority ordering) ==="
	./$(APP) --fail-percent 0 --log $(BUILD)/run_clean.log
	@echo
	@echo "=== Integration: every delivery fails (full retry/backoff path) ==="
	@echo "(16 messages = retry table capacity: every failure retried 3 times)"
	./$(APP) --fail-percent 100 --flood 12 --system 3 --log $(BUILD)/run_allfail.log

demo: $(APP)
	./$(APP) --json --log $(BUILD)/run.jsonl
	@echo "JSON log written to $(BUILD)/run.jsonl"

clean:
	rm -rf $(BUILD)
