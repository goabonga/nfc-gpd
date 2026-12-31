#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

# Stage `make install` and check that it ships the programs, the service, its
# account, its polkit rule, the manual pages, the example configuration and
# the licence, then that `make uninstall` removes them.
set -eu
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
make --no-print-directory install DESTDIR="$stage" PREFIX=/usr >/dev/null
test -x "$stage/usr/bin/nfc"
test -x "$stage/usr/bin/nfc-daemon"
unit="$stage/usr/lib/systemd/system/nfc-daemon.service"
grep -q '^ExecStart=/usr/bin/nfc-daemon --socket /run/nfc-gpd/nfc-daemon.sock$' "$unit"
grep -q '^User=nfc-gpd$' "$unit"
grep -q '^CapabilityBoundingSet=$' "$unit"
grep -q '^Wants=pcscd.socket$' "$unit"
if grep -q '@[A-Z]*@' "$unit"; then exit 1; fi
grep -q '^u nfc-gpd ' "$stage/usr/lib/sysusers.d/nfc-gpd.conf"
grep -q '^g nfc-gpd ' "$stage/usr/lib/sysusers.d/nfc-gpd.conf"
rules="$stage/usr/share/polkit-1/rules.d/nfc-gpd.rules"
grep -q 'subject.user == "nfc-gpd"' "$rules"
grep -q 'org.debian.pcsc-lite.access_pcsc' "$rules"
grep -q 'org.debian.pcsc-lite.access_card' "$rules"
page="$stage/usr/share/man/man1/nfc.1"
grep -q '^\.TH NFC 1 ' "$page"
grep -q '^\.SH "NAME"' "$page"
page="$stage/usr/share/man/man8/nfc-daemon.8"
grep -q '^\.TH NFC\\-DAEMON 8 ' "$page"
grep -q '^\.SH "NAME"' "$page"
cmp -s examples/config.toml "$stage/usr/share/doc/nfc-gpd/config.toml"
cmp -s LICENSE "$stage/usr/share/licenses/nfc-gpd/LICENSE"
make --no-print-directory uninstall DESTDIR="$stage" PREFIX=/usr >/dev/null
test -z "$(find "$stage" -type f)"
echo "install test passed"
