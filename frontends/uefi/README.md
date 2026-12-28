<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# UEFIME: DIME's UEFI frontend

**English** | [正體中文](README.zh-TW.md)

UEFIME is a UEFI boot service driver.  Once loaded in the UEFI Shell with `load`, it stays resident, and the Shell and other programs read composed Chinese, Japanese and Korean text (UCS-2) from ConIn.  The composition line and candidates are drawn on the last row of the screen.

<table><tr>
<td><img src="../../docs/images/uefi-candidates.png" alt="Choosing a candidate" width="400"></td>
<td><img src="../../docs/images/uefi-echo.png" alt="Output of echo" width="400"></td>
</tr><tr>
<td>Choosing a candidate</td>
<td>The Shell receives Chinese</td>
</tr></table>

UEFI Shell in QEMU with OVMF, with DTRE loaded.

| File | Contents |
|---|---|
| `uefime.c` | The driver: hooking ConIn, reading tables and the user phrase file, registering the HII font, drawing the composition line |
| `efikey.c` | Turns EFI keys (ScanCode, UnicodeChar, KeyShiftState) into BIOS form and passes them to `frontends/dos/doskey.c`.  The key mapping is therefore the same code as the DOS version, which has been compared with DOSIME 2.3 |
| `efi.h` | Minimal UEFI definitions written from the specification; EDK2 is not needed |
| `dtre_console.h` | The protocol offered by DTRE (taken from DTRE) |
| `tk.c` | Test program used by `tests/uefitest.py` |

## Building

```
make uefi                       # clang + lld-link -> build/uefi/UEFIME.EFI (about 39 KB)
make sources-all uefi-font      # -> build/uefi/FONT.HPK (20,451 wide glyphs, about 880 KB)
```

## Usage

Put these files in one directory (for example `\EFI\DIME\`), then run `load \EFI\DIME\UEFIME.EFI` in the Shell:

- **`UEFIME.EFI`**: the driver.
- **`PHRASE.DTB`, `ASSOC.DTB`**: the Bopomofo phrase dictionary and associated words, produced by `make tables` or `tools/dimec.py`.  UEFI does not need `--charset`, so full Unicode tables can be used.
- **`FONT.HPK`**: the HII font.  Without it most firmware consoles cannot draw Chinese, Japanese or Korean.
- **`UEFIME.CFG`**: optional, one setting per line:
  - `/N`: do not load Bopomofo;
  - `/A`: select candidates with asdfghjkl;
  - `/T`: toggle Chinese and English with Shift+Space;
  - any other line is a table file name, attached in order, for example `CANGJIE.DTB`, or `HIRAGANA.DTB` followed by `SKKDIC.DTB`.
- **`DIME.USR`**: the user phrase file.  It is written automatically when a new phrase is learned, and once more on unload (the Shell's `unload`).

The keys are the same as in the DOS version.  Some consoles (serial terminals, for example) cannot send Ctrl+Space, so there are two extra keys: F12 toggles Chinese and English, F11 switches input methods.

## Implementation notes

- **ConIn is hooked in place**: instead of replacing the `gST->ConIn` pointer, the driver changes the function pointers and `WaitForKey` inside the console's ConIn protocol.  The Shell restores `gST->ConIn` to the value it remembers after every command, so swapping the pointer alone would stop working as soon as `load` returned.
- **Key source**: raw keys are read from SimpleTextInputEx on ConsoleInHandle to get the Ctrl/Alt state; without the Ex protocol, Shift is inferred from the character.
- **Wide characters**: WIDE_CHAR (FFF1h) is output before a wide character so that the console gives it two cells.

## Known limitations

The first and third apply only without DTRE.  If DTRE is loaded first (`load DTRE.EFI`) and then UEFIME, the command line does not overlap, the composition line has a row of its own and `FONT.HPK` is not needed.
`python3 tests/uefidemo.py --dtre <directory with DTRE.EFI and DTRE16.DFB>` takes screenshots in QEMU to confirm this.

- **Overlap on the Shell command line**: the Shell's line editor outputs one character at a time without switching to wide characters, so Chinese overlaps there.  The command that is sent and its output are correct, for example `echo` prints the right characters.  This is the Shell's behaviour and the input method cannot handle it for the Shell.
- **BMP only**: UCS-2 cannot send characters outside the BMP, such as Han-Nom characters in planes 2 and 3; U+FFFD is sent for them.
- **The composition line can scroll away**: it is drawn on the last row, scrolls up with the screen and is redrawn only at the next key.

## Verification

- **End-to-end differential test**: `tests/uefitest.py` runs in QEMU + OVMF, loads a test build of the driver with the Shell's `load`, and sends real PS/2 keys through QMP.  The driver records each raw EFI key and the composition line that follows; the host version replays those keys with the same code and compares the line and the text received by the program key by key.  All 16 runs of four combinations (Bopomofo, Cangjie + Simplex with language toggling and method switching, Korean + Hanja, kana + SKK) match.
- **Screenshot demo**: `tests/uefidemo.py` types `echo 我是台灣人臺灣` in the Shell and takes screenshots.

All of this was tested on QEMU only, not on the firmware of a real machine.
