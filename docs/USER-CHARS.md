<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# User-defined characters

**English** | [正體中文](USER-CHARS.zh-TW.md)

Big5 FA40–FEFE (785 codes) are left for user-defined characters and map to U+E000–E310 in order.  DTRE, DOSCJK and Windows use the same mapping,
so files and fonts can be exchanged among them.

| Big5 | Unicode | BDF encoding |
|---|---|---|
| FA40 | U+E000 | 57344 |
| FAA1 | U+E03F | 57407 |
| FB40 | U+E09D | 57501 |
| FEFE | U+E310 | 58128 |

## Typing your own characters

Add a line to the `%chardef` part of a `.cin` file, with the character from U+E000 on written directly (UTF-8), then compile it into a table:

```
python3 tools/dimec.py cin my.cin --charset big5eten -o MY.DTB
```

- To write U+E000, use `python3 -c "print('\ue000')"`.  The `printf '\ue000'` of bash prints it literally outside a UTF-8 locale.
- Characters from U+E311 on are not in Big5, and `--charset big5eten` leaves them out.
- The tables supplied contain no user-defined characters, and neither does the Bopomofo dictionary; to type them with Bopomofo, add them to the source of `PHRASE.DTB` and rebuild it.
- Big5 output needs the `CP950.DTB` of 0.88 or later; UTF-8 output needs none.

## Drawing your own characters

The display layer supplies the glyphs.  Draw 16×16 glyphs in a BDF file (or Unifont `.hex`) with encodings from 57344 on, then put them into a Big5 font; other characters stay the same:

```
python3 tools/cjkfont.py --patch B5_16.FNT --user my.bdf -o MY.FNT
```

Characters not drawn yet appear as a box reading "DIY", or as four corners and a plus sign in fonts below 13 dots, the same as in DTRE.  When `mkhiifont.py` makes fonts for UEFI, EPOC and Palm OS,
it takes only the characters you have drawn.  For DTRE's fonts follow DTRE's instructions.

DIME's input line uses its own glyph file (`DIMEGLY.BIN`, `GLYPH.PDB`).  To show your characters there, rebuild it from the `MY.FNT` above:

```
python3 tools/mkhiifont.py --epoc MY.FNT -o DIMEGLY.BIN                       # EPOC
python3 tools/mkhiifont.py --epoc --native MY.FNT -o GLYPH.BIN                # Palm OS
python3 tools/dtb2pdb.py GLYPH.BIN -o GLYPH.PDB --name "DIME GLYPH"
```

Emulator screenshots: `tests/palm/palm-uda.png`, `tests/epoc/uda-5mx-word.png`, `tests/epoc/uda-osaris-agenda.png`

## Conversion

`dimeconv` keeps user-defined characters when converting between Big5 and Unicode (`BIG5.DCT` and `BIG5.PDB` of 0.88).  Only the code is kept; the glyph does not travel with the file.
GBK, Shift_JIS and EUC-KR have no corresponding codes, so there they count as characters that cannot be converted.
