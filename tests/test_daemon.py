#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Run nfc-daemon without a reader: python3 test_daemon.py BINARY.

make test runs it twice: on the program as it is installed, and on the same
sources built with the sanitizers.

The daemon is always given a feed, a file that stands in for the readers
and their tags, so that it never reaches the PC/SC service of the machine.
"""

import os
import signal
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import time
import unittest

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/nfc-daemon"
MAGIC = 0x4E464431
VERSION = 1
SNAPSHOT_REQUEST, SNAPSHOT, FORGET_REQUEST, FORGOTTEN = 1, 2, 3, 4
SECTION_TIME, SECTION_SERVICE, SECTION_DEVICES, SECTION_TAGS = 1, 2, 3, 4
EMPTY, TAG, UNAVAILABLE = 0, 1, 2
READ_NONE, READ_DONE, READ_PARTIAL, READ_FAILED = 0, 1, 2, 3

CLASSIC = "3B8F8001804F0CA000000306030001000000006A"
ULTRALIGHT = "3B8F8001804F0CA0000003060300030000000068"
DESFIRE = "3B8180018080"
HELLO = bytes.fromhex("D101085402656E48656C6C6F")
PAGES = (bytes.fromhex("04A1B29FC3D4E5F644480000E1100600030C") + HELLO
         + b"\xfe" + bytes(33))


def run(*args):
    return subprocess.run([BINARY, *args], capture_output=True, text=True, timeout=10)


def listening(path):
    """Whether a daemon takes connections on path: its socket exists a moment
    before it does."""
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as probe:
        try:
            probe.connect(path)
        except OSError:
            return False
    return True


def exchange(path, frame_type=SNAPSHOT_REQUEST, payload=b""):
    """Send one frame and return the type and the payload of the answer."""
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
        client.settimeout(5)
        client.connect(path)
        client.sendall(struct.pack(">IIII", MAGIC, VERSION, frame_type, len(payload)) + payload)
        data = b""
        while True:
            chunk = client.recv(65536)
            if not chunk:
                break
            data += chunk
    if len(data) < 16:
        return None, data
    magic, version, answer, length = struct.unpack(">IIII", data[:16])
    assert magic == MAGIC and version == VERSION and length == len(data) - 16
    return answer, data[16:]


class Reader:
    """Reads the values of a payload in the order they were written."""

    def __init__(self, data):
        self.data, self.at = data, 0

    def take(self, count):
        assert self.at + count <= len(self.data)
        self.at += count
        return self.data[self.at - count:self.at]

    def u32(self):
        return struct.unpack(">I", self.take(4))[0]

    def u64(self):
        return struct.unpack(">Q", self.take(8))[0]

    def f64(self):
        return struct.unpack(">d", self.take(8))[0]

    def blob(self):
        return self.take(self.u32())

    def text(self):
        return self.blob().decode()

    def done(self):
        return self.at == len(self.data)


def decode(payload):
    """The sections of a snapshot as a dictionary."""
    found, sections = {}, Reader(payload)
    while not sections.done():
        tag, body = sections.u32(), Reader(sections.blob())
        if tag == SECTION_TIME:
            found["time"] = body.f64()
        elif tag == SECTION_SERVICE:
            found["service"] = body.text()
        elif tag == SECTION_DEVICES:
            found["devices"] = [
                {"name": body.text(), "state": body.u32(), "tag": body.u64()}
                for _ in range(body.u32())]
        elif tag == SECTION_TAGS:
            found["tags"] = []
            for _ in range(body.u32()):
                found["tags"].append({
                    "id": body.u64(), "arrived": body.f64(), "left": body.f64(),
                    "reader": body.text(), "atr": body.blob(), "uid": body.blob(),
                    "family": body.u32(), "type": body.text(),
                    "technology": body.text(), "read": body.u32(),
                    "access": body.u32(), "capacity": body.u32(),
                    "memory_cut": body.u32(), "memory": body.blob(),
                    "has_ndef": body.u32(), "ndef": body.blob()})
        assert body.done(), tag
    return found


class Options(unittest.TestCase):
    def test_version(self):
        result = run("--version")
        self.assertEqual(result.returncode, 0)
        self.assertRegex(result.stdout, r"^\d+\.\d+\.\d+\n$")

    def test_help(self):
        for option in ("--help", "-h"):
            result = run(option)
            self.assertEqual(result.returncode, 0)
            self.assertTrue(result.stdout.startswith("Usage: nfc-daemon"))
            for name in ("--socket", "--interval"):
                self.assertIn(name, result.stdout)

    def test_bad_arguments(self):
        for args in (["--unknown"], ["--socket"], ["--interval", "0"],
                     ["--interval", "soon"], ["--interval", "61"],
                     ["--interval"], ["extra"]):
            result = run(*args)
            self.assertEqual(result.returncode, 2, args)
            self.assertIn("Usage: nfc-daemon", result.stderr)
            self.assertEqual(result.stdout, "")

    def test_socket_that_cannot_be_created(self):
        with tempfile.NamedTemporaryFile() as feed:
            result = subprocess.run(
                [BINARY, "--socket", "/nonexistent/dir/daemon.sock"],
                capture_output=True, text=True, timeout=10,
                env={**os.environ, "NFC_GPD_FEED": feed.name})
        self.assertEqual(result.returncode, 1)
        self.assertIn("cannot listen on /nonexistent/dir/daemon.sock", result.stderr)


class Serving(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.folder.name, "daemon.sock")
        self.feed = os.path.join(self.folder.name, "feed")
        self.daemon = None
        self.show("")

    def tearDown(self):
        if self.daemon and self.daemon.poll() is None:
            self.daemon.kill()
            self.daemon.wait()
        if self.daemon:
            self.daemon.stderr.close()
        self.folder.cleanup()

    def show(self, text):
        """Replaces the feed at once, so that no half of it is ever read."""
        with open(self.feed + ".new", "w") as f:
            f.write(text)
        os.replace(self.feed + ".new", self.feed)

    def start(self, *args, env=None):
        extra = env or {}
        env = {**os.environ, "NFC_GPD_FEED": self.feed}
        env.pop("NFC_GPD_SOCKET", None)
        env.update(extra)
        self.daemon = subprocess.Popen(
            [BINARY, "--interval", "0.1", *args],
            stderr=subprocess.PIPE, text=True, env=env)
        deadline = time.monotonic() + 10
        while not listening(self.path):
            self.assertIsNone(self.daemon.poll(), "the daemon stopped")
            self.assertLess(time.monotonic(), deadline, "no socket")
            time.sleep(0.02)

    def stop(self):
        self.daemon.send_signal(signal.SIGTERM)
        self.assertEqual(self.daemon.wait(timeout=10), 0)
        return self.daemon.stderr.read()

    def snapshot(self):
        answer, payload = exchange(self.path)
        self.assertEqual(answer, SNAPSHOT)
        return decode(payload)

    def wait_for(self, ready):
        """The first snapshot for which ready() is true."""
        deadline = time.monotonic() + 10
        while True:
            found = self.snapshot()
            if "tags" in found and ready(found):
                return found
            self.assertLess(time.monotonic(), deadline, f"never ready: {found}")
            time.sleep(0.03)

    def test_no_reader(self):
        self.start("--socket", self.path)
        found = self.wait_for(lambda s: True)
        self.assertLess(abs(found["time"] - time.time()), 60)
        self.assertEqual(found["service"], "")
        self.assertEqual(found["devices"], [])
        self.assertEqual(found["tags"], [])
        self.assertEqual(self.stop(), "")

    def test_a_reader_is_plugged_in_and_unplugged(self):
        self.start("--socket", self.path)
        self.wait_for(lambda s: s["devices"] == [])
        self.show("reader ACS ACR122U 00 00\n")
        found = self.wait_for(lambda s: s["devices"])
        self.assertEqual(found["devices"],
                         [{"name": "ACS ACR122U 00 00", "state": EMPTY, "tag": 0}])
        self.show("")
        self.wait_for(lambda s: not s["devices"])
        errors = self.stop()
        self.assertIn("nfc-daemon: reader found: ACS ACR122U 00 00\n", errors)
        self.assertIn("nfc-daemon: reader gone: ACS ACR122U 00 00\n", errors)

    def test_tags_are_read_dated_and_kept(self):
        self.show("reader Reader A\n")
        self.start("--socket", self.path)
        self.wait_for(lambda s: s["devices"])
        before = time.time()
        self.show(f"reader Reader A\ntag {ULTRALIGHT} 04A1B2C3D4E5F6 type2 {PAGES.hex()}\n")
        found = self.wait_for(lambda s: s["tags"])
        self.assertEqual(found["devices"][0]["state"], TAG)
        self.assertEqual(found["devices"][0]["tag"], 1)
        (tag,) = found["tags"]
        self.assertEqual(tag["id"], 1)
        self.assertEqual(tag["reader"], "Reader A")
        self.assertEqual(tag["atr"].hex().upper(), ULTRALIGHT)
        self.assertEqual(tag["uid"].hex().upper(), "04A1B2C3D4E5F6")
        self.assertEqual(tag["type"], "MIFARE Ultralight or NTAG")
        self.assertEqual(tag["technology"], "ISO 14443 Type A")
        self.assertEqual(tag["read"], READ_DONE)
        self.assertEqual(tag["capacity"], 48)
        self.assertEqual(tag["memory"], PAGES)
        self.assertEqual((tag["has_ndef"], tag["ndef"]), (1, HELLO))
        self.assertLessEqual(before - 1, tag["arrived"])
        self.assertLessEqual(tag["arrived"], time.time() + 1)
        self.assertEqual(tag["left"], 0)
        # It leaves; another kind comes.
        self.show("reader Reader A\n")
        found = self.wait_for(lambda s: s["tags"][0]["left"])
        self.assertGreaterEqual(found["tags"][0]["left"], found["tags"][0]["arrived"])
        self.assertEqual(found["devices"][0], {"name": "Reader A", "state": EMPTY, "tag": 0})
        self.show(f"reader Reader A\ntag {DESFIRE} 08112233 type4 {HELLO.hex()}\n")
        found = self.wait_for(lambda s: len(s["tags"]) == 2)
        tag = found["tags"][1]
        self.assertEqual((tag["id"], tag["type"]), (2, "ISO 14443-4 card"))
        self.assertEqual((tag["read"], tag["has_ndef"], tag["ndef"]), (READ_DONE, 1, HELLO))
        self.assertEqual(found["tags"][0]["ndef"], HELLO)
        # Nothing of a tag is reported.
        errors = self.stop()
        self.assertEqual(errors, "nfc-daemon: reader found: Reader A\n")

    def test_tags_that_cannot_be_read(self):
        self.show(f"reader A\ntag {CLASSIC} DEADBEEF\n"
                  f"reader B\ntag {CLASSIC} 01 busy\n"
                  "reader C\ntag 3B9513810180 02\n")
        self.start("--socket", self.path)
        found = self.wait_for(lambda s: len(s["tags"]) == 3)
        classic, busy, contact = found["tags"]
        self.assertEqual((classic["type"], classic["read"]), ("MIFARE Classic 1K", READ_NONE))
        self.assertEqual(classic["uid"], bytes.fromhex("DEADBEEF"))
        self.assertEqual(classic["memory"], b"")
        self.assertEqual((busy["read"], busy["uid"]), (READ_FAILED, b""))
        self.assertEqual((contact["type"], contact["uid"]), ("Card with contacts", b""))
        self.stop()

    def test_forgetting_keeps_the_tags_on_the_readers(self):
        self.show(f"reader A\ntag {CLASSIC} DEADBEEF\nreader B\ntag {CLASSIC} 01020304\n")
        self.start("--socket", self.path)
        self.wait_for(lambda s: len(s["tags"]) == 2)
        self.show(f"reader A\nreader B\ntag {CLASSIC} 01020304\n")
        self.wait_for(lambda s: s["tags"][0]["left"])
        self.assertEqual(exchange(self.path, FORGET_REQUEST), (FORGOTTEN, b""))
        found = self.snapshot()
        self.assertEqual([tag["id"] for tag in found["tags"]], [2])
        self.assertEqual(found["tags"][0]["uid"], bytes.fromhex("01020304"))
        self.assertEqual(found["devices"][1]["tag"], 2)
        self.stop()

    def test_service_that_cannot_be_reached(self):
        os.remove(self.feed)
        self.start("--socket", self.path)
        found = self.wait_for(lambda s: s["service"])
        self.assertIn("the feed cannot be read", found["service"])
        self.assertEqual((found["devices"], found["tags"]), ([], []))
        self.show("reader A\n")
        self.wait_for(lambda s: not s["service"] and s["devices"])
        errors = self.stop()
        self.assertIn("nfc-daemon: cannot look for readers: the feed cannot be read", errors)
        self.assertIn("nfc-daemon: looking for readers: ready\n", errors)

    def test_socket_is_for_the_group_and_goes_with_the_daemon(self):
        self.start("--socket", self.path)
        mode = os.stat(self.path)
        self.assertTrue(stat.S_ISSOCK(mode.st_mode))
        self.assertEqual(stat.S_IMODE(mode.st_mode), 0o660)
        self.stop()
        self.assertFalse(os.path.exists(self.path))
        # The daemon wrote nothing beside its socket.
        self.assertEqual(os.listdir(self.folder.name), ["feed"])

    def test_socket_of_the_environment(self):
        self.start(env={"NFC_GPD_SOCKET": self.path})
        self.assertIn("time", self.snapshot())
        self.stop()

    def test_unknown_request_gets_no_answer(self):
        self.start("--socket", self.path)
        answer, payload = exchange(self.path, frame_type=99)
        self.assertIsNone(answer)
        self.assertEqual(payload, b"")
        # ...and the next client is served.
        self.assertIn("time", self.snapshot())
        self.stop()


if __name__ == "__main__":
    unittest.main()
