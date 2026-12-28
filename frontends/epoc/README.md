<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME's EPOC frontend (FEP)

**English** | [正體中文](README.zh-TW.md)

The input method of EPOC is the FEP (Front End Processor).  This frontend targets EPOC Release 5 machines: the Psion Series 5mx and Revo, and the Oregon Scientific OsariS.  It builds real ARM executables with the [ER5 C++ SDK for Linux](https://github.com/static-void/psion_cpp_sdk_linux).

<table><tr>
<td><img src="../../docs/images/epoc-composing.png" alt="Composing" width="420"></td>
<td><img src="../../docs/images/epoc-candidates.png" alt="Candidates" width="420"></td>
</tr><tr>
<td>DIME.FEP composing in Word</td>
<td>Text in the document, and candidates for the next word</td>
</tr></table>

Emulated Psion Series 5mx; DTREON shows the Chinese text in the document.

| File | Contents |
|---|---|
| `DimeFep.cpp` | The `CCoeFep` subclass: the key-receiving control, sending text, inline composition, the bottom line window, and the DLL exports (ordinal 1 `NewFepL`, 2 `SynchronouslyExecuteSettingsDialogL`) |
| `DimeSet.cpp` | `DIMESET.EXE`: makes DIME the system FEP, or cancels that with `off` |
| `epglue.c/.h` | The pure C part.  Keys are turned into EFI form and passed to `efikey.c` and `doskey.c`, so DOS, UEFI, U-Boot, Haiku, EPOC and Palm OS share one key mapping.  Also handles output encoding, composition events and glyph lookup |
| `dimefep.mmp`, `dimeset.mmp`, `bmarm/dimefep.def` | ER5 makmake project files and export table |
| `DimePop.cpp`, `DimeJoin.cpp` | `DIMEPOP.EXE` (pop-up input window for machines without FEP), `DIMEJOIN.EXE` (joins files transferred in pieces) |
| `build.sh`, `dime.pkg`, `DIME.CFG` | Build script, SIS package definition, default settings |

## How the ER5 FEP works

Compiled from the ER5 C++ SDK and actual testing.  The FEP API of ER5 differs greatly from that of later Symbian releases, so the Symbian documentation cannot be followed.

- **Loading**: the `CCoeEnv` of every program loads its own copy of the FEP, so each program has its own DIME instance.  The file name is kept in stream `0x10001482` of the system settings (`CDictionaryFileStore::SystemL`).  The DLL goes in `\System\Fep\`, with UIDs `10000079 / 10001189` (`KUidFepDll8`, the narrow version).  Cone calls `NewFepL(const CCoeFepParameters&, const TDesC&)` through `Lookup(1)`.
- **When it is loaded**: a program reads the setting once at start, and again only on receiving the broadcast `0x10001566` (`CCoeFepTracker`).  Built-in programs are all pre-started within about 30 seconds of boot, and tapping an icon only brings them to the foreground; writing the setting without broadcasting therefore leaves Word and others without the FEP (DIMESET before 0.56 did this).
- **Foreground and focus**: `NotifyOfGainingForeground` and `NotifyOfLosingForeground` of `CCoeFep` are only for programs that run no active scheduler; ordinary programs never call them, so register an `MCoeForegroundObserver` yourself.  Commit the composition there when leaving the foreground: afterwards Cone first clears the focused input field and only then notifies `MCoeFocusObserver`, at which point only key events can be sent, and the editor discards UTF-8 bytes such as 81 and 8F.
- **Bottom line**: each program that loads the FEP has one, all at the same level, so only the foreground program shows it and raises it to the top.
- **Receiving keys**: the FEP places a control with priority `ECoeStackPriorityFep` on the program's control stack.  `CCoeFep::OfferKeyEventL(MCharacterQueue&, …)`, for programs such as OPL, is also implemented.
- **Sending**:
  - when the editor supports FEP (`CCoeEnv::FocusedFepAwareItem()`), text is inserted directly by inline editing;
  - when there is a character queue (`CharacterQueue()`), it is used;
  - otherwise `CCoeEnv::SimulateKeyEventL`.  This call is synchronous and the simulated key comes back to our control, so a flag blocks it.

  Non-character keys of ER5 start at 0x1000, so 80h–FFh can be sent as ordinary characters; a double-byte character is sent as two codes.
- **Inline**: uses Start, Update, Commit and Cancel of `MFepItemSupportingFepInlineEditing`, with the format given by `MFepGetterOfFormatOfFepInlineText`.  The composition is underlined and the segment being converted is bold.

**Why the bottom line is the default**: ER5 is the narrow version and the system has no Chinese font, so composition and candidates are drawn at the bottom of the screen by default, matching row 26 of the DOS version cell for cell, with Chinese drawn from the glyphs in `DIMEGLY.BIN`.  The text sent is converted to Big5 or another double-byte encoding with the encoder table.  `/I` switches to inline composition, for systems that have a Chinese font installed.

## Building

```
. /path/to/er5sdk/start_epoc_sdk.sh
make sources-all && make epoc
```

The output is in `build/epoc/dist/`: `DIME.FEP` (about 50 KB), `DIMESET.EXE`, tables, encoder table, glyphs, and the packaged `dime.sis`.  ER5's makmake requires the project to be under `$EPOCROOT`; `build.sh` creates `$EPOCROOT/dime` with symbolic links back to this repository.

**Note**: on Ubuntu, `gcc-multilib`, needed to build the SDK, and `gcc-m68k-linux-gnu` (for the Palm OS 68k tests) remove each other.  Once the SDK is built, `gcc-multilib` is no longer needed.

## Installation and use

1. Install `dime.sis`: the tables, encoder table, glyphs and `DIME.CFG` are installed once in `\System\Fep\`, and `DIMESET.EXE`, `DIMEPOP.EXE` and `DIMEJOIN.EXE` go in `\Dime\`.  DIME.FEP and DIMEPOP share the files in `\System\Fep\`: DIMEPOP looks in its own directory first, then in `\System\Fep\` of the same drive, so there is no need to install two copies.
2. Run `DIMESET.EXE` to make DIME the system FEP.  **Do not run DIMEPOP on a machine with the FEP installed**, or the two input lines overlap.  To prevent this, DIME.FEP creates a global flag `DimeFepActive` when loaded (it disappears when all programs that loaded it are closed); DIMEPOP, on finding the flag at start, shows "DIME.FEP in use" and exits, and a DIMEPOP already in the background releases its hotkey on receiving Ctrl+Space, forwards the key to the FEP and exits.  (Verified on an emulated 5mx, 2026-12-23.)  DIMESET sends the system's "FEP changed" broadcast, so programs already open reload at once; it is also loaded automatically after a reboot.  Run `DIMESET.EXE off` to cancel.
3. On machines without a full QWERTY keyboard (the Revo has no number row), add `/K1` (ETEN 26-key) or `/K2` (Hsu) to `DIME.CFG` so that Bopomofo uses only a–z, see `docs/BOPOMOFO-LAYOUTS.md`; `/A` cannot be used then.  Both `/K1` and `/K2` were tested on an emulated Revo (2026-12-18 and 12-24), not yet on real hardware.
4. Keys:
   - toggle Chinese/English: Ctrl+Space;
   - switch input method: Ctrl+Shift+Space;
   - add a phrase: while composing, Fn (the Psion key) plus 2–8.  On the 5mx, Fn+5 and Fn+6 are `<` and `>`, used to type 「，」 and 「。」, so phrases of 5 or 6 characters cannot be added there;
   - for Bopomofo and punctuation symbols that need Shift or Fn, just press that combination.  5mx: ㄥ = Shift+, ; ㄤ = Fn+L; ㄦ = Fn+O; 「、」 = Shift+2.  The frontend looks only at the character received, not at which modifier was pressed (`ep_symbol`).
5. To show 「【祐】」 as a mark at the far right of the composition line (「【示右】」 if the character is missing), add `/M` to `DIME.CFG` (`/M2` for the half-width `[祐]`), see `docs/BAR-MARK.md`.  Both the FEP and DIMEPOP support it; DIME.CFG is read only at load time, so restart the program after changing it.  `/M` was checked on an emulated Revo.

`DIME.CFG` has the same format as UEFIME.CFG: `/N`, `/A`, `/T` and table file names, plus `/I` (inline), `/Cnnn` (encoder table), `/U` (UTF-8 output, see below) and `/Gfile` (glyph file name, default `DIMEGLY.BIN`, at most 16 characters, for example `/GCUBIC.BIN`).  The user phrase file `DIME.USR` is written back when a program loses the foreground.  Each program has its own DIME, so the last one to lose the foreground overwrites the others.

### Installing on each model

| Model | What can be used | How to get files in | Suggested glyphs |
|---|---|---|---|
| Series 5mx, Revo (ER5) | DIME.FEP (inside Word and other programs) and DIMEPOP | Install `dime.sis`; or transfer over serial (see `tests/epoc/README.md`) and copy the files to `\System\Fep\` on the machine | 640×240 screen (5mx): BoutiqueBitmap 9×9 or Cubic 11; the Revo's screen is smaller, 9×9 recommended |
| Series 5 (ER3) | DIMEPOP only (ER3 has no FEP mechanism) | As above; DIMEPOP in `\Dime\`, tables in `\System\Fep\` | 9×9 or Cubic 11 |
| OsariS (ER4) | DIMEPOP only | CF card or serial | 320×200 screen, 7×7 or 9×9 recommended (the 16×16 DIMEGLY is too big) |
| Machines with UniFEP | DIME.FEP or DIMEPOP, with `/U` | As above | As for the model |

- **Changing fonts**: put the converted font file in `\System\Fep\` (for example `CUBIC.BIN`) and add `/GCUBIC.BIN` to `DIME.CFG`; the original `DIMEGLY.BIN` need not be removed.  Convert with `mkglyph.py` 0.28 or later to get the proportional width table.
- **Large files in pieces**: when the link drops packets, a large transfer may stall halfway (an error in EPOC's link layer, see `tests/epoc/README.md`).  Cut the file with `split`, transfer the pieces and join them with `DIMEJOIN.EXE`.
- **CF cards (5mx, Series 5, OsariS)**: just put the files on the card; no transfer is needed.

## With UniFEP: `/U` for UTF-8 output

On ER5 machines with enfour UniFEP, the text in documents is **UTF-8** (BMP only).

With a `/U` line in `DIME.CFG`, DIME.FEP and DIMEPOP send UTF-8 instead; no `CPnnn.DTB` is needed and candidates are no longer limited to what Big5 has (BMP only; `?` is sent for characters beyond it, because UniFEP does not accept them).  After UniFEP's trial expires only its display function remains, and then you can type with DIME and let UniFEP display.

- Host test: the `utf8` mode of `tests/epcheck.py`, with all 8 input methods identical to the reference;
- emulated 5mx (without UniFEP): typing 「日」 in the rename dialog shows `æ—¥`, which is the UTF-8 E6 97 A5;
- **verified with UniFEP (2026-12-22)**: on an emulated Psion 618C (UniFEP built into ROM), DIME.FEP with `/U` shows 「台灣」 directly in Chinese both in the file name field and in document text, see `tests/epoc/README.md`.

## With DTRE's DTREON

`DTREON.EXE` of DTRE lets Western EPOC without UniFEP (ER3, ER4, ER5) display UTF-8 Chinese directly; use `/U` as well.  The difference is that the Eikon editors are still the originals and discard the keys 81, 8D, 8F, 90, 9D and A0 (unprintable in CP1252), which breaks characters such as 「可」「不」「、」.

DIMEPOP's solution: when the text to send contains these bytes and DTREON is running (the global semaphore `DtreOn` exists), it puts the text on the clipboard and sends Ctrl+V instead.  The user's clipboard file is renamed out of the way first and restored after pasting.  The moment pasting is done is not guessed: DIMEPOP lowers its priority below that of the original program, so when it runs again the program has already finished.  Otherwise keys are sent as usual.

Verified in emulation (2026-12-23): Word and Agenda input fields on the 5mx; Word and Agenda (input fields and main view) on the OsariS and Series 5.  「含理可、不現中」 is entirely correct, and pressing Ctrl+V after typing still pastes the original clipboard contents.

DIME.FEP (ER5) writes directly into the document by inline editing for editors that support FEP (`StartFepInlineEditL` in `EIKEDWIN.CPP`), bypassing the key filter, so it needs no clipboard.  Verified in emulation (2026-12-23): Word and Agenda input fields on the 5mx.

**Deleting a whole Han character at once** (only with DTREON running and `/U`): the editor deletes by bytes, so one character normally takes 3 presses.

| | Backspace | Shift+Del (delete forward) | ←, → | How |
| --- | --- | --- | --- | --- |
| DIME.FEP | Once | Once | Moves one character at once | Looks at the bytes next to the cursor through `MFepItemSupportingFepContextInformation` and sends the missing presses; works in both Chinese and English modes |
| DIMEPOP | Once | Still 3 times | Still 3 times | Cannot see the program's text, so it sends one press and waits for the redraw; when DTREHOOK draws a character "missing exactly the last byte" it signals the global semaphore `DtreCut2` or `DtreCut3`, and the rest is sent.  Works only while the input line is open |

Nothing extra is sent when there is a selection.  Selecting with Shift+arrows is still by bytes.  DIMEPOP's test can in theory misfire: if a line contains Latin-1 text that happens to be "E0–EF followed by 80–BF" (for example `é»`), Backspace deletes too much; such text does not display correctly under DTREON anyway.

A caution about simulating keys in a FEP: the traversal position `iKeyIndex` of `CCoeControlStack::OfferKeyL` is a member variable.  After calling `SimulateKeyEventL` inside the FEP's control, the outer loop continues from the wrong place and the original key skips a control that should receive it (a dialog, for example).  So once a key has been simulated, the original key must be simulated too and reported as consumed.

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

## Pop-up input method DIMEPOP.EXE (ER3/ER4/ER5)

`DIME.FEP` needs ER5 (the SDK marks the FEP API it uses as not available before Release 005).  `DimePop.cpp` is another frontend that uses neither the FEP framework nor Eikon or resource files, only the most basic functions of the window server:

- **Hotkey**: its own window group grabs the system-wide hotkey **Ctrl+Space** with `RWindowGroup::CaptureKey`.  On ER4 the key code of Ctrl+Space is 0, not space (measured in the emulator: `code=0 mod=a1`), so both 0 and space are grabbed.
- **Composing**: when the hotkey is pressed it remembers the foreground program and pops up the bottom line.  The contents match row 26 of the DOS version; it uses `RBackedUpWindow`, so no redraw handling is needed, and Chinese is drawn from the glyph file; 9×9 or 7×7 is recommended.
- **Sending**: the characters to send (Big5 double bytes) and the keys the input method does not use are passed to the original program as key events with `RWsSession::SendEventToWindowGroup`.
- **Closing**: pressing the hotkey again, or Esc when nothing is being composed, first sends what is being composed and then returns focus to the original program.  Ctrl+Esc ends DIMEPOP.

The tables, `DIMEGLY.BIN`, `DIME.CFG` and `DIME.USR` go in the same directory as `DIMEPOP.EXE`, for example `D:\Dime\`.

The approach follows the idea of EpocIme (Kai-Hong Chen, OPL): grab a hotkey and send keys to the original program.  The code was written separately against the ER5 SDK.

**Emulator test (OsariS on MAME, ER4)**:

1. Run `DIMEPOP.EXE` from the CF card (D:); "dime: Ctrl+Space" appears;
2. open Word and press Ctrl+Space; the bottom line 「【注音】」 appears;
3. type 5, j, 4; the composition shows 「助」;
4. press Ctrl+Space again; Word receives 「§U」, that is, Big5 `A7 55` (助) shown with a Western font.

This also shows that a program built with the ER5 SDK using only euser, efsrv, ws32 and gdi runs on ER4.  After a serial port was added to MAME, ER5 (5mx, Revo) and ER3 (Series 5) were tested too, see the test overview below.

## Han text conversion: DIMECONV.EXE

Converts between encodings, Traditional and Simplified Chinese, and Japanese new-style characters; usage is in [docs/CONV.md](../../docs/CONV.md).  Put the `.DCT` files next to the program or in `\Dime\`.

## Transferring large files in pieces: DIMEJOIN.EXE

When a large file cannot be sent over serial in one go (the 2.1 MB PHRASE.DTB, for example), cut it on the computer with `split -b 32768 -d -a 3 PHRASE.DTB PHRASE.DTB.` into `PHRASE.DTB.000`, `.001` …, transfer them to `C:\System\Fep\`, then put DIMEJOIN.EXE in the root of C:\ and run it (the System screen does not show the hidden System directory).  It processes its own directory and `\System\Fep\` of the same drive, joins the pieces back into the original files in number order, deletes the pieces and finally shows "joined N".

## Verification

- **Really compiled and linked with the ER5 tool chain**: the UIDs in the E32 header of `DIME.FEP` are `10000079 / 10001189 / 0`.  `.data` and `.bss` in the map file are both 0: there is no writable static data (a requirement for EPOC DLLs).
- **Problems fixed during compilation** (found only by really compiling with the SDK):
  - the SDK's GCC 3.0 crashes on `typedef struct x x;` in C++, so `dime.h` writes only `struct dime_ctx;` for C++;
  - the SDK builds with `-nostdinc` and has no `<stddef.h>`, so `offsetof` uses the core's own macro;
  - ER5's `CCoeControl` has only `SetExtentL`, not `SetExtent`.
- **Host test**: `make test-epoc` runs `tests/eptest.c` and `tests/epcheck.py`, comparing the C part key by key with the host version checked against DOSIME 2.3, in three modes: Unicode inline, narrow inline and narrow bar.  Eight engines, 100 runs each, 145,089 keys in total, all identical; deliberately broken versions are all detected.

## Test overview (2026-12-17)

All tested on the MAME emulator with English ROMs (they have no Chinese font, so text sent into Word or Sheet shows as Big5 bytes, for example 「日」 as 「¤é」 and 「助」 as 「§U」; the input method's own line uses DIMEGLY glyphs and shows Chinese correctly).  No testing on real hardware yet.

| Item | OsariS (ER4) | Series 5mx (ER5) | Revo (ER5) | Series 5 (ER3) |
|---|---|---|---|---|
| Getting files in | CF card, or serial + plptools (see below) | Serial + plptools | Serial + plptools | Serial + plptools |
| DIMEPOP Cangjie (a → 1日 2曰 → ¤é) | ✓ | ✓ | ✓ | ✓ |
| DIMEPOP Bopomofo (5j4 → 助 → §U) | ✓ | — | — | — |
| DIME.FEP Cangjie (Word) | Not supported (needs ER5) | ✓ | ✓ (a → 【選字】1日 2曰 → ¤é) | Not supported (needs ER5) |
| DIME.FEP Bopomofo + dictionary + associated words | Not supported | ✓ (助 → 【聯想】理、學貸款…) | — | Not supported |
| `/U` UTF-8 output (for UniFEP) | — | ✓ (E6 97 A5) | — | — |
| DIMEJOIN joining pieces | — | ✓ (joined 3) | ✓ | ✓ (after a fix; the original gave KERN-EXEC 3) |
| Small font 9×9 | — | ✓ | ✓ | ✓ |
| `/G` font file in DIME.CFG | ✓ (DIMEPOP, 7×7) | ✓ (DIME.FEP with Cubic; DIMEPOP with 7×7) | ✓ (DIME.FEP, 7×7) | ✓ (DIMEPOP, 7×7) |
| DIMEPOP sharing tables and fonts in `\System\Fep\` | ✓ | ✓ | Not applicable (Revo uses the FEP) | ✓ |
| DIME.FEP and DIMEPOP at the same time | — | ✓ gives way automatically (DIMEPOP does not start or closes, 2026-12-23) | — | — |
| Cubic 11 + proportional widths | — | ✓ (FEP candidate line, retest L3) | — | ✓ (L3) |
| Serial options at boot (BIST) | — | Both boot normally | "Factory test jig" enters BIST V1.03F | — |

The OsariS can now transfer files over serial too (serial port added to MAME, `mame-osaris-serial.patch`): DIMEPOP, CP950, CANGJIE (in 3 pieces) and DIMEGLY were sent over serial and, once joined with DIMEJOIN, DIMEPOP's line showed 【選字】1日 2曰, the same as with a CF card.  The OsariS serial port is slow (about 400–1000 cps), and the 157 KB CANGJIE.DTB stalls halfway as a single file, so it has to be split.

"—" means not yet tested, not unusable.  Transfer limit: when a single file exceeds about 190–450 KB (depending on model and speed), the Psion only receives and stops answering; send it in pieces and join with DIMEJOIN.  Restarting ncpd recovers a stall (see `tests/epoc/README.md`).

## Limitations

**Not yet run on real hardware.**  The Linux SDK builds ARM (MARM) only, not WINS.  To be confirmed on real hardware:

- `DIMESET.EXE` can be run from the System screen, and programs opened afterwards load DIME;
- position and highlighting of the bottom line;
- whether `SimulateKeyEventL` sends double-byte characters correctly to controls without FEP support;
- whether the Psion key is `EModifierFunc`.

## Characters beyond Big5

The `PHRASE.DTB` produced by `tools/extphrase.py` and the `DIMEGLY.BIN` produced by DTRE's `tools/mkfonts.py --ext` simply replace the original files; use them with `/U`.
`build.sh` sets the candidate limit to 200 (the busiest syllable has 181 characters), so `DIME.FEP` and `DIMEPOP.EXE` must be replaced too.
A character missing from the font file shows as blank among the candidates, so replace the dictionary and the font together.
Tested in emulation: 5mx (DIME.FEP, DIMEPOP), OsariS, Series 5 and Revo (DIME.FEP, DIMEPOP), where typing and selecting 「堃」 work; the first three were also tested with saving and reopening.  Not tested on real hardware.
