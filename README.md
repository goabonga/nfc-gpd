# nfc-gpd

[![ci](https://github.com/goabonga/nfc-gpd/actions/workflows/ci.yml/badge.svg)](https://github.com/goabonga/nfc-gpd/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/goabonga/nfc-gpd)](https://github.com/goabonga/nfc-gpd/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A terminal application for NFC (near-field communication), in two programs:
`nfc-daemon` finds the NFC readers and reads the tags put on them, and `nfc`
is the terminal interface that shows them.

## Requirements

- a C11 compiler (gcc or clang) and a C++11 compiler (g++ or clang++);
- [ctui](https://github.com/goabonga/ctui) >= 0.2.0, ncursesw, json-c and
  toml11, found with `pkg-config`;
- for nfc-daemon, the PC/SC library libpcsclite (`pcsclite`) to build, and
  to run its service `pcscd` with a driver for the reader (`ccid`, or
  `acsccid` for the readers of ACS);
- Python 3 for the daemon and interface tests.

## Usage

```bash
nfc [--ascii] [--no-color] [--socket PATH]
nfc [--socket PATH] --once
nfc --help
nfc --version
nfc --dump-config
nfc --check-config
```

Without `--once` or one of the last four options, nfc opens its interface; it
needs an interactive terminal. `--ascii` keeps the interface to ASCII characters, for
a font without the other ones; `--no-color` runs it without colours, as the
`NO_COLOR` environment variable does.
`--dump-config` and `--check-config` are described under
[Configuration](#configuration).

nfc asks [the daemon](#the-daemon) for what it shows, twice a second, on the
socket given by `--socket PATH`, else on `$NFC_GPD_SOCKET`, or on
`/run/nfc-gpd/nfc-daemon.sock` when the variable is not set.

`--once` prints the readers and the tags on the standard output, a line each,
and exits; it needs no terminal.

The interface shows:

- the readers, and for each whether it is empty, holds a tag or cannot be
  used;
- the tags seen since the daemon started, the latest first: when each came,
  whether it is still on its reader, its type, its UID, what its NDEF
  message says and the reader it was put on.

A tag that comes is selected as long as the latest one was; the selection
otherwise stays on its tag.

`Enter` shows all of the selected tag, and follows it while it is shown:

- its type, its UID, its technology, the answer to reset the reader made for
  it, its reader, when it came and when it left;
- how its reading went, the bytes read from its memory, the room it has for
  an NDEF message and whether that message can be replaced;
- the records of its NDEF message: the language and the text of a text
  record, the URI of a URI record, and for any other record its type, the
  size of its payload and its first bytes.

`m` shows the bytes read from the memory of the selected tag, or of the tag
shown, in hexadecimal and as text; the arrows, `PageUp`, `PageDown`, `Home`
and `End` move through them, and a click goes to a byte. `m` again shows the
rest of the tag. The bytes can only be looked at.

`Enter` or `Esc` goes back to the tags.

`Delete` asks the daemon to forget the tags that left their reader: they
disappear for every program that asks the daemon, and nothing can bring them
back. A tag still on its reader stays.

When the daemon does not answer, nfc says why and what to do: start the
service, or join the group `nfc-gpd`. When the daemon stops, nfc keeps
showing what it last said. It also says when there is no reader, and when
the daemon cannot reach `pcscd`.

## Exit status

| Status | Meaning |
| --- | --- |
| `0` | success |
| `1` | the terminal is not interactive or cannot be initialised, the configuration is invalid, or the daemon does not answer `--once` |
| `2` | invalid command line; the usage is printed on the standard error |

## The daemon

`nfc-daemon` finds the contactless readers of the PC/SC service (`pcscd`),
whether they are plugged in before or after it starts, and reads each tag
put on one of them. It serves the readers, the tag on each of them and the
tags seen since it started on a Unix socket.

```bash
nfc-daemon [--socket PATH] [--interval SECONDS]
nfc-daemon --help
nfc-daemon --version
```

| Option | Meaning |
| --- | --- |
| `--socket PATH` | listen on `PATH` instead of `$NFC_GPD_SOCKET`, or of `/run/nfc-gpd/nfc-daemon.sock` when the variable is not set |
| `--interval SECONDS` | look at the readers every `SECONDS`, from 0.1 to 60 (default 0.5) |

### What is read

The daemon only reads, and only what a tag gives to anyone: no key is ever
presented or searched for, nothing is written and no tag is emulated.

| Tag | What is read |
| --- | --- |
| NFC Forum Type 2 (MIFARE Ultralight, NTAG) | the UID, the memory and the NDEF message |
| ISO 14443-4 card that is an NFC Forum Type 4 tag | the UID, the capability container and the NDEF message when anyone may read it |
| other ISO 14443-4 card | the UID |
| MIFARE Classic, Mini and Plus, FeliCa, Topaz, ISO 15693 | the UID; their memory is not read |
| card with contacts | nothing: it is never sent a command |

A tag is named after the answer to reset the reader makes for it. At most
8192 bytes of a tag are kept. A tag another program is using is left to that
program: it is tried again three times while it stays on the reader.

### Readers

Any reader `pcscd` knows is used: the readers that follow the CCID standard
with the `ccid` driver, among them the ACR122U, and the readers of ACS with
`acsccid`. The daemon keeps running without `pcscd` or without a reader, and
tells its clients so; it finds a reader when it is plugged in and drops it
when it is unplugged.

`pcscd` only sees a reader the kernel left alone. Linux has a driver of its
own, `pn533_usb`, for the readers built on a PN533 chip and for the ACR122U:
when it is loaded it takes the reader and `pcscd` cannot. `lsmod | grep
pn533` tells; nfc-gpd never unloads or blacklists a module by itself. To
leave these readers to `pcscd`, as root:

```bash
printf 'blacklist pn533_usb\nblacklist pn533\nblacklist nfc\n' > /etc/modprobe.d/nfc-pcsc.conf
modprobe -r pn533_usb pn533 nfc
```

### Privacy

The UID and the contents of a tag can identify its holder. The daemon keeps
the tags of the session in memory only, at most 64 of them: it writes
nothing to disk, and its messages name the readers that come and go, never a
tag. Stopping it forgets everything; a client may ask it to forget the tags
that left their reader. Only who may open the socket can read the tags: it is
created with the permissions `0660`.

The socket is removed when the daemon stops on `SIGINT` or `SIGTERM`. The
daemon exits with 0 when stopped, 1 when it cannot listen on its socket and 2
for a bad command line.

### The service

`make install` also installs `nfc-daemon.service`, the system user `nfc-gpd`
it runs as, without any privilege, and a polkit rule. `pcscd` only lets the
users of an active local session use the readers; the rule,
`$(PREFIX)/share/polkit-1/rules.d/nfc-gpd.rules`, lets the user `nfc-gpd`
too, and nobody else. polkit only reads the rules of
`/usr/share/polkit-1/rules.d` and of `/etc/polkit-1/rules.d`: with another
`PREFIX` than `/usr`, copy the rule to `/etc/polkit-1/rules.d`. Create the
user, then start the daemon now and at every boot:

```bash
sudo systemd-sysusers
sudo systemctl enable --now nfc-daemon.service
```

The service asks for `pcscd.socket`, which starts `pcscd` when the daemon
first looks for readers: enabling the service is what makes `pcscd` run.

The socket, `/run/nfc-gpd/nfc-daemon.sock`, belongs to the group `nfc-gpd`:
its members can read every tag put on a reader. Add the users who run `nfc`
to it, then log in again.

```bash
sudo usermod -aG nfc-gpd "$USER"
```

`journalctl -u nfc-daemon.service` shows the readers that come and go and
why the daemon cannot look for them.

## Keys

| Default keys | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |
| `Enter` | show all of the selected tag, or go back to the tags |
| `m` | show the memory of the tag, or the rest of it |
| `Esc` | go back to the tags |
| `Delete` | forget the tags that left their reader |
| `Up`, `Down`, `k`, `j` | select a tag, scroll the tag shown or move through its memory |
| `Left`, `Right` | move through the memory |
| `PageUp`, `PageDown`, `Home`, `End` | move faster |

The keys of the actions `help`, `quit`, `detail`, `memory` and `forget` can
be changed in the [configuration](#configuration); `Esc` and the keys that
move cannot.

A click selects a tag or goes to a byte of the memory, and the wheel scrolls
what is shown.

## Configuration

nfc reads `$XDG_CONFIG_HOME/nfc-gpd/config.toml` (by default
`~/.config/nfc-gpd/config.toml`) when it exists. Values left out keep their
defaults; an invalid file stops nfc with a message.

```bash
mkdir -p ~/.config/nfc-gpd
nfc --dump-config > ~/.config/nfc-gpd/config.toml   # start from the defaults
nfc --check-config                                  # validate the file
```

`[keybindings]` binds each action (`help`, `quit`, `detail`, `memory`,
`forget`) to a shortcut or to a list
of up to four: a printable character (`q`, `?`), `Ctrl+A` to `Ctrl+Z`, `F1`
to `F24`, `Up`, `Down`, `Left`, `Right`, `Home`, `End`, `PageUp`, `PageDown`,
`Enter`, `Tab`, `Space`, `Backspace` or `Delete`. An empty list disables an
action, except `quit`; a key cannot be bound to two actions.

`[theme]` sets the colours (`foreground`, `background`, `bar`, `dark`, `soft`,
`inactive`, `text`, `green`, `red`, `yellow`, `info`, `green_bright`,
`yellow_bright`, `red_bright`, `accent`, `cyan`, `black`), each as an
xterm-256 index (`-1` is the terminal default), a colour name (`red`,
`bright_blue`, `default`) or `#RRGGBB`.

[examples/config.toml](examples/config.toml) lists every setting with its
default value.

## Build

```bash
make
./build/nfc --version
./build/nfc-daemon --version
```

`make install` installs the two programs under `$(PREFIX)/bin` (default
`/usr/local`), the manual pages under `$(PREFIX)/share/man`, and
[the service](#the-service) of the daemon: its unit under
`$(PREFIX)/lib/systemd/system`, its user under `$(PREFIX)/lib/sysusers.d` and
its polkit rule under `$(PREFIX)/share/polkit-1/rules.d`. It also installs
the example configuration as `$(PREFIX)/share/doc/nfc-gpd/config.toml` and
the licence under `$(PREFIX)/share/licenses/nfc-gpd`. It honours `DESTDIR`;
`man ./doc/nfc.1` and `man ./doc/nfc-daemon.8` read the pages from the
sources.
`make uninstall` removes the files `make install` put there.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.
The interface tests drive the program in a pseudo-terminal.
The daemon is tested without a reader: a stand-in for libpcsclite and a file
describing readers and tags take the place of the PC/SC service, which the
tests never reach.
`make test` also stages `make install` and checks what it ships.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE)
