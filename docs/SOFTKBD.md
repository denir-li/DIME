<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# On-screen Bopomofo keyboard (Palm OS)

**English** | [正體中文](SOFTKBD.zh-TW.md)

The layout follows the *idea* of PalmIME (4 rows × 11 columns of Bopomofo keys, one line of candidates, and a bottom row of Done / ← / A / 1).  None of its code or images is used.

## Key faces and licences

| Part | Source | Licence |
|---|---|---|
| Bopomofo glyphs (37 symbols + 4 tones) | BoutiqueBitmap 9×9 (BoutiqueBitmap9x9 1.9), rendered at 10 px, 1 bit | SIL OFL 1.1 (`third_party/OFL-BoutiqueBitmap9x9.txt`); the generated `frontends/palmos/bpmfkeys_glyph.h` says so in its header and stays under the OFL |
| 3×5 letter hints at the top right | Bitmaps the author drew by hand years ago; the font table in `tools/bpmfkeys.py` matches them (compared cell by cell: 34 of 41 identical, the other 7 differ by where the JPEG was cropped) | Project licence (Apache-2.0 OR BSD-2-Clause-Patent), `frontends/palmos/bpmfkeys_hint.h` |
| Everything else | — | Apache-2.0 OR BSD-2-Clause-Patent |

- The font itself is **not in the repository**, only the 41 small bitmaps converted from it (about 0.9 KB).  To regenerate them:
  `python3 tools/bpmfkeys.py --font BoutiqueBitmap9x9_1.9.ttf --header frontends/palmos`
- The OFL in short: embedding, modifying and distributing with software are allowed; derivatives (these 41 bitmaps) stay under the OFL with the copyright notice, may not be sold by themselves and may not use reserved font names.
  This OFL.txt lists no reserved font names.  The upstream README also mentions referring to BestTen-DOT, while OFL.txt names only M+ BITMAP FONTS;
  upstream is authoritative on where the Bopomofo glyphs come from, and it is worth asking the author once more before a formal release (this is not legal advice).
- The binary `dime.prc` contains these 41 bitmaps, so NOTICE must carry the OFL statement and copyright holders when it is distributed.

## Layout

- Each cell is 13×13: a 10×10 Bopomofo glyph (about 7×9 of ink) and a 3×5 letter hint at the top right.
- 4×11 is 143 px wide and 52 px high, leaving 17 px on a 160 px screen; the column on the right holds punctuation.
- Tapping sends the Bopomofo symbol directly (`BPMFKEY`), without going through the key assignment, so the standard, ETEN 26 and Hsu layouts share one keyboard.
- Preview: `python3 tools/bpmfkeys.py --font <ttf> --preview out.png`.

## Status: main screen

- DimePad's main screen has the 4×11 Bopomofo keyboard plus a row of Space / Bksp / Enter / CH/EN; the menu item "Soft Keyboard On/Off" hides it (shown by default, kept in the preferences).
- A tap temporarily switches the layout to Dachen and sends the corresponding ASCII key, which is how the three layouts share one keyboard.  In English mode, tapping a Bopomofo key sends nothing.
- The keyboard sits right above the bottom line (with two lines reserved), so it does not move as the composition line grows and shrinks; with the keyboard shown, the composition line has at most two lines.

## Status: punctuation, English layers and tapping candidates

- 12 columns × 4 rows plus the function row; six keys were added, ，。、？！：； (the original （） became ：；).  Their faces also come from BoutiqueBitmap9x9 (OFL-1.1, indices 41..47).  They are sent as Shift + symbol, and 「；」 is sent directly as a full-width character.
- Three layers: BPMF → abc → ABC (the bottom right button cycles); the English layers put ASCII straight into the input area.
- Tapping a candidate: `BarPick` finds the nearest numbered cell to the left of the tap, equivalent to pressing that selection key.  It also works with the on-screen keyboard turned off.
- Verified on an emulated HandEra 330 (ROM 3.5.2): tapping candidates, the abc/ABC layers, punctuation.  Not verified: a real TRGpro, the 160x160 layout, `/K2`.

## Status: system mode

- The composition dialog of system mode is now full screen (160x160, `KbdForm` AT 0 0 160 160, content width 160); the on-screen keyboard, tapping candidates and the BPMF/abc/ABC layers all work inside it.  The Done / ABC / Cancel buttons are at the bottom.
- Verified on an emulated HandEra 330 (ROM 3.5.2): turn on system mode → new memo in Memo Pad → tap the keyboard button in the Graffiti area → the dialog appears → type ㄊㄞˊ on the on-screen keyboard, tap the candidate 「台」 → Done.
- The memo receives the Big5 double byte A5 78.  A ROM with English system fonts has no CJK glyphs and shows it as "¥x", as expected (a Chinese system such as GBKOS or DTRE is needed to see the character).
- Not verified at that time: a real TRGpro, the ABC button returning to the original keyboard, Cancel, other programs (Address Book and so on).  Later results are in [PALM-BUILD.md](PALM-BUILD.md).
