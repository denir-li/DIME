<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME table format 1

**English** | [正體中文](TABLES.zh-TW.md)

`tools/dimec.py` compiles source data into this format; the writer is in `tools/dimefmt.py`, and the recipes of the standard tables are in `tools/mktables.py` (`make sources tables`).

## 1. Common rules

- **Text**: values are always stored as **UTF-16**.  The core decodes them to UTF-32 after reading; a CJK character takes 2 bytes, as in Big5.
- **Byte order**: given by header +6 (0 = little-endian, 1 = big-endian), and followed by all multi-byte numbers and UTF-16 values.  `dimec.py --be` produces big-endian (68k).
  - Exception 1: the **keys** of conversion tables are always **big-endian** UTF-16, so that comparing bytes gives code point order and binary search need not consider byte order.
  - Exception 2: the user phrase file (`DIMEUSR1`) is always little-endian, because it moves between machines.
- **Alignment**: the core always reads byte by byte and assumes no field is aligned (reading a word at an odd address is a bus error on the 68000).
- **Trimming per platform**: options such as `--charset big5eten` keep only characters the target platform can show.  The format itself does not depend on the platform.
- **Loading in pieces**: the core reads no more than `DIME_READ_MAX` (4,160 bytes) at a time, but a read may cross the frontend's segment boundaries (64 KB per record on Palm OS); the frontend's `read` callback splits it.

## 2. Header (64 bytes)

| Offset | Size | Contents |
|---|---|---|
| +0 | 4 | `DIME` |
| +4 | u8 | Kind: 1 Bopomofo dictionary, 2 associated words, 3 lookup, 4 conversion table with frequencies |
| +5 | u8 | Format version (1) |
| +6 | u8 | Byte order: 0 little, 1 big |
| +7 | u8 | Reserved (0) |
| +8 | u32 | File size |
| +12 | u32 | Reserved (0) |
| +16 | 48 | Fields specific to the kind (below) |

Kinds 3 and 4 have another 568 bytes of **metadata** after +64:

| Offset | Size | Contents |
|---|---|---|
| +64 | u16[10] | Selection keys (`%selkey`), padded with 0 |
| +84 | u8, u8, u16[8] | Name length, 0, name (for example 「倉頡」; the frontend adds the brackets) |
| +102 | u8, u8, u16[8] | Selection label length, 0, label (for example 「選字」「候補」) |
| +120 | u16[128][2] | Radical names: ASCII key → at most 2 UTF-16 units; 0 = not an input key |

Data starts at +632.

## 3. Kind 1: Bopomofo dictionary

| Field | Contents |
|---|---|
| +16 u32 | Index offset (16384 entries × 8 bytes) |
| +20 u32 | Record area offset |
| +24 u32 | Record area size |
| +28 u32 | Number of records |
| +32 u32 | Size in bytes of the largest group |
| +36 u8 | Longest word (syllables) |
| +38 i16 | Threshold of extra characters: single characters scoring below it were added by `extphrase.py` and must be checked with `can_output` before being offered; 0 = none |

- **Syllable code (phone)**: `initial<<9 | medial<<7 | final<<3 | tone`, 0 in a field meaning none; tone 0 is the first tone, 1–4 are ˊ ˇ ˋ ˙ in order.
- **Index**: `index[phone]` = u32 group offset (relative to the record area), u16 group size in bytes, u16 count.
- **Group**: all words starting with this syllable, sorted by (length, following syllables, score from high to low).  Words with equal scores are sorted by the code of their value: in the `--charset` encoding if given (Big5, for example), otherwise by code point.
- **Record**: u8 syllables, u8 UTF-16 units of the value, i16 score (log10 probability × 1000), u16 following syllables[n−1], u16 value[].  Every record has an even length.

## 4. Kind 2: associated words

| Field | Contents |
|---|---|
| +16 u32 | Index offset |
| +20 u32 | Number of index entries |
| +24 u32 | Data offset |
| +28 u32 | Data size |
| +32 u16 | Most associated words per character |

- **Index**: (u32 code point, u32 data offset) sorted by code point, found by binary search.
- **Record**: u8 count, then for each a u8 number of UTF-16 units and the units.  A whole record is at most 128 bytes.

## 5. Kind 3: lookup (.cin, kana to kanji, Korean Hanja, Korean)

| Field | Contents |
|---|---|
| +16 u32 | Number of entries |
| +20 u32 | Entry area offset (= 632) |
| +24 u32 | Value area offset |
| +28 u32 | Value area size |
| +32 u8 | K: key length (bytes, padded with 0) |
| +33 u8 | Flags: 1 send automatically when the key sequence is unique, 2 case sensitive, 4 conversion table (attached to the previous lookup engine), 16 Korean two-set |
| +34 u8 | Kind of key: 0 ASCII, 1 UTF-16BE |
| +35 u8 | Number of selection keys |

- **Entry**: key[K] plus u32 value offset (relative to the value area), stably sorted by the bytes of the key; the order of entries with the same key is the order of candidates.
- **Value**: u8 number of UTF-16 units plus the units (at most 16).  Identical values are stored once.
- **Korean**: flag 16, no entries.  The composition rules are in the core; syllables missing from KS X 1001 are decided by the frontend's `can_output`, so the old syllable bitmap is no longer needed.
- **Kana to kanji**: keys are only hiragana and 「ー」 (at most 8), because the reading buffer holds only those.  mkskk.py also expands okurigana of English abbreviations; those keys can never be found, so they are left out.

## 6. Kind 4: conversion table with frequencies (Mozc)

| Field | Contents |
|---|---|
| +16 u32 | Number of blocks |
| +20 u32 | Block index offset |
| +24 u32 | Block area offset |
| +28 u32 | Connection cost matrix offset (= 632) |
| +32 u8 × 6 | NC, BOS right class, EOS left class, unknown word left class, unknown word right class, unknown word cost |
| +38 u16 | Block size (1,024) |

- **Matrix**: NC × NC u8, arranged as `M[right class of previous word][left class of next word]`.
- **Block index**: 12 bytes per block: the first reading code of the block in 8 bytes (padded with 0), then the u32 block offset.
- **Block**: 1,024 bytes; records do not cross blocks, and at least one 0 is left at the end.
- **Record**: klen, reading code[klen], n, then n candidates, each (cost, left class, right class, slen, value):
  - slen < FEh: the value is slen UTF-16 units;
  - FEh: the value equals the reading (hiragana);
  - FFh: the value is the reading in katakana.
- **Reading code**: ぁ(U+3041)–ん(U+3093) are coded 01–53h and ー 54h.  This does not depend on the text encoding, so nothing changes when coming from Shift_JIS.

## 6a. Kind 5: output encoder table (for frontends)

Frontends such as DOS have to turn UTF-32 back into the display layer's encoding, and `can_output` relies on this table too.  It is made with `dimec.py codepage --charset big5eten --cpnum 950 -o CP950.DTB`, and DOSIME 3 loads `CP<code page>.DTB` according to the display layer's code page.

| Field | Contents |
|---|---|
| +16 u32 | Number of entries |
| +20 u32 | Data offset (= 64) |
| +24 u16 | Code page number |

- **Data**: 6 bytes each, a u32 code point plus a u16 local code, sorted by code point.  Local codes above FFh are double-byte, sent high byte first.
- When a character has two local codes, the one Python's encoder chooses is used.  ASCII is not included and is always output as is.

## 7. User phrase file `DIMEUSR1`

- **Header**: 'DIMEUSR1', u16le count, u16le 0.
- **Record**: 52 bytes each: u8 syllables, u8 characters, u8 kind (0 learned, 1 user-defined), u8 0, u16le phones[8], u32le characters[8].
- Read and written by `dime_userdict_read` / `dime_userdict_write`.

## 8. Verification

`make test-tables` compares the tables compiled from the pinned sources (little- and big-endian) with `tests/golden/tables.sha256`.
These tables are byte-for-byte identical to those of DIME's predecessor DOSIME 2.3 after conversion.
