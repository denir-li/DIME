<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME's U-Boot frontend

**English** | [正體中文](README.zh-TW.md)

Type on the U-Boot console with Bopomofo, Cangjie and other tables, kana-to-kanji and Korean.  The console is usually a serial port, so characters are sent as UTF-8 and the composition line is drawn on the last row of the terminal with ANSI control codes.  A terminal that supports UTF-8 is required.

<table><tr>
<td><img src="../../docs/images/uboot-candidates.png" alt="Choosing a candidate" width="400"></td>
<td><img src="../../docs/images/uboot-echo.png" alt="Output of echo" width="400"></td>
</tr><tr>
<td>Choosing a candidate</td>
<td>The command line receives UTF-8</td>
</tr></table>

U-Boot sandbox in xterm.

| File | Contents |
|---|---|
| `cmd_dime.c` | The `dime` command and the `dime` stdio input device.  The device wraps the original input device, such as serial |
| `termkey.c` | Parses the bytes sent by the terminal into keys, such as xterm arrow keys, function keys and Esc-prefixed Alt keys.  The result goes to `frontends/uefi/efikey.c` and `frontends/dos/doskey.c`, so the key mapping is the same code as in the DOS and UEFI versions |
| `install.sh` | Copies DIME and this frontend into `lib/dime/` of the U-Boot sources and adds the Kconfig option `CMD_DIME` |

## Installation

```
frontends/uboot/install.sh <U-Boot source directory>
cd <U-Boot>; scripts/config --enable CMD_DIME; make olddefconfig; make
```

## Usage

```
load mmc 0:1 0x82000000 PHRASE.DTB      # any load command will do; keep that memory for DIME
dime attach 0x82000000
load mmc 0:1 0x82400000 ASSOC.DTB
dime attach 0x82400000
dime on                                 # start; wraps serial by default, or give e.g. dime on usbkbd
dime off                                # return to the original input device
dime usrsave 0x83000000; save mmc 0:1 0x83000000 DIME.USR ${filesize}    # save user phrases
```

**Keys**:

- Toggle Chinese/English: Ctrl+Space (the terminal sends NUL) or F12;
- switch input method: F11;
- Alt+digit: set the terminal to send Esc first when Alt is held.

**USB keyboard** (`dime on usbkbd`, after `usb start`):

- Toggle Chinese/English with **F12**.  U-Boot's USB keyboard driver does not send Ctrl+Space (pressing it types 「）」).
- F1–F12, PgUp and so on need `CONFIG_USB_KEYBOARD_FN_KEYS`.  Enabling `CMD_DIME` suggests it (`imply`); check an existing `.config`.
- The driver does not handle Alt, so Alt+digit (adding a phrase) does not work.
- While on, commands can only be typed on the USB keyboard; type `dime off` to return to the serial port.

**Bopomofo layout**: `dime layout std` (standard), `eten26` (ETEN 26-key) or `hsu` (Hsu); `dime attach` must come first.

**Right-end mark**: `dime mark on` (【祐】), `ascii` ([祐]) or `off`; use `dime cols <n>` if the terminal is not 80 columns wide.

**Terminal rows**: 24 by default; change with `dime rows <n>`.

**Screen and keyboard**: with DTRE's U-Boot frontend (`dtre on`), the composition line has a row of its own at the bottom of the screen, and the serial port still uses ANSI control codes.  For the keyboard use `dime on i8042-kbd` or `dime on usbkbd` (see "USB keyboard" above for limits).  `dime off` restores the original `stdin`, including when several devices were in use at once.

## Known limitations

- **Backspace leaves remnants**: U-Boot's line editor works in bytes, so Backspace on a Chinese character deletes one byte of its UTF-8, not the whole character.  The command that is sent is fine.  `0001-cmdline-utf8.patch` shipped with DTRE solves this.
- **Tables stay where they are**: they are used directly from the memory they were loaded into, without a copy, so other commands must not overwrite it.
- **Scrolling**: without DTRE the composition line is on the last row, scrolls away with the screen and is redrawn only at the next key.

## Verification

**Sandbox end-to-end test**: `tests/ubootest.py` runs the U-Boot sandbox (installed with `install.sh --test`) in a virtual terminal and types real terminal bytes.  The frontend records the raw bytes of each key and the composition line that follows; the host version replays the bytes with the same code and compares the line and what is passed to the CLI key by key.

- Bopomofo (standard, ETEN 26, Hsu), Cangjie + Simplex, Korean + Hanja and kana + SKK, 2 runs each, all identical (U-Boot 2027.01-rc5, 2026-12-25);
- the characters typed with the three layouts and the content and position of the right-end mark are all correct;
- the CLI was also confirmed to receive UTF-8 Chinese: `echo` followed by Bopomofo outputs 「我是台灣人」.

**QEMU ARM64 end-to-end test**: the same script with `--qemu-arm64` (`qemu_arm64_defconfig` + `CMD_DIME`) passes all 12 serial runs, the layouts and mark, and `echo`; with `--usb` it uses QEMU's USB keyboard and all 12 runs match (U-Boot 2027.01-rc5, 2026-12-25).

All of this ran in the sandbox and QEMU only; it has not been tested on a real board.

## Licence

The sources in this directory are Apache-2.0 OR BSD-2-Clause-Patent.  U-Boot as a whole is GPL-2.0, and Apache-2.0 is not compatible with GPLv2, so when linking DIME into U-Boot take it under **BSD-2-Clause-Patent**.  The resulting U-Boot is distributed under GPL-2.0 as a whole; ship `NOTICE` with it.
