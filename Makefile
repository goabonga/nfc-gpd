# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

CC      ?= cc
ifeq ($(origin CXX),default)
CXX := $(if $(findstring clang,$(CC)),clang++,g++)
endif
PKG_CONFIG ?= pkg-config
CTUI_CFLAGS = $(shell $(PKG_CONFIG) --cflags "ctui >= 0.2.0")
CTUI_LIBS = $(shell $(PKG_CONFIG) --libs "ctui >= 0.2.0")
JSON_CFLAGS = $(shell $(PKG_CONFIG) --cflags json-c)
JSON_LIBS = $(shell $(PKG_CONFIG) --libs json-c)
CPPFLAGS += -D_POSIX_C_SOURCE=200809L $(CTUI_CFLAGS) $(JSON_CFLAGS)
LDLIBS  += $(CTUI_LIBS) $(JSON_LIBS)
# libpcsclite reaches the readers through pcscd, in nfc-daemon alone. Its
# headers are system headers, which clang-tidy must not judge.
PCSC_CFLAGS = $(patsubst -I%,-isystem%,$(shell $(PKG_CONFIG) --cflags libpcsclite))
PCSC_LIBS = $(shell $(PKG_CONFIG) --libs libpcsclite)
CPPFLAGS += $(PCSC_CFLAGS)
# The C++ runtime of the toml11 bridge, for the programs linked by $(CC).
CXXLIBS ?= -lstdc++
CFLAGS  ?= -O2
# Pass WERROR= to build with warnings only (what a package build does).
WERROR  ?= -Werror
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
PREFIX  ?= /usr/local
PYTHON  ?= python3
SANITIZE ?= address,undefined
SOURCES := $(wildcard src/*.c src/*.cpp include/*.h tests/*.c tests/*.h)
HEADERS := $(wildcard include/*.h)
BUILD   := build

LIB_OBJ := $(BUILD)/cli.o $(BUILD)/config.o $(BUILD)/help.o $(BUILD)/ui.o \
	$(BUILD)/toml_bridge.o
LIB_OBJ += $(BUILD)/tagtext.o $(BUILD)/tagpage.o $(BUILD)/tagview.o $(BUILD)/report.o
# The modules nfc and nfc-daemon share.
CORE_OBJ := $(BUILD)/wire.o $(BUILD)/ndef.o $(BUILD)/tag.o $(BUILD)/snapshot.o \
	$(BUILD)/socket.o $(BUILD)/client.o
LIB_OBJ += $(CORE_OBJ)
# The modules of nfc-daemon alone.
DAEMON_OBJ := $(BUILD)/tagread.o $(BUILD)/session.o $(BUILD)/pcsc.o \
	$(BUILD)/feed.o $(BUILD)/server.o $(BUILD)/daemon.o
# What the unit tests link besides their own sources.
TEST_DEPS := src/config.c $(BUILD)/toml_bridge.o

.PHONY: all help test format format-check lint clean install uninstall

all: $(BUILD)/nfc $(BUILD)/nfc-daemon ## Build nfc and nfc-daemon (default target).

$(BUILD)/nfc: $(BUILD)/main.o $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# The daemon links neither ctui nor the C++ bridge.
$(BUILD)/nfc-daemon: $(BUILD)/daemon_main.o $(DAEMON_OBJ) $(CORE_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(PCSC_LIBS) -lm

$(BUILD)/toml_bridge.o: src/toml_bridge.cpp include/toml_bridge.h | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

$(BUILD)/%.o: src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $@

# Unit tests, built with the address and undefined behaviour sanitizers.
# Non-PIE keeps the executable outside the ASan shadow range on hardened kernels.
# Disable them with `make test SANITIZE=` where the platform rejects them.
test: $(BUILD)/test_cli $(BUILD)/test_config $(BUILD)/test_help $(BUILD)/test_wire $(BUILD)/test_ndef $(BUILD)/test_tag $(BUILD)/test_tagread $(BUILD)/test_snapshot $(BUILD)/test_daemon $(BUILD)/test_client $(BUILD)/test_session $(BUILD)/test_pcsc $(BUILD)/test_feed $(BUILD)/test_nfc_daemon $(BUILD)/test_tagpage $(BUILD)/test_tagview $(BUILD)/test_report $(BUILD)/nfc $(BUILD)/nfc-daemon ## Run the unit, daemon, interface and install tests.
	$(BUILD)/test_cli
	$(BUILD)/test_config
	$(BUILD)/test_help
	$(BUILD)/test_wire
	$(BUILD)/test_ndef
	$(BUILD)/test_tag
	$(BUILD)/test_tagread
	$(BUILD)/test_snapshot
	$(BUILD)/test_daemon
	$(BUILD)/test_client
	$(BUILD)/test_session
	$(BUILD)/test_pcsc
	$(BUILD)/test_feed
	$(BUILD)/test_tagpage
	$(BUILD)/test_tagview
	$(BUILD)/test_report
	$(BUILD)/nfc --dump-config | cmp - examples/config.toml
	$(PYTHON) tests/test_daemon.py $(BUILD)/nfc-daemon
	$(PYTHON) tests/test_daemon.py $(BUILD)/test_nfc_daemon
	$(PYTHON) tests/test_ui.py $(BUILD)/nfc
	sh tests/test-install.sh

# What the command line needs to ask the daemon and print its answer.
CLI_SOURCES := src/cli.c src/report.c src/client.c src/socket.c src/snapshot.c src/tagtext.c src/ndef.c src/tag.c src/wire.c

$(BUILD)/test_cli: tests/test_cli.c $(CLI_SOURCES) $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_cli.c $(CLI_SOURCES) $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_config: tests/test_config.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_config.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_help: tests/test_help.c src/help.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_help.c src/help.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

# What every test below is built with.
TEST_CC = $(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) $(LDFLAGS)
TEST_HEADERS := $(HEADERS) $(wildcard tests/*.h)

$(BUILD)/test_wire: tests/test_wire.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_wire.c src/wire.c

$(BUILD)/test_ndef: tests/test_ndef.c src/ndef.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_ndef.c src/ndef.c

$(BUILD)/test_tag: tests/test_tag.c src/tag.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_tag.c src/tag.c

$(BUILD)/test_tagread: tests/test_tagread.c src/tagread.c src/tag.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_tagread.c src/tagread.c src/tag.c

$(BUILD)/test_snapshot: tests/test_snapshot.c src/snapshot.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_snapshot.c src/snapshot.c src/tag.c src/wire.c

$(BUILD)/test_daemon: tests/test_daemon.c src/daemon.c src/server.c src/socket.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_daemon.c src/daemon.c src/server.c src/socket.c src/wire.c

$(BUILD)/test_client: tests/test_client.c src/client.c src/daemon.c src/server.c src/socket.c src/snapshot.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_client.c src/client.c src/daemon.c src/server.c src/socket.c src/snapshot.c src/tag.c src/wire.c

$(BUILD)/test_session: tests/test_session.c src/session.c src/tagread.c src/snapshot.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_session.c src/session.c src/tagread.c src/snapshot.c src/tag.c src/wire.c

$(BUILD)/test_pcsc: tests/test_pcsc.c tests/fake_pcsc.c src/pcsc.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_pcsc.c tests/fake_pcsc.c src/pcsc.c

$(BUILD)/test_feed: tests/test_feed.c src/feed.c src/session.c src/tagread.c src/snapshot.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_feed.c src/feed.c src/session.c src/tagread.c src/snapshot.c src/tag.c src/wire.c

# nfc-daemon with the sanitizers, for the tests that run it as a process.
DAEMON_SOURCES := $(patsubst $(BUILD)/%.o,src/%.c,$(BUILD)/daemon_main.o $(DAEMON_OBJ) $(CORE_OBJ))

$(BUILD)/test_nfc_daemon: $(DAEMON_SOURCES) $(HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ $(DAEMON_SOURCES) $(PCSC_LIBS) -lm

$(BUILD)/test_tagpage: tests/test_tagpage.c src/tagpage.c src/tagtext.c src/snapshot.c src/ndef.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_tagpage.c src/tagpage.c src/tagtext.c src/snapshot.c src/ndef.c src/tag.c src/wire.c $(LDLIBS)

$(BUILD)/test_tagview: tests/test_tagview.c src/tagview.c src/tagtext.c src/snapshot.c src/ndef.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_tagview.c src/tagview.c src/tagtext.c src/snapshot.c src/ndef.c src/tag.c src/wire.c $(LDLIBS)

$(BUILD)/test_report: tests/test_report.c src/report.c src/client.c src/socket.c src/snapshot.c src/tagtext.c src/ndef.c src/tag.c src/wire.c $(TEST_HEADERS) | $(BUILD)
	$(TEST_CC) -o $@ tests/test_report.c src/report.c src/client.c src/socket.c src/snapshot.c src/tagtext.c src/ndef.c src/tag.c src/wire.c

format: ## Format the sources with clang-format.
	clang-format -i $(SOURCES)

format-check: ## Check the formatting without modifying files.
	clang-format --dry-run -Werror $(SOURCES)

lint: ## Analyse the sources with clang-tidy.
	clang-tidy --quiet $(filter %.c,$(SOURCES)) -- -std=c11 -Iinclude $(CPPFLAGS)
	clang-tidy --quiet $(filter %.cpp,$(SOURCES)) -- -std=c++11 -Iinclude $(CPPFLAGS)

install: all ## Install the programs, the service, the manual pages, the example configuration and the licence under PREFIX, honouring DESTDIR.
	install -Dm755 $(BUILD)/nfc $(DESTDIR)$(PREFIX)/bin/nfc
	install -Dm755 $(BUILD)/nfc-daemon $(DESTDIR)$(PREFIX)/bin/nfc-daemon
	sed -e 's|@BINDIR@|$(PREFIX)/bin|' systemd/nfc-daemon.service.in > $(BUILD)/nfc-daemon.service
	install -Dm644 $(BUILD)/nfc-daemon.service $(DESTDIR)$(PREFIX)/lib/systemd/system/nfc-daemon.service
	install -Dm644 sysusers/nfc-gpd.conf $(DESTDIR)$(PREFIX)/lib/sysusers.d/nfc-gpd.conf
	install -Dm644 polkit/nfc-gpd.rules $(DESTDIR)$(PREFIX)/share/polkit-1/rules.d/nfc-gpd.rules
	install -Dm644 doc/nfc.1 $(DESTDIR)$(PREFIX)/share/man/man1/nfc.1
	install -Dm644 doc/nfc-daemon.8 $(DESTDIR)$(PREFIX)/share/man/man8/nfc-daemon.8
	install -Dm644 examples/config.toml $(DESTDIR)$(PREFIX)/share/doc/nfc-gpd/config.toml
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/nfc-gpd/LICENSE

uninstall: ## Remove the files installed under PREFIX.
	rm -f $(DESTDIR)$(PREFIX)/bin/nfc $(DESTDIR)$(PREFIX)/bin/nfc-daemon
	rm -f $(DESTDIR)$(PREFIX)/lib/systemd/system/nfc-daemon.service
	rm -f $(DESTDIR)$(PREFIX)/lib/sysusers.d/nfc-gpd.conf
	rm -f $(DESTDIR)$(PREFIX)/share/polkit-1/rules.d/nfc-gpd.rules
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/nfc.1
	rm -f $(DESTDIR)$(PREFIX)/share/man/man8/nfc-daemon.8
	rm -f $(DESTDIR)$(PREFIX)/share/doc/nfc-gpd/config.toml
	rm -f $(DESTDIR)$(PREFIX)/share/licenses/nfc-gpd/LICENSE

clean: ## Remove build artifacts.
	rm -rf $(BUILD)

help: ## Show the targets and the build options.
	@printf 'Usage: make [target] [VARIABLE=value ...]\n\nTargets:\n'
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf '\nOptions:\n'
	@printf '  %-16s %s\n' \
		'CC' 'C compiler (default: cc).' \
		'CXX' 'C++ compiler of the toml11 bridge (g++, or clang++ with CC=clang).' \
		'CFLAGS' 'C compiler flags (default: -O2 plus the required C11 flags).' \
		'CXXFLAGS' 'C++ compiler flags (default: -O2 plus the required C++11 flags).' \
		'CPPFLAGS' 'Preprocessor flags; the flags of the libraries are added.' \
		'LDFLAGS' 'Linker flags.' \
		'LDLIBS' 'Libraries of nfc; the ctui and json-c libraries are added.' \
		'WERROR' 'Flag turning warnings into errors (default: -Werror; empty keeps them warnings).' \
		'PKG_CONFIG' 'pkg-config executable (default: pkg-config).' \
		'PREFIX' 'Installation prefix (default: /usr/local).' \
		'DESTDIR' 'Installation staging directory.' \
		'PYTHON' 'Python 3 executable of the daemon and interface tests (default: python3).' \
		'SANITIZE' 'Test sanitizers (default: address,undefined; empty disables them).'
