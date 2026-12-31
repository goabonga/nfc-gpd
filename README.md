# nfc-gpd

A terminal application for NFC (near-field communication).

nfc has no feature beyond what this page describes yet: it does not talk to
an NFC reader or tag.

## Requirements

- a C11 compiler (gcc or clang).

## Usage

```bash
nfc --help
nfc --version
```

## Exit status

| Status | Meaning |
| --- | --- |
| `0` | success |
| `2` | invalid command line; the usage is printed on the standard error |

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
`make test` also stages `make install` and checks the manual page.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```

## License

[MIT](LICENSE)
