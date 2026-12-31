# nfc-gpd

A terminal application for NFC (near-field communication).

nfc has no feature beyond what this page describes yet: it does not talk to
an NFC reader or tag.

## Requirements

- a C11 compiler (gcc or clang);
- [ctui](https://github.com/goabonga/ctui) >= 0.2.0 and ncursesw, found with
  `pkg-config`;
- Python 3 for the interface tests.

## Usage

```bash
nfc
nfc --help
nfc --version
```

Without an option, nfc opens its interface; it needs an interactive terminal.

## Exit status

| Status | Meaning |
| --- | --- |
| `0` | success |
| `1` | the terminal is not interactive or cannot be initialised |
| `2` | invalid command line; the usage is printed on the standard error |

## Keys

| Keys | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |

## Build

```bash
make
./build/nfc --version
```

`make install` installs the binary under `$(PREFIX)/bin` (default
`/usr/local`) and the manual page under `$(PREFIX)/share/man/man1`, honouring
`DESTDIR`; `man ./doc/nfc.1` reads it from the sources.
`make uninstall` removes the files `make install` put there.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.
The interface tests drive the program in a pseudo-terminal.
`make test` also stages `make install` and checks the manual page.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```

## License

[MIT](LICENSE)
