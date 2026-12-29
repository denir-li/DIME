<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Palm OS: building dime.prc, and reference notes

**English** | [正體中文](PALM-BUILD.zh-TW.md)

## Tool chain

Built from source on Linux (tested 2026-12-18 with Ubuntu's gcc):

| Tool | Source | How to build |
|---|---|---|
| m68k-palmos-gcc 2.95.3, binutils, multigen, build-prc | prc-tools-remix | `configure --enable-targets=m68k-palmos --enable-languages=c`, `make -j1 MAKEINFO=true` (`-j2` gets stuck in libc's `mown-gp` directory); `make install` fails only at the documentation step, and `build-prc`, `multigen` and others can be copied from `build/tools/` |
| PilRC | jichu4n/pilrc | Simply `gcc -fcommon -DSIZEOF_INT=4 -DSIZEOF_LONG=8 -DSIZEOF_CHAR_P=8 *.c`; without the three definitions `CbEmitStruct` fails an assertion on 64-bit hosts |
| Palm OS SDK 5r3 | jichu4n/palm-os-sdk | `palmdev-prep <palmdev directory>` |

After that, `make palm` (or `make -C frontends/palmos`) produces `dime.prc` (about 40 KB).

## Two code resources

Relative jumps on the m68k reach only ±32 KB, and dime is about 39 KB (`-Os`: frontend 17 KB, core 22 KB), so it is split in two:

- **The core source is unchanged**: before linking, `objcopy --rename-section .text=dimecore` moves the core's object files as a whole into the second segment.  Calls inside the core are relative jumps within the same segment and stay correct.
- **The frontend sees declarations with attributes**: `palmsect.h` (generated from `dime.h` by `tools/palmsect.py`) redeclares every public function as `__attribute__((section("dimecore")))`, and every frontend .c is compiled with `-include palmsect.h`.  GCC then emits cross-segment calls that take "segment address from the A5 globals + offset".  A call without this declaration would jump into the wrong segment, so this was checked: the frontend's relocations to the core contain no `DISP16`, and all the core's relocations point to the core itself.
- **memcpy**: GCC calls `memcpy` automatically when copying structures, but libc's copy is in the main segment, out of the core's reach.  The core's `memcpy` is therefore renamed `dime_core_memcpy` and supplied by `coremem.c` (also in the core segment).  The core has no other external dependency (no `__mulsi3` and the like; 32-bit multiplication uses `dime_mul32x16`).
- **No cross-segment calls without globals**: the resident function of system mode (`KbdStub`, `ActiveField`), `SysModeInstall` at reset and `PilotMain` are all in the main segment, and the compiled result was checked to confirm that they do not use A5; the core is called only in a normal launch or a sub-launch with new globals.
- **Global data**: 12 bytes of `.data` (the table of layout name pointers for the menu) and 8 bytes of `.bss` (multigen's two segment pointers), used only when globals exist.

If the core grows, each segment still has a limit of 32 KB; beyond that, the core can be split further (one segment per engine).

## What the three ROMs were for

| Model | Palm OS | Screen | Status |
|---|---|---|---|
| HandEra 330 | 3.5 | 240×320 (HandEra's own VGA extension) | Works; the screen currently uses a 160×160 area |
| TRGpro | 3.5.x (the ROM has 3.5.0 plus the 3.5.2 update; the author's device runs 3.5.3) | 160×160 | The target; tested on an emulated TRGpro (Cloudpilot needs added hardware definitions, see below), not yet on real hardware |
| AlphaSmart Dana | 4.x | 560×160, full keyboard | Works on the whole screen, wide or tall: the `'wTap' 1000` resource (value 1) declares wide-screen support, and `WinGetDisplayExtent` gives the width |

## Notes on reference projects (ideas only, no code used)

| Project | Licence | Ideas worth borrowing |
|---|---|---|
| PocketIME (two copies, osfans and CocoaBob) | **No licence statement** (only the copyright line of the Palm SDK sample), so treated as all rights reserved | How a system input method works on Palm OS 5: register for the `sysNotifyEventDequeuedEvent` notification to intercept keys, show the composition window as a DA (Desk Accessory) or pop-up form, write back to the current field with `FldInsert`; it also has a form for user phrases.  A possible alternative for our system mode on OS 5 (which cannot patch system traps).  It is built with CodeWarrior (`.mcp`), with 9,600 lines in one file |
| DanCE (Dana's Chinese Editor) | **GPLv2** (derived from SiEd-Dana) | Its code cannot go into dime, which is Apache-2.0 / BSD-2-Clause-Patent.  Ideas: the `'wTap'` resource gives a width of 560, and the form's window is set to the whole screen with `WinGetDisplayExtent` when opened (a comment says POSE may not report the Dana's width, so it goes straight to 560); composition and status lines share the bottom, with 「中／EN」 at the far right, where dime has its 【祐】 mark; fonts are in PDBs; the Dana SDK headers (`include/dana/`, copyright AlphaSmart) |

## Emulator tests

CloudpilotEmu (native) with a HandEra 330 ROM; steps and screenshots are in [tests/palm/README.md](../tests/palm/README.md).  `stack=6144` (dime.def).
A crash found and fixed: passing NULL to `BmpGetDimensions` (OS 3.5 does not accept it).

## Requirements

**Palm OS 3.5 or later only.**  The author's only working Palm OS device is a TRGpro on dry cells (Palm OS 3.5.3), so environments below 3.5 are neither considered nor tested (the version threshold will not be lowered, nor `BmpCreate` / `BmpGetBits` rewritten for 3.0–3.3).  The program checks the ROM version at the start and, below 3.5, shows RomAlert and exits.

## The TRGpro ROM (TRG-ROMtest1.ROM)

- This file is identical to the earlier Handera-TRGpro.rom (MD5 5c10ee39569acf0c49921aeb61d16f40, 2,389,428 bytes).
- Contents: the System database v. 3.5.0 plus "Update 3.5.2" (v. 3.5.2), and TRG databases such as CFPro, CFBackup and BigHAL.  So it is a Palm OS 3.5 and meets the requirement.  The 3.5.3 of the author's device cannot be seen in this ROM (it may be an update installed on the device).
- Emulation: CloudpilotEmu has its TRGpro definition turned off (`#if 0 // CSTODO` in the source).  Booted as `HandEra330`, this ROM fails an assertion in `EmSPISlaveADS784x` (the digitizer); after locally changing that assertion to return 0x0FFF it no longer crashes, but the screen stays black; `HandEra330c` reports "deviceId not supported by ROM".  So **the TRGpro was not emulated successfully at that time** (it boots now that hardware definitions have been added, see DTRE's `docs/palm-emulator.md`), and the 160×160 layout was covered only indirectly by the 160×160 area of the HandEra 330, to be confirmed on a real device.

## Screen size and the launcher

**dime is not in the launcher's Main category**: this is not a fault.  Newly installed programs are Unfiled and the launcher shows Main by default; choose **All** (or Unfiled) in the category menu at the top right (confirmed on HandEra 330 / ROM 3.5.2).  The Category menu can also move dime to Main.
Icons were added too: `icon.bmp` (32x22) and `smallicon.bmp` (15x9), compiled into dime.prc by `ICON` / `SMALLICON` in `DimePad.rcp` (tAIB 1000, 1001); without them the launcher shows a default icon.

**Screen size**: `AppStart` gets the real size with `WinGetDisplayExtent`, and the width of the main screen and the position of the bottom line follow it (keyboard centred, memo pad and bottom line at full width).  On screens larger than 160x160 the form is stretched with `WinSetBounds`, and the 160x160 dialog of system mode is centred.  Devices with 160x160 (TRGpro and ordinary Palms) never take this path and behave as before (confirmed on an emulated HandEra 330).

- **Dana (560x160)**: works since 0.95, wide or tall, tested with ROM 1.5 in PHEM64 and DANA-emu (CloudpilotEmu has no Dana).  Not yet tested on a real one.
- **240x320 of the HandEra 330**: in compatibility mode HandEra enlarges a 160x160 screen and `WinGetDisplayExtent` still reports 160x160, so it remains 160x160.  Using the full native resolution needs TRG's own VGA API (the HandEra SDK), which is not at hand, so it was not done; this does not affect the TRGpro (160x160 anyway).

## The Palm Vx 3.5.3 + GBKOS ROM (vx-gbkos.rom)

A ROM modified by its user: Palm Vx v3.5.3 with GBKOS and PalmIME built in.  CloudpilotEmu boots it with `--device-id PalmVx` (tap three times to calibrate the digitizer first).

- In the GBKOS program tick Enable GBKOS and set Char Set to Chinese Big5 (dime outputs CP950 / Big5 by default).
- On dime's main screen type ㄊㄞˊ on the on-screen keyboard, tap the candidate 「台」, press Enter, choose Copy All and paste into Last name in Address Book: **the field shows 「台」** (tests/palm/palm-vx-gbkos-big5-paste.png).  The Big5 bytes from dime display correctly under GBKOS.
- The main screen and on-screen keyboard are fine on the Vx at 160x160 (tests/palm/palm-vx-gbkos-dime-main.png).

### Solved: the system mode crash and three related faults

The causes were found with a CloudpilotEmu that prints call stack traces (2026-12-24, patch supplied by the DTRE project):

- **`Line:4450, Invalid chunk ptr`**: `FldInsert` before the end of the sub-launch turned the caret on, and the system saved the pixels under it in memory belonging to the sub-launch.  That memory is reclaimed as soon as the sub-launch ends, and the next blink (`InsPtCheckBlink` → `WinRestoreBits`) crashed.  It had nothing to do with the buttons, with whether anything was typed, or with GBKOS.
- **`Line:4359, Free handle`**: `FldInsert` on an empty field allocates its text block, which is likewise reclaimed when allocated in a sub-launch.
- Fix for both: the sub-launch only hands back the text and `KbdStub` inserts it in the original program; the caret is turned off before the dialog opens.
- **dime did not appear in Address Book, Date Book and To Do List**: their focus is in a table, so `ActiveField` must use `TblGetCurrentField`.
- **ABC did nothing**: right after the dialog closes the original form is not the active window yet, and the system keyboard only beeps.  Now a keyboard key is queued and the next event opens it.
- **The dialog was too far right on the HandEra 330 (Palm OS 4.1)**: that version still reports a width of 240 in magnified mode, so it was centred as if on a large screen.  It is now centred only in 1:1 mode (`OneToOne`).
- Verified (emulators): built-in programs and Find on Palm Vx 3.5.3 and 4.1, m515 4.1, TRGpro, HandEra 330 3.5.2 and 4.1; dynamic memory unchanged after 50 dialogs in a row; reinstalled automatically after a soft reset; also fine with GBKOS on.  **Not yet tested on real hardware.**
- Separately compared with an unmodified CloudpilotEmu and vx-gbkos.rom (GBKOS not enabled): 0.62 gives `Line:4450` on an empty Done in the Look Up field of Address Book; 0.63 is fine.  With 0.63, typing 「台灣」 twice in Last name of a new contact gives the right contents (A5 78 C6 57); ABC opens the system keyboard; 20 open/close cycles show nothing unusual; it is reinstalled after a soft reset.  The compiled result confirms that `KbdStub` and `ActiveField` use neither A5 nor cross-segment calls.

### UTF-8 output

DTRE publishes the current encoding in the Feature `('DTRE', 3)` (0 = Big5, 1 = UTF-8).  dime reads it each time it starts or opens the system mode dialog (`Utf8Wanted`): if it is 1, dime outputs UTF-8 and the title shows "dime (UTF-8)"; without DTRE it keeps the Big5 of the encoder table, compatible with GBKOS.

- The memo pad now stores UTF-16, converted to UTF-8 by `pm_pad_bytes` when pasting or handing text back; glyphs are still sorted by Big5 and looked up through the encoder table when drawing (`Native`).
- Verified (emulators): TRGpro, m515, HandEra 330 4.1 and others; exported MemoDB and AddressDB contain 「台灣」 as `E5 8F B0 E7 81 A3`.

### Characters beyond Big5

- **Dictionary**: `tools/extphrase.py` adds single characters to PHRASE.DTB (`tools/extra.txt`, 5,561 characters: Han characters missing from Big5 in the Table of General Standard Chinese Characters, GB 2312, HKSCS and JIS X 0208), of which 5,472 have readings.
  `python3 tools/extphrase.py PHRASE.DTB -o PHRASEX.DTB --be --chars tools/extra.txt --map STCharacters.txt --rmap JPVariants.txt`
  (needs pypinyin; the character tables come from OpenCC).  Simplified and new-style characters take the readings of their traditional forms.
  Use OpenCC 1.2.0 or earlier (for example the tag `ver.1.1.9`): later versions no longer have `JPVariants.txt`.
- **Glyphs**: DTRE's `tools/mkfonts.py --ext` produces `DIMEGLY.BIN` sorted by Unicode; wrap it in a PDB with `dtb2pdb.py --name "DIME GLYPH"`.  The frontend tells the order from the first code, so old files sorted by Big5 still work.
- **Candidate limit**: the Palm Makefile sets `DIME_MAX_CAND=200` (the busiest syllable, ㄧˋ, has 181 characters); other platforms must raise it too when using the extended dictionary.
- **Filtering**: header +38 of the dictionary records the score threshold of the extra characters, and the core calls `can_output` only for those, so the original dictionary costs nothing more.  With Big5 output the conversion results are identical to the original dictionary (random comparison, 4,000 keys x 30 runs).
- **Speed**: dictionary records are now locked on first use and unlocked on closing.  On an emulated TRGpro (16 MHz) the candidate list of ㄧˋ opens in about 0.7 s; locking anew for every read took 2 to 3 s.

### Checks after merging, and one more fix (0.67)

- **Only one table was loaded** (a fault from before 0.64): `AttachTables` searched with `onlyLatestVers = true`, so the system returned a single database.  With PHRASE installed after ASSOC this gave "No dime tables found"; the other way round, associated words, Cangjie and other tables were not loaded.  It is now `false`, and installation order no longer matters.
- The extended dictionary was regenerated and checked: +5,472 characters, 181 in the busiest syllable; with Big5 output, 30 runs totalling 120,033 keys match the original dictionary.
- Emulator (Palm Vx 3.5.3): Big5 candidates contain nothing outside Big5, and UTF-8 adds 「国、掴、帼」 and others; system mode stores `A5 78 C6 57 …` (Big5) and `E5 8F B0 E7 81 A3 …`, `E6 8E B4` (UTF-8, 掴) in Address Book; 12 open/close cycles are fine.  UTF-8 was simulated with a small program that only sets Feature `('DTRE', 3)`, without DTRE itself.

### Tapping associated words, and a retest with DTRE itself (after 0.67)

- **Tapping an associated word typed Bopomofo**: associated words are picked with Shift + the selection key, but `SoftTap` sent the digit without Shift, so tapping 「1流」 typed ㄅ.  It went unnoticed because the associated-word table had never been loaded.  `EP_SHIFT` is now added while associated words are shown.
- Emulators (DTRE itself + extended dictionary, UTF-8 and Big5): on Palm Vx 3.5.3 and 4.1, m515 4.1, TRGpro, HandEra 330 3.5.2 and 4.1, typing 「台灣」 in the memo pad and Address Book and tapping associated words twice gives 「台灣流行」; selection, writing back and Find all work, with PHRASE and ASSOC installed in either order.  **Not yet tested on real hardware.**

### Tapping with the on-screen keyboard off

- With `prefs.nokb`, `SoftTap` returned at once and candidates and associated words on the bottom line could not be tapped.  Taps on the bottom line are now handled before checking whether the keyboard is shown.
