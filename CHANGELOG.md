# Changelog

All notable changes to this component are documented here.

## [0.2.0] - 2027-01-02

### Added

- define the frames and the encoding of the socket (`0deafaa`)
- read the records of an NDEF message, its texts and its URIs (`2536c73`)
- describe a tag and name it from its answer to reset (`11dece6`)
- read the memory and the NDEF message of type 2 and type 4 tags (`f80f4bc`)
- carry the readers and the tags in a snapshot (`51c14d8`)
- serve the snapshot and take the forget requests on a Unix socket (`a5e7e4f`)
- ask the daemon for its snapshot or to forget the tags (`e886a88`)
- follow the readers and their tags through a session (`339cf87`)
- find the readers and talk to their tags through PC/SC (`7dea89a`)
- let a file stand in for the readers and their tags (`b69bd5b`)
- add nfc-daemon finding the readers and serving their tags (`0190ac6`)
- **ui**: show the readers and the tags nfc-daemon serves (`7869dac`)
- **ui**: show all of the selected tag and the records of its message (`8309427`)
- **ui**: show the bytes read from the memory of a tag (`fafe102`)
- **ui**: ask the daemon to forget the tags that left (`71db75d`)
- **cli**: add --socket and --once printing the readers and the tags (`06e4067`)

## [0.1.0] - 2027-01-01

### Added

- **cli**: add the nfc command printing its version and usage (`d8c7649`)
- **ui**: open the nfc interface and quit it with q or Ctrl+Q (`ebfffbe`)
- **ui**: show the keyboard shortcuts on F1 in a closable dialog (`552e893`)
- **config**: read the keybindings and the theme from config.toml (`a4ab090`)
- **cli**: add the --ascii and --no-color options (`e266a69`)
