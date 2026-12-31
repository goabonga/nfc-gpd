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

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.

## License

[MIT](LICENSE)
