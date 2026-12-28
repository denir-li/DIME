<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Text conversion

**English** | [正體中文](CONV.zh-TW.md)

## Usage

```
make sources conv                              # build/dimeconv, build/conv/*.DCT
export DIMECONV=build/conv                     # where the tables are; default: next to the program
dimeconv -f big5 -t utf8 old.txt new.txt       # Big5 -> UTF-8
dimeconv -c s2t < simplified.txt               # Simplified -> Traditional (Taiwan forms)
dimeconv -f gbk -t big5 -c s2t a.txt b.txt     # encoding and script together
```

On DOS the arguments can also be written `/F:BIG5 /T:UTF8 /C:S2T`.  Run it without arguments for help.

| Argument | Meaning |
|---|---|
| `-f`, `-t` | `utf8 utf16 utf16be big5 gbk gb2312 sjis eucjp cp949 euckr hannom`; code page numbers such as `950` and `cp936` are accepted too.  `-t` defaults to utf8 |
| `-c` | `s2t t2s` (Simplified/Traditional), `t2j j2t` (Traditional/Japanese new-style forms), `s2j j2s` (Simplified/Japanese) |
| `-x` | Write characters missing from the target encoding as `&#x4E2D;` instead of `?` |
| `-b` | Add a BOM when writing UTF-8 or UTF-16 |
| `-m` | Leave the tables on disk: slow, but needs very little memory (done automatically on DOS when memory is short) |
| `-d` | Table directory; next the environment variable `DIMECONV`, then the program's own directory |

- Without `-f`, only UTF-8 and UTF-16 with a BOM are recognised.  Big5 and GB are **never guessed**, since a wrong guess would ruin the file.
- Exit codes: 0 everything converted; 1 some characters could not be converted or the input had errors (the count goes to stderr); 2 nothing was done.
- Input and output must be different files.

## EPOC: DIMECONV.EXE

EPOC has no command line, so the program asks for each item: input file, source encoding (press Enter to recognise UTF-8/UTF-16),
target encoding, script conversion, and output file (Enter gives `name-out.ext`).  Names without a drive letter refer to the program's directory.
`.DCT` files are looked for in the program's directory, `D:\DIME\`, `C:\DIME\`, `D:\System\Fep\` and `C:\System\Fep\`, in that order.
On an emulated Series 5mx, Simplified → Traditional followed by conversion to Big5 gives byte-for-byte the same result as the desktop version.

## Palm OS: the Convert menu of DimePad

- It converts the text in the memo pad.  For text from another program, copy it there, Paste in DimePad, convert, then Copy All.
- The tables are `S2T.PDB`, `T2S.PDB`, `T2J.PDB` and `J2T.PDB` from `make palm-pdb`, opened only when needed.
- In the double-byte setup (without DTRE's UTF-8), pasting Chinese needs the matching encoding table (`BIG5.PDB`; GBK and others follow the preferred code page).
  This setup can neither show nor copy out characters outside the code page, such as the Simplified results of Traditional → Simplified on a Big5 device; it reports how many characters were lost.
- The memo pad holds at most 2048 units; what does not fit is counted as lost too.

## Encoding details

- Big5 means cp950, with C6A1–C8D3 (kana, Cyrillic, circled digits, radicals) in the **ETEN** arrangement (`tools/big5.py`, the same as DIME's input).
- The user-defined area FA40–FEFE maps to U+E000–E310, see [USER-CHARS.md](USER-CHARS.md).
- `gb2312` and `euckr` accept GBK and CP949 on input but write only the standard characters.
- Encodings use different Unicode characters for symbols such as 「·、～、—、－、￥」; when one is missing, its look-alike is used.
- Three-byte EUC-JP (JIS X 0212) is not supported.

## Script conversion

「发」 may be 「發」 or 「髮」, which a single character cannot tell.  The text is cut into words, each word and single character having a cost
(-log probability, from the word frequencies of McBopomofo), and the cut with the lowest total cost wins.  Words from OpenCC are included too; those without a frequency count as seen once.

Only words "that shorter ones do not explain" are kept: 8,411 of them, and the whole S2T table is about 230 KB.

**Accuracy**: measured on the Chinese GSD corpus of Universal Dependencies (4,997 sentences in both scripts),
about 98.6% of the characters with several possible forms are right, against about 96.2% when every character simply takes its most common form.

- Still wrong at times: 里/裡, 它/牠, 布/佈, 周/週, 松/鬆, and names of people and places.  Proofread important documents.
- Characters only, not vocabulary: 「软件」 becomes 「軟件」, not 「軟體」.
- The input of `s2t` should be Simplified; converting Traditional text again may change characters that were right.
- `t2j` replaces characters with new-style forms one by one and is not a translation; `s2j` and `j2s` take two steps, by way of Traditional.

## Core API

`core/include/dime_conv.h`.  It allocates no memory and calls no platform API.  Tables are read through a callback, at most 64 bytes at a time,
so they can be in ROM, a file or far memory.  `dime_conv` is about 3 KB.

```
dime_cv_open(&t, read, user, size);
dime_conv_init(&c, DIME_CV_UTF8, 0, DIME_CV_TABLE, &big5, out, user);
dime_conv_script(&c, &t);                       /* up to two stages */
dime_conv_write(&c, bytes, n);                  /* split anywhere */
dime_conv_end(&c);                              /* c.chars, c.bad, c.lost */
```

## Table format (.DCT)

Always little-endian and assembled from bytes, so every platform uses the same file.

| Offset | Contents |
|---|---|
| 0 | `DIMECNV1` |
| 8 | Kind: 1 encoding, 2 script; 9 reserved |
| 10 | u16 code page number |
| 12 | u32 file size |
| 16 | Lookup A: u32 index offset, u32 page offset, u16 index count, u16 page count, u8 value width (2 or 3), 3 reserved |
| 32 | Encoding: lookup B (same format).  Script: u32 record offset, u32 word offset, u16 record count |

- Lookup: `index[key >> 6]` is the page number (u16; 0 means the whole page is empty, others count from 1); within the page take the value at `key & 63`, where 0 means none.
- Encoding tables: A is code to Unicode, B is Unicode to code.
- Script tables: A is character to record number (from 1).  A character without a record never changes and is in no word, so it is a break point.
- A record is 8 bytes: u24 default form, u16 single-character cost, u24 offset of the word list (0 for none).
- Word list: u8 character count (0 ends), u16 cost, the original characters from the second on (u16), the converted result (u16).  Longer words come first.

## Tests

`make test-conv`: every code compared with Python's codecs, script conversion compared with the reference implementation in `tools/mkconv.py`, example sentences,
and damaged tables (ASan/UBSan).  The DOS version is built with `make dosconv` and was compared byte for byte with the desktop version on FreeDOS in QEMU.
