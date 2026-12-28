<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DOSIME 3: DIME's DOS frontend

**English** | [正體中文](README.zh-TW.md)

The resident program of DOSIME 2.3 rebuilt on DIME.  The input method engine is all in `core/`; only the DOS-specific parts remain here.

<table><tr>
<td><img src="../../docs/images/dos-candidates.png" alt="Candidates on row 26" width="400"></td>
<td><img src="../../docs/images/dos-edit.png" alt="FreeDOS EDIT" width="400"></td>
</tr><tr>
<td>Candidates on row 26, FreeDOS command line</td>
<td>Typing in FreeDOS EDIT, with associated words</td>
</tr></table>

FreeDOS in QEMU, with DTRE in UTF-8 mode.

| File | Contents |
|---|---|
| `start.asm` | Interrupt entry points (INT 16h, and INT 10h in Windows mode), stack switching, XMS calls, the DOS calls and messages of load time |
| `dosres.c` | The resident adaptation layer: DIME's `read` callback (reads tables from XMS) and `can_output` callback (looks up the encoder table), conversion of UTF-32 to the display layer's encoding, the output queue, drawing row 26, unloading |
| `doskey.c` | Turns BIOS keys into DIME events, and produces the contents and colours of row 26.  Pure C, also used by the host tests |
| `dosinit.c` | The loader: command-line options, detecting the display layer, allocating XMS, attaching tables, reading and writing the user phrase file.  Discarded once resident |

## Building

```
make dos                    # needs OpenWatcom (wcc, wlink) and nasm -> build/dos/DOSIME.COM
make sources tables codepages
```

## Files needed at run time (in the same directory as DOSIME.COM)

- **`PHRASE.DTB`, `ASSOC.DTB`**: the Bopomofo phrase dictionary and the associated words.  `/N` skips them.
- **`CP950.DTB`**: the output encoder table; the file name follows the display layer's code page: `CP950`, `CP936`, `CP932`, `CP949` or `CP5773`.
  Kana, Cyrillic and similar characters use ETEN's codes, so the `DTRE950.CP` in use must have the same arrangement.
  When DTRE is loaded with `/C65001`, the output is UTF-8: no encoder table is needed, and characters outside Big5 can be typed (use the extended `PHRASE.DTB`).
- **`DIME.USR`**: the user phrase file.  `/S` and `/U` write it.
- **Tables**: give their paths as arguments, for example `DOSIME C:\BPMF\CANGJIE.DTB C:\BPMF\SIMPCJ.DTB`.  A conversion table goes after the table it belongs to, for example `HIRAGANA.DTB SKKDIC.DTB`.

## DOS windows in Windows

Chinese Windows 9x shows Big5 in a DOS window by itself, so no display layer is needed: just run `DOSIME`.  Its line goes on an extra 26th row.

- Windows 9x and the NTVDM of NT/2000/XP are detected automatically; `/W` forces it when detection fails.
- `/T`: toggle Chinese and English with Shift+Space, for when the Windows input method already takes Ctrl+Space.
- Needs XMS and an 80×25 colour text screen, and can output Big5 only.  English Windows cannot show the Chinese text.
- `tests/doswin.py` tests detection, typing, recovery after a mode switch and unloading in an emulator.  **It has not been tried in a real Windows**; a windowed NTVDM may not show row 26.

## Whole-character editing (UTF-8)

When DTRE is loaded with `/C65001`, a Han character takes three bytes, but DOS programs delete or move only one byte at a time.  DOSIME checks how many bytes the character next to the cursor has and sends Backspace, Delete, Left or Right that many times.  The command line, `COPY CON` and editors that work byte by byte can thus edit by whole characters without any change.

- **`/E0`** turns this off.  **Shift+Backspace** deletes a single byte, for cleaning up a broken character.
- A key is repeated only after the screen shows that the program really moved or deleted a single byte.  Programs that understand UTF-8 skip the whole character themselves, and menus or block deletes must not touch neighbouring characters; DOSIME stops as soon as it sees this.
- In a long line that scrolls sideways, Left, Right and Delete still work by characters.  Only Backspace at the left edge of the window, where the previous character has scrolled out of view, removes one byte at a time; press it until the whole character is gone, or press Left first to bring the character into view.
- Not covered: Ctrl+Left and Ctrl+Right, Up and Down, overwrite mode, and programs that do not update the BIOS cursor position.  Double-byte code pages such as Big5 are left as they are, because many Chinese programs handle this themselves.
- FreeDOS EDIT 0.7d uses bytes AEh and AFh as its own colour codes, so characters whose UTF-8 contains them (「是」, for example) are shown wrongly in it, along with the text typed after them on that line.  The saved file is correct.
- Command lines longer than one row need DTRE alpha 3 or later; older versions shift characters that wrap onto the next row.

`tests/dosedit.py` drives simulated editors (byte-wise or UTF-8 aware, redrawing only when idle, scrolling sideways, deleting blocks) with random operations and compares every step with the correct result.
Tested on FreeDOS in QEMU (2026-12-25, with DTRE): `COMMAND.COM` (including command history and line wrapping); FreeDOS EDIT 0.7d, where 8 files were edited at random and saved with byte-exact contents, plus scrolling long lines, selection, cut and paste, and rapid key presses.  EDIT was built from source with Open Watcom.
MS-DOS, its EDIT and other editors are untested.

## Differences from DOSIME 2.3

- **Table format**: only DIME's format (`.DTB`), with values stored as UTF-16.  Compile it from the source data with `make tables`; the old `.DIC`, `.ASC` and `.TAB` files cannot be used.
- **Two restrictions removed**:
  - Tables no longer have to use the same encoding as the display layer, and Bopomofo no longer requires a Big5 display layer.  A character that cannot be shown is printed as `?`; a Korean syllable that cannot be shown is split into its letters, decided the same way as before.
  - The Mozc table can be loaded together with Bopomofo.  The two used to share a buffer; the scratch areas are now a union and no longer clash.
- **User phrase API**: the resident API `BX='S?'` became `BX='R?'` and reads at most 128 bytes per call (CX carries the offset).
- **Resident memory depends on the engines loaded**: the context sits at the end of the resident area, and only the part reported by `dime_mem_used()` is kept, so engines that are not loaded take no memory.

| Engines loaded | DOSIME 3 | DOSIME 2.3 |
|---|---|---|
| Bopomofo (+ associated words, + Cangjie and other tables) | 42,720 | 28,016 |
| Tables only (/N: Cangjie, Wubi, Pinyin, kana, SKK, Korean, Han-Nom) | 32,128 | 28,016 |
| Hiragana + Mozc | 40,448 | 28,016 |

  Sizes are in bytes; DOSIME 2.3 is the same size whatever it loads.  The extra comes from:
  - the user phrase table and candidates now being stored as UTF-32, about 3 KB more than Big5;
  - code growing from about 13 KB to 21.8 KB, mostly 32-bit shifts needed by the more general design.
- **Interrupt stack**: reduced from 1,536 to 1,280 bytes.  `tests/difftest.py --dos3` measures the actual use; the deepest among the engines is 626 bytes.

## Verification

```
make test-dos               # needs pip install unicorn
```

- **Differential test**: `tests/difftest.py --dos3` runs DOSIME 3 in an emulator (`tests/pcemu`), feeds it the key sequences in `tests/golden/`, compares row 26 after every key with that recorded from DOSIME 2.3, and finally compares the text received by the program.  It covers nine combinations: Bopomofo, Cangjie, Wubi, Pinyin, kana, SKK, Mozc, Korean and Han-Nom.
  - After loading, the memory that was not kept is filled with CCh, so results differ if the resident program uses it.
  - The interrupt stack is filled with A5h beforehand to measure how deep it is used.
- **Life-cycle test**: `tests/dos3life.py` tests learning, saving with `/S`, unloading with `/U`, reloading, and the `/W` Windows mode.

All of the above ran in emulators only; nothing has been tested on real hardware.

### With DTRE (2026-12-25)

On FreeDOS booted in QEMU, displayed by DTRE.COM: typing, candidate selection, associated words, loading high (JEMMEX, HimemX + JEMM386) and unloading all work with Big5, UTF-8 (including 「堃」, saved and read back correctly) and Han-Nom (`/N HANNOM.DTB`).
`tests/difftest.py --dos3 --utf8` tests UTF-8 output in an emulator with fixed key sequences for 10 input methods; row 26 and the text sent match the host version, and no encoder table is needed.
In UTF-8 mode row 26 cannot show characters outside the BMP (some Nom characters, for example): the cell shows 「?」, but the character sent is correct.
In UTF-8 mode a full-width character on row 26 takes two cells holding the high and low bytes of its UTF-16 code, with attribute bit 7 set (DTRE's convention).  The output queue was enlarged to 128 bytes.
