<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# TRGpro real-device test

**English** | [正體中文](TRGPRO-TEST.zh-TW.md)

Target: a TRGpro (Palm OS 3.5.3, 160x160, dry cells).  With hardware definitions added, CloudpilotEmu can emulate a TRGpro (see [PALM-BUILD.md](PALM-BUILD.md)),
but every item below is still **unverified on a real TRGpro**.  Please go through them on the device and report the results.

## 0. Before you start

- Make a HotSync backup first, and make sure the batteries are good (do not lose power while PDBs are being written).
- The files are in `DIME-PALM.zip`: `dime.prc` (about 44 KB) and four databases in `pdb/`.
- Memory needed: about 3.0 MB for the PDBs (PHRASE 2.1 MB, GLYPH 0.47 MB, ASSOC 0.24 MB, CP950 0.08 MB),
  plus about 44 KB for dime.prc; about 23 KB of dynamic memory while running (core 18 KB + application 5 KB).
  If the TRGpro is short of memory, replace GLYPH with the small-font version first (`GLYPH-9x9.PDB` from `make glyphs`; its size has not been measured).
- Do not install `.DTB` or `.BIN` files: those are the originals.  A Palm takes only `.PDB` and `.prc`.

## 1. Installation order

1. First `CP950.PDB` and `GLYPH.PDB` (named `DIME CP950` and `DIME GLYPH`).
2. Then `PHRASE.PDB` and `ASSOC.PDB`.
3. Last `dime.prc`.
4. Expected: the launcher shows a new "dime" (newly installed programs are Unfiled, so set the category menu at the top right to All; Menu → Category can move it to Main).

**Updating an older version**: while system mode is on, `dime.prc` is protected and a new version cannot be installed.  Turn it off first with System Mode On/Off in DIME's menu, switch to another program, then install; turn system mode on again afterwards.

## 2. Tests by itself (Palm OS 3.5.3, ROM 3.5)

| # | Action | Expected |
|---|---|---|
| 1 | Open dime | No Fatal Exception; the bottom line shows 【注音】; the on-screen keyboard is above it (4x12 + function row) |
| 2 | Tap ㄊ ㄞ ˊ | Candidates appear on the bottom line, numbered 1, 2, 3… |
| 3 | Tap the candidate 「台」 | It is selected and the text goes into the memo pad (the blank area at the top) |
| 3a | Type 「台灣」, Enter, then tap the associated word 「流」 | It becomes 「台灣流」 and the next associated words are listed |
| 4 | Tap Space / Bksp / Enter | First tone / select, delete, new line / confirm |
| 5 | Bottom right button BPMF → abc → ABC | The keys change to lower case, then upper case and symbols; tapping types directly |
| 6 | ，。、？！：； on the right | Types full-width punctuation (； is a special case, sent directly) |
| 7 | Menu Bopomofo Layout | Standard → ETEN 26 → Hsu; same on-screen keyboard, all three layouts can type |
| 8 | Menu Right Mark | The mark at the right end cycles off / 【祐】 / [祐] |
| 9 | Menu Soft Keyboard On/Off | The memo pad grows when the keyboard is hidden, and it returns when turned on again |
| 9a | With the on-screen keyboard off, type on an external keyboard and tap candidates or associated words | They can still be tapped (skip this without an external keyboard) |
| 10 | Type on an external GoType keyboard | Physical keys work too, alongside the on-screen keyboard |
| 11 | Menu Copy All, paste into Memo Pad | Pasted as Big5 double bytes |

### What to look at in the 160x160 layout

- The on-screen keyboard is 156 px wide and should be centred, with about 2 px on each side.
- With the default 16x16 glyphs the bottom line always reserves 2 lines (32 px) and the keyboard takes 65 px, leaving only 2 or 3 lines of memo pad.
  If that feels cramped, use a small-font GLYPH (9x9 or 11).
- Candidates beyond 2 lines are paged (scroll buttons or five-way navigator).

## 3. System mode (a field in any program), experimental

> The cause of the earlier crash (Invalid chunk ptr) was found and fixed, and an emulated TRGpro has been tested (see [PALM-BUILD.md](PALM-BUILD.md)).  It is still untested on real hardware, so make a HotSync backup first.

1. DIME's menu System Mode On/Off → the message "System mode is on" ("System mode is off" when turning it off).
2. Open Memo Pad, make a new memo, tap the keyboard button (ABC icon) in the Graffiti area.
3. Expected: a full-screen dime dialog (keyboard + bottom line + Done / ABC / Cancel).
4. Type ㄊㄞˊ, tap 「台」, press Done: the field receives 2 bytes (Big5 A5 78); on a ROM without a Chinese system it is normal to see "¥x".
5. ABC should open the system's own keyboard; Cancel should write nothing.
6. Tapping the keyboard button while the dialog is open must not re-enter it.
7. After a soft reset (the reset hole), system mode reinstalls itself according to the preferences; choosing the menu item again turns it off.
8. Try fields in Address Book and Date Book as well.

> Note: a possible suspect (a guess, not confirmed) is that TRG's CF / BigHAL or a leftover input method has replaced `SysKeyboardDialog`.  If the system mode dialog does not appear,
> please report whether other keyboard or input method hacks are installed (for example remains of GBKOS / PalmIME).

## 4. What to report

Please report: OK or problem for each item, a description or photo of any problem, whether there was a Fatal Exception (with its message), and free memory (the App > Info screen).
