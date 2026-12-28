<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME design notes

**English** | [正體中文](DESIGN.zh-TW.md)

DIME's core was ported from the DOS input method DOSIME 2.3.  These rules were set when it was split into a core and frontends.

## Core and frontend

| Core | Frontend |
|---|---|
| Table lookup, sentence composition, candidates, learning, associated words, kana and Korean composition | Key decoding, switching Chinese/English, drawing the composition line, output encoding, files |

The core takes only symbols (Bopomofo, letters, radical keys) and knows no scan codes.  It reads tables and asks whether a character can be output only through the two callbacks in `dime_env`.

## Portability rules

- **No writable global or static variables**: EPOC DLLs and some Palm OS programs cannot have them.  Read-only tables use `DIME_ROM`.
- **No assumptions about alignment or byte order**: a 68000 crashes when it reads a word at an odd address.  Tables are always assembled byte by byte with `dime_rd16()` and `dime_rd32()`.
- **No assumptions about the width of `int`**: it may be only 16 bits on DOS and 68k, so meaningful quantities use the types in `dime_types.h`.
- **No 32-bit multiplication or division**: compilers call runtime helpers for them, and the core links no C library.  Multiply with `dime_mul32x16()`.
- **No pointers stored in integers**: store an index or a table offset.

## Other decisions

- **UTF-32 inside, UTF-16 in tables**: a CJK character takes 2 bytes as in Big5, so tables do not grow, and the same table differs only in byte order.
  Converting to Big5 and other encodings is the frontend's job, with tables made by `dimec.py codepage`.
  Big5 means `big5eten` of `tools/big5.py`: cp950 plus the ETEN extension (kana and others at C6A1–C8D3).
  For user-defined characters see [USER-CHARS.md](USER-CHARS.md).
- **Persistent and scratch areas are separate**: the user phrase table always stays; the scratch area is a union used only by the current engine, and switching engines commits the composition before clearing it.
  This is why Bopomofo can be loaded together with Mozc and Korean.
- **A damaged table** must never make the core read or write outside its own buffers.

## Test data

The keys and screens in `tests/golden/` were recorded from DOSIME 2.3 to make sure behaviour did not change in the port.  After an intended change of behaviour, rewrite them with
`python3 tests/difftest.py --update` and say why in the commit.
