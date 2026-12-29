<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Palm OS tests in CloudpilotEmu

**English** | [正體中文](README.zh-TW.md)

HandEra 330 (ROM 3.5.2, 240x320), with `dime.prc` and the CP950 / GLYPH / PHRASE / ASSOC PDBs installed:

| Screenshot | What it shows |
|---|---|
| palm-h330-start.png | Startup: 【注音】 (Bopomofo) on the bottom bar |
| palm-h330-bopomofo.png | Standard Bopomofo keys `w96j0` + Space → candidate 「台灣」 |
| palm-h330-mark.png | After the "Right Mark" menu, 【祐】 appears at the right end of the bottom bar; 「台灣」 has been written into the memo |
| palm-h330-eten26.png | "Bopomofo Layout" menu: Standard → ETEN 26-key |

## On-screen keyboard: typing

| Screenshot | What it shows |
|---|---|
| palm-h330-softkb.png | Main screen: 4×11 Bopomofo keyboard, Space / Bksp / Enter / CH/EN, 【注音】 at the bottom |
| palm-h330-softkb-typing.png | ㄊ ㄞ ˊ ㄨ ㄢ tapped with xdotool, then Space: candidate 「台灣」 |
| palm-h330-softkb-eten26-mark.png | The same keys under the ETEN 26-key layout give the same result; left: candidates, right: after Enter the memo reads 「台灣 台灣」; 【祐】 at the right end of the bottom bar |

## On-screen keyboard: associated phrases, layers and system mode

| Screenshot | What it shows |
|---|---|
| palm-h330-softkb-s2-candidate.png | After tapping candidate 「台」, associated phrases follow on the bottom bar |
| palm-h330-softkb-s2-layers.png | Left: abc; middle: ABC; right: back to BPMF and tapping （？！ (（） has since become ：；, see the next one) |
| palm-h330-softkb-punct-colon-semicolon.png | The punctuation on the right is now ，。、？！：；; the result of tapping ：；！ |
| palm-h330-sysmode-dialog.png | System mode: tapping the keyboard button in Memo Pad opens the full-screen dime dialog |
| palm-h330-sysmode-memo-big5.png | After Done, the memo receives Big5 A5 78 (shown as 「¥x」 by the English ROM) |

Not verified at that time: the real 160×160 layout, actual typing with `/K2` (Hsu), [祐] (the ASCII mark), the 示右 fallback, TRGpro (not yet bootable in the emulator), and real hardware.  An emulated TRGpro has been tested since (see [docs/PALM-BUILD.md](../../docs/PALM-BUILD.md)); a real TRGpro is still untested.

## The crash found

`BmpGetDimensions(bmp, 0, 0, &rowBytes)`: OS 3.5.2 does not accept NULL pointers (Fatal Exception).
The code now computes the 1 bpp row size itself, `((w+15)/16)*2`. Before passing NULL to any other Palm API call, try it on ROM 3.5 first.

## System mode on Palm OS 5 (0.87, 2026-12-26)

No OS 5 ROM was available during development, so `hvch.c` first made 3.5 send `sysNotifyVirtualCharHandlingEvent` before handling a virtual character,
together with a dime built by `make -C frontends/palmos EXTRA=-DDIME_TEST_NOTIFY` (which takes the notification path on 3.5 too).

| Item | Result |
|---|---|
| Vx 3.5.3: tap abc to open the dialog, type 「台灣」, Done writes it into Address Book (A5 78 C6 57) | Pass |
| Vx 3.5.3: Cancel; ABC opens the system keyboard instead; turning system mode off restores the system keyboard | Pass |
| Vx 3.5.3: the notification data is little-endian (`-DSWAP`) | Pass |
| HandEra 330 3.52: reinstalls itself after a soft reset; dialog called up in Memo Pad | Pass |
| Release build (replaces the system call) on Vx 3.5.3 | Pass |

A dialog opened directly inside the broadcast gets no pen events on 3.5, so it is opened after the broadcast ends.

### Release build on a Tungsten E2 (Palm OS 5.4.7, cp-uarm)

| Item | Result |
|---|---|
| DimePad: typing, associated phrases, Traditional→Simplified, Simplified→Traditional, Copy All, Paste | Pass |
| Contacts, Memos: tap abc, type 「台灣」, Done writes it back to the field; open again and continue typing | Pass |
| Cancel; ABC opens the system keyboard instead; tapping 123 then ABC opens the numeric keyboard | Pass |
| Pressing Home while the dialog is open | Pass |
| Reinstalls itself after a soft reset; turning system mode off restores the system keyboard | Pass |
| Edit → Keyboard | Opens the system keyboard (known limitation) |

### Release build on a Fossil Wrist PDA (Palm OS 4.1.2)

CloudpilotEmu does not have this model; the test used emulation added for it (SuperVZ, 8 MB of RAM on chip select B,
an external LCD controller at 0x04000000, buttons on port D). Typing in DimePad, calling up dime from Edit → Keyboard in Memo Pad, writing back to the field,
ABC and reinstalling after a soft reset all passed. The rocker and other buttons and the battery reading were not checked.
