<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Right-end mark of the composition line (/M)

**English** | [正體中文](BAR-MARK.zh-TW.md)

With `/M`, the far right of the composition line (row 26 on DOS, the bottom line on EPOC and Palm OS, and so on) shows 「祐」 as a mark.
「祐」 (U+7950) exists in Big5 (AFA7), Shift_JIS (9753) and KS X 1001 (E9DE), but not in GB2312 (only in GBK).
So when the frontend reports that 「祐」 cannot be shown (missing from the output encoding or the font, as with Simplified Chinese CP936 / `GB_16.FNT`), 「示右」 is shown instead:
those two characters are in all four double-byte character sets and in every font supplied.  If neither can be shown, there is no mark.

## Shared layer (frontends/dos/doskey.c)

```c
dime_u8 dos_ime_set_mark(dos_ime *d, int on, dos_have_fn have, void *user);  /* returns the cells used: 0, 2, 4 */
dime_u8 dos_ime_mark(const dos_ime *d, const dime_char32 **s);               /* count and characters */
```

- `have(user, c)`: the frontend decides whether a character can be shown (considering both output encoding and font); NULL means everything can.
- When on, `dos_bar()` uses at most `80 − cells − 1` cells (one more as a gap), so the candidate list never covers the mark.
  The frontend draws the mark at the right end of its own line, because widths differ (80 columns on DOS, pixels on EPOC, narrower on the Revo).
- Colour `DOS_A_MARK` (bright yellow on blue, as for Bopomofo symbols).
- Off by default: row 26 is then identical to before, and the differential tests against DOSIME 2.3 are unaffected.

## Tests

`make test-mark` (tests/marktest.py, through the host frontend `dimehost --mark`):
no mark when off; CP950 → 祐; CP936 → 示右; no encoder table → 祐; when on, the candidate line never exceeds the reduced width.
An 80-column line usually has room to spare with 10 candidates, so there is no real case of a list shortened by the mark; only the upper limit is checked.

## Setting and drawing in each frontend

| Frontend | How to turn it on | Where the mark is drawn | Checked |
|---|---|---|---|
| DOS | `DOSIME /M`, `/M2` | Far right of row 26 (80 columns, one cell of gap) | `tests/dosmark.py` checks contents and attributes of row 26 in an emulator |
| UEFI | `/M` in the configuration file | Far right of the composition line (with the wide-character marker) | Seen in QEMU |
| U-Boot | `dime cols <n>`, `dime mark on` | Column `cols − cells` of the last row (UTF-8 terminal) | `test-uboot` checks content and position |
| GRUB 2 | `dime mark on`, `ascii` | Right end of the composition line (one cell of gap) | Seen in QEMU |
| libpayload | `dimelp_mark(1)`, `(2)` | Right end of the composition line (one cell of gap) | Seen in QEMU |
| EPOC FEP / DIMEPOP | A `/M` line in `DIME.CFG` | Right end of the first line; the layout width is reduced by the mark | `/M` seen on emulated Revo and 618C; `/M2` not seen |
| Haiku | A `/M` line in `dime.cfg` | End of the text in the candidate window, after three spaces | Compiled / host tests; not on real hardware |
| Palm OS | Menu Right Mark On/Off | Right end of the first bottom line | Both brackets seen on an emulated Palm Vx 3.5.3 |

DOS, UEFI, EPOC and Palm OS measure the mark in their own cell widths (EPOC and Palm OS in pixels, with one narrow cell before the mark).
Haiku has a floating window with no "right edge of the screen", so the mark goes at the right end of the window.

## Brackets

A lone 「祐」 at the end of the line looks abrupt, so by default it has full-width brackets, matching 【注音】 on the left:

| Setting | Shows | Cells |
|---|---|---|
| `/M` | 【祐】 (【示右】 when missing) | 6 (8) |
| `/M2` | [祐] ([示右] when missing) | 4 (6) |

- `/M` needs U+3010 and U+3011 in the font and encoder table; if either is missing it falls back to half-width `[]`, which need no table.
- The candidate line therefore has `cells + 1` fewer cells (`dos_bar` makes room automatically).
- Frontends: DOS, UEFI, EPOC (FEP, DIMEPOP) and Haiku use `/M`, `/M2` (Haiku in `dime.cfg`); U-Boot has `dime mark on|ascii|off`; Palm OS cycles off → 【祐】 → [祐] in the Right Mark menu item.
- Half-width brackets take one cell each, so frontends measure the width per character (DOS writes one byte, UEFI switches the wide-character marker, U-Boot outputs ASCII).
