#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Drive the nfc-gpd interface in a pseudo-terminal: python3 test_ui.py BINARY.

The interface is given the socket of a daemon the test starts on a feed, a
file that stands in for the readers and their tags: neither the daemon nor
the PC/SC service of the machine is ever reached.
"""

import fcntl
import os
import pty
import re
import select
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
import unittest

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/nfc"
# nfc-daemon built with the sanitizers.
DAEMON = os.path.join(os.path.dirname(BINARY), "test_nfc_daemon")

CLASSIC = "3B8F8001804F0CA000000306030001000000006A"
ULTRALIGHT = "3B8F8001804F0CA0000003060300030000000068"
DESFIRE = "3B8180018080"
HELLO = "D101085402656E48656C6C6F"
# The pages of a Type 2 tag holding the text "Hello".
PAGES = "04A1B29FC3D4E5F644480000E1100600030C" + HELLO + "FE" + "00" * 33
READER = "reader ACS ACR122U 00 00\n"
TAG = READER + f"tag {ULTRALIGHT} 04A1B2C3D4E5F6 type2 {PAGES}\n"


class UiTests(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.TemporaryDirectory()
        self.addCleanup(self.home.cleanup)

    def show(self, text):
        """Replaces the feed at once, so that no half of it is ever read."""
        feed = os.path.join(self.home.name, "feed")
        with open(feed + ".new", "w") as f:
            f.write(text)
        os.replace(feed + ".new", feed)

    def daemon(self, text=""):
        """Starts nfc-daemon on a feed holding text."""
        self.show(text)
        path = os.path.join(self.home.name, "nfc-daemon.sock")
        env = dict(os.environ, NFC_GPD_FEED=os.path.join(self.home.name, "feed"))
        process = subprocess.Popen([DAEMON, "--socket", path, "--interval", "0.1"],
                                   env=env, stderr=subprocess.DEVNULL)
        self.addCleanup(process.wait)
        self.addCleanup(process.terminate)
        end = time.monotonic() + 10
        while not self.listening(path):
            self.assertIsNone(process.poll(), "the daemon stopped")
            self.assertLess(time.monotonic(), end, "no socket")
            time.sleep(0.02)
        return process

    def listening(self, path):
        """Whether a daemon takes connections on path: its socket exists a
        moment before it does."""
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as probe:
            try:
                probe.connect(path)
            except OSError:
                return False
        return True

    def configure(self, text):
        folder = os.path.join(self.home.name, "nfc-gpd")
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "config.toml"), "w") as f:
            f.write(text)

    def spawn(self, rows=24, columns=80, locale="C.UTF-8", args=(), env=None):
        extra = env or {}
        pid, master = pty.fork()
        if pid == 0:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))
            # Never the socket of a daemon of the machine.
            env = dict(os.environ, TERM="xterm-256color", LC_ALL=locale, TZ="UTC",
                       XDG_CONFIG_HOME=self.home.name,
                       NFC_GPD_SOCKET=os.path.join(self.home.name, "nfc-daemon.sock"))
            env.pop("NO_COLOR", None)
            env.pop("CTUI_ASCII", None)
            env.update(extra)
            os.execve(BINARY, [BINARY, *args], env)
        self.addCleanup(self.reap, pid, master)
        return pid, master

    def reap(self, pid, master):
        try:
            os.kill(pid, 9)
            os.waitpid(pid, 0)
        except (ChildProcessError, ProcessLookupError):
            pass
        os.close(master)

    def read_until(self, master, needle, timeout=10):
        data, end = b"", time.monotonic() + timeout
        while needle not in data:
            left = end - time.monotonic()
            if left <= 0:
                self.fail(f"{needle!r} not shown; got {data[-400:]!r}")
            ready, _, _ = select.select([master], [], [], left)
            if not ready:
                continue
            try:
                chunk = os.read(master, 4096)
            except OSError:
                break
            if not chunk:
                break
            data += chunk
        self.assertIn(needle, data)
        return data

    def drain(self, master, quiet=0.15):
        """Reads what the interface wrote until it stays quiet."""
        data = b""
        while select.select([master], [], [], quiet)[0]:
            try:
                data += os.read(master, 65536)
            except OSError:
                break
        return data

    def shown(self, master, needle, columns=140, timeout=30, rows=24):
        """Waits for needle on a screen drawn again in full, and returns that
        screen: a terminal is sent the changed cells only, which seldom hold
        a whole text."""
        self.widths = getattr(self, "widths", {})
        end = time.monotonic() + timeout
        data = b""
        while time.monotonic() < end:
            self.drain(master)
            width = self.widths[master] = self.widths.get(master, columns) + 1
            fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, width, 0, 0))
            data = self.drain(master, 0.3)
            if needle in data:
                return data
        self.fail(f"{needle!r} not shown; got {data[-400:]!r}")

    def press(self, master, keys):
        """Types keys and waits until the interface has read them: a
        terminal resized while a key is being read can lose that key."""
        os.write(master, keys)
        end = time.monotonic() + 10
        while time.monotonic() < end:
            slave = os.open(os.ptsname(master), os.O_RDONLY | os.O_NOCTTY)
            try:
                unread = struct.unpack("i", fcntl.ioctl(slave, termios.FIONREAD, b"\0" * 4))[0]
            finally:
                os.close(slave)
            if not unread:
                return
            time.sleep(0.01)
        self.fail(f"{keys!r} not read")

    def quit(self, pid, master):
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def wait_exit(self, pid, master, timeout=10):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                try:
                    os.read(master, 4096)
                except OSError:
                    pass
            done, status = os.waitpid(pid, os.WNOHANG)
            if done:
                return os.waitstatus_to_exitcode(status)
        self.fail("the interface did not exit")

    def test_starts_and_quits_on_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"nfc-gpd")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_quits_on_ctrl_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"nfc-gpd")
        os.write(master, b"\x11")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_footer_starts_with_the_name_and_ends_with_the_version(self):
        version = subprocess.run([BINARY, "--version"], capture_output=True, check=True).stdout.strip()
        pid, master = self.spawn()
        data = self.read_until(master, version)
        self.assertLess(data.rindex(b"nfc-gpd"), data.rindex(version))
        self.assertNotIn(b"nfc-gpd", data[data.rindex(version):])
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_header_starts_with_the_brand_icon(self):
        pid, master = self.spawn()
        data = self.read_until(master, b"nfc-gpd")
        self.assertIn(" \U000f0396 ".encode(), data)
        self.assertNotIn(b"[n]", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_brand_is_an_ascii_tag_outside_utf8(self):
        pid, master = self.spawn(locale="C")
        data = self.read_until(master, b"nfc-gpd")
        self.assertIn(b" [n] ", data)
        self.assertNotIn("\U000f0396".encode(), data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_ascii_draws_the_ascii_tag_in_a_utf8_locale(self):
        pid, master = self.spawn(args=["--ascii"])
        data = self.read_until(master, b"nfc-gpd")
        self.assertIn(b" [n] ", data)
        self.assertNotIn("\U000f0396".encode(), data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def colours(self, **spawn):
        pid, master = self.spawn(**spawn)
        data = self.read_until(master, b"nfc-gpd")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        return re.findall(rb"\x1b\[(?:[0-9;]*;)?[34](?:8;5;[0-9]+|[0-7])(?:;[0-9;]*)?m", data)

    def test_no_color_and_the_variable_draw_without_colours(self):
        self.assertTrue(self.colours())
        self.assertFalse(self.colours(args=["--no-color"]))
        self.assertFalse(self.colours(env={"NO_COLOR": "1"}))

    def test_requires_a_terminal(self):
        result = subprocess.run([BINARY], stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"an interactive terminal is required", result.stderr)

    def open_help(self, key=b"\x1bOP"):
        pid, master = self.spawn()
        self.read_until(master, b"nfc-gpd")
        os.write(master, key)
        self.read_until(master, b"shortcuts")
        return pid, master

    def still_running(self, pid, master, delay=0.3):
        end = time.monotonic() + delay
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                os.read(master, 4096)
            if os.waitpid(pid, os.WNOHANG)[0]:
                return False
        return True

    def close_and_quit(self, pid, master, closing):
        os.write(master, closing)
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_f1_opens_the_shortcuts_and_esc_closes_them(self):
        pid, master = self.open_help()
        self.close_and_quit(pid, master, b"\x1b")

    def test_question_mark_opens_the_shortcuts_and_f1_closes_them(self):
        pid, master = self.open_help(b"?")
        self.close_and_quit(pid, master, b"\x1bOP")

    def test_q_in_the_shortcuts_closes_them_only(self):
        pid, master = self.open_help()
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_close_button_closes_the_shortcuts(self):
        helper = os.path.join(os.path.dirname(BINARY), "test_help")
        result = subprocess.run([helper, "--close", "24", "80"], capture_output=True, check=True)
        y, x = (int(n) + 1 for n in result.stdout.split())
        pid, master = self.open_help()
        click = f"\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m".encode()
        self.close_and_quit(pid, master, click)

    def test_the_configuration_binds_the_shortcuts(self):
        self.configure('[keybindings]\nquit = "x"\nhelp = "h"\n')
        pid, master = self.spawn()
        self.read_until(master, b"nfc-gpd")
        os.write(master, b"h")
        self.read_until(master, b"shortcuts")
        os.write(master, b"h")
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"x")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_an_invalid_configuration_stops_before_the_interface(self):
        self.configure("[colours]\n")
        pid, master = self.spawn()
        self.read_until(master, b"colours: unknown configuration table")
        self.assertEqual(self.wait_exit(pid, master), 1)

    def test_says_that_the_daemon_does_not_answer(self):
        # Wide enough for the path of the socket, wherever the tests run.
        pid, master = self.spawn(columns=250)
        path = os.path.join(self.home.name, "nfc-daemon.sock").encode()
        data = self.read_until(master, b"Is it running?")
        self.assertIn(b"nfc-daemon does not answer on " + path, data)
        self.assertIn(b"systemctl start nfc-daemon.service", data)
        # It is found when it starts.
        self.daemon(READER)
        self.shown(master, b"ACS ACR122U 00 00")
        self.quit(pid, master)

    @unittest.skipIf(os.geteuid() == 0, "root opens every socket")
    def test_says_who_the_socket_is_for(self):
        self.daemon()
        os.chmod(os.path.join(self.home.name, "nfc-daemon.sock"), 0)
        pid, master = self.spawn(columns=250)
        data = self.read_until(master, b"members of the group nfc-gpd")
        self.assertIn(b"Permission denied", data)
        self.quit(pid, master)

    def test_says_that_there_is_no_reader(self):
        self.daemon()
        pid, master = self.spawn(columns=140)
        data = self.read_until(master, b"no tag")
        self.assertIn(b"No reader. Plug one in", data)
        self.assertIn(b"no reader", data)
        self.assertIn(b"No tag yet.", data)
        self.quit(pid, master)

    def test_says_why_the_readers_cannot_be_looked_for(self):
        self.daemon("service pcscd is not there\n")
        pid, master = self.spawn(columns=140)
        data = self.read_until(master, b"pcscd.socket")
        self.assertIn(b"nfc-daemon cannot look for readers: pcscd is not there", data)
        self.quit(pid, master)

    def test_follows_the_readers_and_the_tags(self):
        self.daemon()
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"No reader.")
        # A reader is plugged in.
        self.show(READER)
        data = self.shown(master, b"ACS ACR122U 00 00")
        self.assertIn(b"empty", data)
        self.assertIn(b"1 reader", data)
        self.assertIn(b"Put one on a reader", data)
        # A tag is put on it.
        self.show(TAG)
        data = self.shown(master, b"04:A1:B2:C3:D4:E5:F6")
        self.assertIn(b"tag present", data)
        self.assertIn(b"MIFARE Ultralight or NTAG", data)
        self.assertIn(b"Hello", data)
        self.assertIn(b"1 tag", data)
        self.assertRegex(data, rb"\d\d:\d\d:\d\d")
        self.assertNotIn(b"left", data)
        # It is taken off: it stays among the tags.
        self.show(READER)
        data = self.shown(master, b"left")
        self.assertIn(b"04:A1:B2:C3:D4:E5:F6", data)
        self.assertIn(b"empty", data)
        # Another comes, on a second reader.
        self.show(READER + f"reader Other 01\ntag {CLASSIC} DEADBEEF\n")
        data = self.shown(master, b"DE:AD:BE:EF")
        self.assertIn(b"MIFARE Classic 1K", data)
        self.assertIn(b"2 readers", data)
        self.assertIn(b"2 tags", data)
        self.assertLess(data.index(b"DE:AD:BE:EF"), data.rindex(b"04:A1:B2:C3:D4:E5:F6"))
        # The reader is unplugged.
        self.show("")
        data = self.shown(master, b"No reader.")
        self.assertIn(b"DE:AD:BE:EF", data)
        self.assertIn(b"2 tags", data)
        self.quit(pid, master)

    def test_keeps_what_a_daemon_that_stopped_last_said(self):
        process = self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        process.terminate()
        process.wait()
        data = self.shown(master, b"nfc-daemon: ")
        self.assertIn(b"04:A1:B2:C3:D4:E5:F6", data)
        self.assertNotIn(b"does not answer", data)
        self.quit(pid, master)

    def test_enter_shows_all_of_the_selected_tag_and_goes_back(self):
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.press(master, b"\r")
        data = self.shown(master, b"Answer to reset")
        self.assertIn(b"3B 8F 80 01 80 4F 0C A0 00 00 03 06 03 00 03 00 00 00 00 68", data)
        self.assertIn(b"ISO 14443 Type A", data)
        self.assertIn(b"still on the reader", data)
        self.assertIn(b"48 bytes for an NDEF message", data)
        self.assertIn(b"1. Text (en)", data)
        self.assertIn(b"Hello", data)
        self.assertIn(b"tag 1", data)
        self.assertNotIn(b"Seen", data)
        # The tag is taken off while it is shown.
        self.show(READER)
        data = self.shown(master, b"Left at            ")
        self.assertNotIn(b"still on the reader", data)
        self.press(master, b"\r")
        data = self.shown(master, b"Seen")
        self.assertNotIn(b"Answer to reset", data)
        self.quit(pid, master)

    def test_esc_leaves_the_tag_and_enter_needs_one(self):
        self.daemon(READER)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"Put one on a reader")
        self.press(master, b"\r")
        self.show(READER + f"tag {CLASSIC} DEADBEEF\n")
        data = self.shown(master, b"DE:AD:BE:EF")
        self.assertIn(b"Seen", data)
        self.press(master, b"\r")
        data = self.shown(master, b"nothing is read from this kind of tag")
        self.assertNotIn(b"NDEF message", data)
        self.press(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        self.shown(master, b"Seen")
        self.quit(pid, master)

    def test_the_selected_tag_is_the_one_shown(self):
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.show(READER + f"tag {CLASSIC} DEADBEEF\n")
        self.shown(master, b"DE:AD:BE:EF")
        # The latest tag is selected; the one before it is one row down.
        self.press(master, b"\x1bOB\r")
        data = self.shown(master, b"Answer to reset")
        self.assertIn(b"04:A1:B2:C3:D4:E5:F6", data)
        self.assertNotIn(b"DE:AD:BE:EF", data)
        self.quit(pid, master)

    def test_the_configuration_binds_the_tag(self):
        self.configure('[keybindings]\ndetail = "d"\n')
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.press(master, b"\r")
        self.assertNotIn(b"Answer to reset", self.drain(master, 0.4))
        self.press(master, b"d")
        self.shown(master, b"Answer to reset")
        self.quit(pid, master)

    def test_m_shows_the_memory_of_the_selected_tag(self):
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.press(master, b"m")
        data = self.shown(master, b"Memory of MIFARE Ultralight or NTAG 04:A1:B2:C3:D4:E5:F6: 64 bytes")
        self.assertIn(b"at byte 0", data)
        self.assertIn(b"a1 b2 9f c3 d4 e5 f6  44 48", data)
        self.assertIn(b"03 0c d1 01 08 54 02 65  6e 48 65 6c 6c 6f fe", data)
        self.assertIn(b"enHello", data)
        self.assertIn(b"tag 1: memory", data)
        self.assertNotIn(b"Seen", data)
        # A row down and two bytes to the right.
        self.press(master, b"\x1bOB\x1bOC\x1bOC")
        self.shown(master, b"at byte 18")
        # m goes to the rest of the tag and back, at the same byte.
        self.press(master, b"m")
        data = self.shown(master, b"Answer to reset")
        self.assertNotIn(b"Memory of", data)
        self.press(master, b"m")
        self.shown(master, b"at byte 18")
        # Enter goes back to the tags.
        self.press(master, b"\r")
        self.shown(master, b"Seen")
        self.quit(pid, master)

    def test_m_says_when_nothing_was_read_from_the_memory(self):
        self.daemon(READER + f"tag {CLASSIC} DEADBEEF\n")
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"DE:AD:BE:EF")
        self.press(master, b"m")
        self.shown(master, b"Nothing was read from the memory of MIFARE Classic 1K DE:AD:BE:EF")
        self.press(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        self.shown(master, b"Seen")
        self.quit(pid, master)

    def test_the_configuration_binds_the_memory(self):
        self.configure('[keybindings]\nmemory = "x"\n')
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.press(master, b"m")
        self.assertNotIn(b"Memory of", self.drain(master, 0.4))
        self.press(master, b"x")
        self.shown(master, b"Memory of")
        self.quit(pid, master)

    def test_delete_forgets_the_tags_that_left(self):
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.show(READER + f"tag {CLASSIC} DEADBEEF\n")
        self.shown(master, b"2 tags")
        self.press(master, b"\x1b[3~")
        # The tag on the reader stays.
        data = self.shown(master, b"1 tag")
        self.assertIn(b"DE:AD:BE:EF", data)
        self.assertNotIn(b"04:A1:B2:C3:D4:E5:F6", data)
        self.assertNotIn(b"left", data)
        self.show(READER)
        self.shown(master, b"left")
        self.press(master, b"\x1b[3~")
        self.shown(master, b"No tag yet.")
        self.quit(pid, master)

    def test_forgetting_the_tag_shown_goes_back_to_the_tags(self):
        self.configure('[keybindings]\nforget = "f"\n')
        self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.show(READER)
        self.shown(master, b"left")
        self.press(master, b"\r")
        self.shown(master, b"Answer to reset")
        self.press(master, b"\x1b[3~")
        self.assertNotIn(b"No tag yet.", self.drain(master, 0.4))
        self.press(master, b"f")
        data = self.shown(master, b"No tag yet.")
        self.assertNotIn(b"Answer to reset", data)
        self.quit(pid, master)

    def test_forgetting_without_a_daemon_says_that_it_does_not_answer(self):
        process = self.daemon(TAG)
        pid, master = self.spawn(columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        process.terminate()
        process.wait()
        self.press(master, b"\x1b[3~")
        data = self.shown(master, b"nfc-daemon: ")
        self.assertIn(b"04:A1:B2:C3:D4:E5:F6", data)
        self.quit(pid, master)

    def once(self, *args, **env):
        env = dict(os.environ, TZ="UTC", **env)
        return subprocess.run([BINARY, *args, "--once"], env=env, stdin=subprocess.DEVNULL,
                              capture_output=True, timeout=30)

    def test_once_prints_the_readers_and_the_tags_without_a_terminal(self):
        self.daemon(TAG)
        path = os.path.join(self.home.name, "nfc-daemon.sock")
        result = self.once("--socket", path)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stderr, b"")
        lines = result.stdout.decode().splitlines()
        self.assertEqual(lines[:3], ["Readers: 1", "  ACS ACR122U 00 00: tag present", "Tags: 1"])
        self.assertRegex(lines[3], r"^  \d\d:\d\d:\d\d  present  MIFARE Ultralight or NTAG  "
                                   r"04:A1:B2:C3:D4:E5:F6  on ACS ACR122U 00 00  NDEF: Hello$")
        self.assertEqual(len(lines), 4)
        # The variable names the socket as well.
        self.assertEqual(self.once(NFC_GPD_SOCKET=path).stdout, result.stdout)

    def test_once_fails_without_a_daemon(self):
        path = os.path.join(self.home.name, "nfc-daemon.sock")
        result = self.once("--socket", path)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, b"")
        self.assertIn(b"nfc: nfc-daemon does not answer on " + path.encode(), result.stderr)

    def test_socket_names_the_daemon_of_the_interface(self):
        self.daemon(TAG)
        path = os.path.join(self.home.name, "nfc-daemon.sock")
        elsewhere = os.path.join(self.home.name, "elsewhere.sock")
        os.rename(path, elsewhere)
        pid, master = self.spawn(args=["--socket", elsewhere], columns=140)
        self.read_until(master, b"04:A1:B2:C3:D4:E5:F6")
        self.quit(pid, master)


if __name__ == "__main__":
    unittest.main()
