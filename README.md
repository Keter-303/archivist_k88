# K88 archiver

[![tests](https://github.com/Keter-303/archivist_k88/actions/workflows/tests.yml/badge.svg)](https://github.com/Keter-303/archivist_k88/actions/workflows/tests.yml)

A command-line archiver in C: packs a file or a directory into one compressed file and can
encrypt it with a password. Compression is zlib, cryptography is OpenSSL; the archive format is
our own.

Made by [@Keter-303](https://github.com/Keter-303) and
[@BladeSparrow](https://github.com/BladeSparrow) as a study project. Later I reworked the
encryption, the password input and the extraction with the help of an AI assistant.

## Use

Linux, a C compiler, zlib and OpenSSL (`sudo apt install build-essential zlib1g-dev libssl-dev`).

```bash
git clone https://github.com/Keter-303/archivist_k88.git
cd archivist_k88
make
make test
sudo make install     # optional, to /usr/local/bin
```

```bash
k88 -c photos         # photos.k88
k88 -e photos.k88     # extracts next to it, never over existing files
k88 -c photos -s      # asks for a password and encrypts
k88 -e photos.k88 -s
```

## Format

The archive is one zlib stream. Inside are the mark `K88ARC\n` and the entries one after another:

| Field | Size | |
|---|---|---|
| type | 1 | `F` for a file, `D` for a directory |
| path length | 4 | |
| path | | relative |
| file size | 8 | |
| mode | 4 | access rights |
| content | file size | |

An encrypted archive wraps all of it:

| `K88ENC1\n` | salt | nonce | ciphertext | tag |
|---|---|---|---|---|
| 8 | 16 | 12 | | 16 |

## Security decisions

- **AES-256-GCM** encrypts and authenticates: with a wrong password or one changed byte nothing is
  extracted. The first version used CBC, which does not notice changes.
- **The key comes from PBKDF2-HMAC-SHA256 with 600,000 iterations** and a random salt, so guessing
  passwords is slow. The first version made a single one.
- **The password is asked for, not passed as an argument**: arguments stay in the shell history and
  are visible to other users.
- **An archive cannot write outside the output directory**: names like `../../.bashrc` and
  absolute paths are refused.
- **Temporary files** have unpredictable names and are readable only by their owner.

The [tests](tests/tests.c) cover each of these except the last and the password prompt. They also
run with the address and undefined-behaviour sanitizers.

## Limits

- Symbolic links and special files are skipped.
- Encryption holds the whole archive in memory, up to 2 GB.
- The size field is not converted between byte orders, so archives move only between
  little-endian machines (x86, ARM).
- If a damaged archive fails halfway, the files already extracted stay.
- Archives encrypted by the first version cannot be opened.
