<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME's Palm OS frontend (DimePad)

**English** | [正體中文](README.zh-TW.md)

A 68k program for Palm OS 3.5 and later (nothing below 3.5 is supported; the author's own device is a TRGpro with Palm OS 3.5.3).  ARM devices with Palm OS 5 run it through PACE.

<table><tr>
<td><img src="../../docs/images/palmos-dialog.png" alt="System mode dialog" width="260"></td>
<td><img src="../../docs/images/palmos-address.png" alt="Address Book" width="260"></td>
<td><img src="../../docs/images/palmos-os5.png" alt="Palm OS 5" width="260"></td>
</tr><tr>
<td>System mode: the dialog with associated words</td>
<td>The text in the built-in Address Book (shown by DTRE)</td>
<td>The same dialog on Palm OS 5</td>
</tr></table>

Emulated Palm Vx (Palm OS 3.5.3) and Tungsten E2 (Palm OS 5.4.7).

## Two ways to use it

**System mode**: turn it on with System Mode On/Off in the menu.  Then, in a text field of any program, tap the keyboard button in the Graffiti area and DIME's composition dialog appears.  When you finish, Done inserts the text into the original field, replacing the selection; ABC switches to the system's own keyboard; Cancel discards.  The output encoding follows DTRE's setting (Big5 or UTF-8); without DTRE it is Big5.  On Palm OS 3.5 to 4.x this works by replacing the system trap `SysKeyboardDialog`:

- **A small resident function**: it runs inside the calling program and uses neither global variables nor string constants.  It notes the current field and then starts DimePad with `SysAppLaunch` (with `sysAppLaunchFlagNewGlobals`).  DIME's core and screen therefore run in DimePad's own globals, unaffected by the caller.
- **Staying in memory**: at installation DimePad's code #1 is locked and the database protected with `DmDatabaseProtect`, so the function can still be called after DimePad exits; the original address is kept in a Feature.
- **No re-entry**: while the dialog is open, tapping the keyboard button again uses the original keyboard.
- **After a reset**: a soft reset removes system trap patches, so DimePad reinstalls it on `sysAppLaunchCmdSystemReset` according to its preferences.
- **Turning it off**: choosing the menu item again restores the trap, unlocks and removes the protection.  If another program has replaced the trap since, DIME leaves it alone.

**System mode on Palm OS 5**: OS 5 does not support patching system traps, so the public notification `sysNotifyVirtualCharHandlingEvent` is used instead (the system sends it before handling a virtual character, and setting `handled` to true stops further processing).

- **No dialog during the broadcast**: the handler only creates an invisible form, queues an event and returns; when the event comes back to DIME through the program's `FrmDispatchEvent`, the broadcast is over and the dialog opens.  The rest is the same as on 3.5 to 4.x.
- **It reacts only to the on-screen keyboard buttons (abc, 123).**  When a program calls `SysKeyboardDialog` itself (for example Keyboard in the Edit menu), the system's own keyboard opens.  Devices without a Graffiti area (such as the Treo) have no such button; use the memo pad there.
- **Verified on an emulated Tungsten E2 (Palm OS 5.4.7)**, see [tests/palm/README.md](../../tests/palm/README.md).  Not yet run on real hardware.

**4.x devices without a Graffiti area (such as the Fossil Wrist PDA)**: tap the title bar to open the menu and choose Edit → Keyboard to bring up DIME.

**AlphaSmart Dana**: dime uses the whole 560×160 screen, wide or tall, and takes the Dana's own keyboard. In a text field press the menu key and choose Edit → Keyboard. The `wTap` resource in `DimePad.rcp` declares the wide-screen support; the system centres the composing dialog itself. AlphaWord has no such menu item. Tested in emulation only (ROM 1.5).

![The main screen of dime on a Dana: typing on its own keyboard and choosing a character (PHEM64 emulator, ROM 1.5)](../../docs/images/palmos-dana-main.png)

*The main screen of dime on a Dana: typing on its own keyboard and choosing a character (PHEM64 emulator, ROM 1.5)*

![Typing into Memo Pad on a Dana with the composing dialog; the Chinese text in the memo is shown by DTRE (PHEM64 emulator)](../../docs/images/palmos-dana-memo.png)

*Typing into Memo Pad on a Dana with the composing dialog; the Chinese text in the memo is shown by DTRE (PHEM64 emulator)*

The approach for 3.5 to 4.x follows the idea of PalmIME (PIL forum, 2002–2003), which also replaced the keyboard dialog.  PalmIME states no licence, so none of its code is used here; this was written separately from the public Palm OS SDK.

**On-screen keyboard**: both DIME's main screen and the system mode dialog have a 4×12 keyboard (13 px per key, 156 px wide), so you can type without Graffiti or an external keyboard:

- **Bopomofo layout**: the key faces are bitmap glyphs (taken from BoutiqueBitmap 9×9, OFL-1.1, see NOTICE), with a small letter at the top right for the corresponding physical key (3×5 bitmap).  The standard, ETEN 26 and Hsu arrangements share this keyboard.
- **English layouts**: the button at the bottom right cycles BPMF → abc → ABC; the latter two type ASCII directly.
- **Punctuation**: ，。、？！：；； on the right; 「；」 sends the full-width character directly.
- **Candidates**: tap a candidate on the bottom line to select it.
- **Function row**: Space, Bksp, Enter, and the layout switch.
- The menu item Soft Keyboard On/Off hides it.  Details are in `docs/SOFTKBD.md`; the TRGpro hardware checklist is `docs/TRGPRO-TEST.md`.

**Memo pad**: works on every version.  Compose with Graffiti or a keyboard, copy the text to the clipboard as Big5 double bytes with Copy All in the menu, then paste it into another program.

In both ways, the composition and candidates are drawn at the bottom (with the same contents as row 26 of the DOS version), and Chinese is drawn with DimePad's own 16x16 glyphs from `DIME GLYPH`, so it is visible even on Western Palm OS.  Whether text written into another program displays correctly depends on the Chinese support of that program and system, such as GBKOS or Acer's Chinese Palm OS.

| File | Contents |
|---|---|
| `DimePad.c` | The program: databases, screen, events, menus, user phrase file |
| `pmcore.c/.h` | The pure C part:<br>• reading tables across records (`pm_read`)<br>• keyDownEvent to key codes (`pm_key`), then through `epglue.c`, `efikey.c` and `doskey.c`: six frontends share one key mapping<br>• the memo text, where Backspace never splits a double-byte character<br>• wrapping of the bottom line |
| `DimePad.rcp`, `DimePadRsc.h` | PilRC resources (English interface) |
| `Makefile`, `dime.def` | prc-tools-remix build (two code resources) |
| `palmsect.h` | Core API declarations with section attributes (generated by `tools/palmsect.py`) |
| `coremem.c` | The core segment's own `memcpy` |

## Databases

A table cannot be read whole into a Palm's memory, and each record of a PDB holds at most 64 KB.  So `tools/dtb2pdb.py` cuts each file into records of fixed size (32 KB by default, a power of 2):

- **Locating data**: the device computes the record number as "offset >> shift", avoiding the 32-bit division the 68000 lacks.
- **Across records**: one read by DIME may cross a record boundary; `pm_read` splits it.
- **Byte order**: tables are big-endian (`make palm-pdb`, `dimec.py --be`).

| Database | Type | Notes |
|---|---|---|
| `DIME PHRASE`, `DIME ASSOC` | `Dtbl` | Bopomofo phrase dictionary and associated words; loaded first, other `Dtbl` sorted by name |
| `DIME CP950` | `Dcpg` | Encoder table; the preference can be changed to 936, 932 or 949 |
| `DIME GLYPH` | `Dgly` | Bitmap glyphs sorted by Big5 code: `mkhiifont.py --epoc --native` |
| `DIME USER` | `Dusr` | User phrases, written back when the program exits |

`make palm-pdb` produces `PHRASE.PDB`, `ASSOC.PDB`, `CP950.PDB` and `GLYPH.PDB` in `build/palm/pdb/`; install them with HotSync or an emulator.

**Operation**:

- **Toggle Chinese/English**: menu Chinese/English (Graffiti command stroke then T), or tap the left of the bottom line.
- **Switch input method**: command stroke then N.
- **Add a phrase**: the Phrase menu, or command stroke then 2 to 5.
- **Select and page**: digits select candidates; page with the scroll buttons or the five-way navigator.

**Resources**: the code is about 39 KB, more than the 32 KB of a single m68k code segment, so it is split into two code resources: the frontend in code #1 and the core in code #2 ("dimecore"); see `palmsect.h` and `docs/PALM-BUILD.md`.  Dynamic memory use:

- 18 KB for the DIME context (within the 64 KB limit of a single Palm memory chunk);
- about 5 KB for the application structure;
- glyphs and tables are read from records and take no dynamic memory.

## Conversion and pasting

The Convert menu converts between Traditional and Simplified Chinese and Japanese new-style characters, and Edit → Paste pastes the clipboard; for the tables and limits see [docs/CONV.md](../../docs/CONV.md).

## Small fonts: BoutiqueBitmap 7×7 and 9×9, Cubic 11

16×16 characters take too much room on a PDA's small screen.  `tools/mkglyph.py` converts TrueType fonts whose outlines are really squares, such as BoutiqueBitmap (SIL OFL 1.1) and Cubic 11 (SIL OFL 1.1), into DIMEGLY2 bitmap font files.  The cell size is recorded in the header, and narrow ASCII is included.

| Font | Cell (wide) | ASCII width (proportional) | Big5 coverage |
|---|---|---|---|
| 7×7 | 8×8 | 2–7 | 10,009 / 13,752 |
| 9×9 | 10×11 | 4–8 | 8,102 / 13,752 |
| Cubic 11 (11×11 body) | 13×14 | 4–10 | 7,382 / 13,752 |
| 夜照飛 16 (DIMEGLY1) | 16×16 | System font | All |

**The conversion is lossless**: the tool first finds the font's pixel grid (2048/256 for 7×7, 1000/100 for 9×9, giving an em of exactly 8 and 10 pixels), rasterizes in monochrome with FreeType at that size, then computes each glyph again independently by scanline filling of the outline.  The two results must match dot for dot; glyphs that are off the grid are skipped and counted.  In actual conversion every glyph of all three fonts matched.  The cell size follows the real ink: a glyph whose ink extends beyond the cell stops the conversion instead of being cut silently.  The old 9×9 cell was 10×10 and cut the top of 21 characters (for example the voicing mark of ご, the breve of Й, box-drawing lines); it is now 10×11.  ASCII is proportional: when the advance widths of the font's letters and digits differ, `mkglyph.py` adds a 96-byte width table after the header (DIMEGLY2 flags bit1, one width per character from 20h to 7Fh), drawing and wrapping advance by the table (`ep_cellw`), and conversion checks that each glyph's ink stays within its width.  All three fonts in fact have proportional ASCII: 2–7 pixels for 7×7, 4–8 for 9×9, 4–10 for Cubic (in Cubic, 「【選字】1日 2曰 3Willow Mill 123」 shrinks from 278 pixels monospaced to 194).  Add `--mono` for fixed width.  Old font files without a width table stay monospaced, and the 16×16 DIMEGLY1 is unaffected.

`make glyphs BB7=… BB9=… CUBIC11=…` produces:

- for EPOC, `DIMEGLY-9x9.BIN`, `DIMEGLY-7x7.BIN`, `DIMEGLY-11.BIN` (sorted by Unicode);
- for Palm OS, `GLYPH-9x9.PDB`, `GLYPH-7x7.PDB`, `GLYPH-11.PDB` (sorted by Big5 code; all with the database name `DIME GLYPH`).

To change fonts, replace the original glyph file with one of these.

**Limitation**: characters missing from the font are drawn as boxes; 9×9, for instance, lacks about 40% of Big5, so boxes may appear in candidate lists.

**Licence**: the fonts are OFL.  DIME ships only the conversion tools, not converted files.  If you distribute converted files, include the font's OFL.txt and do not use the font's reserved names (BoutiqueBitmap, 精品點陣體, 精品点阵体) in file names or descriptions.

## Verification

- **Host test**: `make test-palm` runs `tests/pmtest.c` and `tests/pmcheck.py`.  Tables are read from big-endian PDBs through `pm_read`; keys are limited to those a Palm has; three things are compared with the host version that was checked against DOSIME 2.3:
  - the bottom line matches cell by cell;
  - the text sent is identical;
  - the memo contents are correct.

  Results:

  - 32 KB records, 100 runs per engine, 47,552 keys in total, all identical;
  - 1 KB records (reads often span several), 30 runs each, all identical.
- **Real 68k execution**: `make test-palm-m68k` compiles the same C code to 68000 instructions with `m68k-linux-gnu-gcc -m68000` and runs it on qemu-m68k, that is, a big-endian CPU reading big-endian tables.  With 32 KB and 1 KB records it matches the host version key by key.
- **16-bit int**: the core, `doskey.c`, `efikey.c`, `epglue.c` and `pmcore.c` compile with Open Watcom 16-bit (`-wx -we`) without warnings.  This check found two signed/unsigned comparisons in `epglue.c` that only appear with a 16-bit int; they are fixed.
- **The tests can fail**: two deliberately broken versions were both detected:
  - `pm_read` not splitting at record boundaries;
  - Backspace deleting by bytes (cutting a double-byte character in half).
- **`DimePad.c`** (including system mode): syntax-checked against the Palm OS SDK 5r3 headers (`m68k-linux-gnu-gcc -fsyntax-only -Wall -Wextra`), with no errors or warnings.

## Limitations

Built with prc-tools and tested in CloudpilotEmu on the Palm Vx with 3.5.3 and other models; results are in `docs/PALM-BUILD.md`.  **Not yet run on real hardware**.  To be confirmed there:

- system mode: the resident function being called inside other programs, launching the sub-program, writing back with `FldInsert`, reinstalling after a reset;
- drawing glyphs with `BmpGetBits`;
- writing back user phrases with `DmResizeRecord`;
- Graffiti command strokes mapping to the menu.

On a 160-pixel-wide screen a row holds only 10 16x16 characters.  A 12x12 font, giving 13 per row, could be added later.
