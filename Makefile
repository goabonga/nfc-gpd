# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

CC      ?= cc
CPPFLAGS += -D_POSIX_C_SOURCE=200809L
CFLAGS  ?= -O2
# Pass WERROR= to build with warnings only (what a package build does).
WERROR  ?= -Werror
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
SANITIZE ?= address,undefined
HEADERS := $(wildcard include/*.h)
BUILD   := build

LIB_OBJ := $(BUILD)/cli.o

.PHONY: all help test clean

all: $(BUILD)/nfc ## Build nfc (default target).

$(BUILD)/nfc: $(BUILD)/main.o $(LIB_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/%.o: src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $@

# Unit tests, built with the address and undefined behaviour sanitizers.
# Non-PIE keeps the executable outside the ASan shadow range on hardened kernels.
# Disable them with `make test SANITIZE=` where the platform rejects them.
test: $(BUILD)/test_cli ## Run the unit tests.
	$(BUILD)/test_cli

$(BUILD)/test_cli: tests/test_cli.c src/cli.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_cli.c src/cli.c $(LDLIBS)

clean: ## Remove build artifacts.
	rm -rf $(BUILD)

help: ## Show the targets and the build options.
	@printf 'Usage: make [target] [VARIABLE=value ...]\n\nTargets:\n'
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf '\nOptions:\n'
	@printf '  %-16s %s\n' \
		'CC' 'C compiler (default: cc).' \
		'CFLAGS' 'C compiler flags (default: -O2 plus the required C11 flags).' \
		'CPPFLAGS' 'Preprocessor flags.' \
		'LDFLAGS' 'Linker flags.' \
		'LDLIBS' 'Libraries.' \
		'WERROR' 'Flag turning warnings into errors (default: -Werror; empty keeps them warnings).' \
		'SANITIZE' 'Test sanitizers (default: address,undefined; empty disables them).'
