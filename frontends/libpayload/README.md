<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME's libpayload (coreboot) frontend

**English** | [正體中文](README.zh-TW.md)

libpayload is a library for writing coreboot payloads.  This frontend is a small library, `libdime.a`.  Link it into your payload to type with Bopomofo, Cangjie, kana-to-kanji and Korean, and to display Han characters, without an operating system.

<table><tr>
<td><img src="../../docs/images/libpayload.png" alt="Demo payload" width="560"></td>
</tr><tr>
<td>The demo payload: composing on the last row</td>
</tr></table>

coreboot in QEMU, 800x600 framebuffer, without DTRE.

| File | Contents |
|---|---|
| `dimelp.h`, `dimelp.c` | The library: input driver, UTF-8 Han display, composition line, `dimelp_readline` |
| `lpkey.c` | libpayload keys -> BIOS form, after which the code is shared with the DOS, UEFI, U-Boot and GRUB versions |
| `demo/dimedemo.c` | Demo payload: type a line, print a line |
| `lp.config` | The libpayload settings needed (8 MB heap, CBFS, LZMA) |
| `patches/` | libpayload patches (optional, see USB below) |

## Usage

```c
console_init();
usb_initialize();
dimelp_font_cbfs("dime/GLYPH.BIN");         /* printf("台灣\n") then shows on the framebuffer */
dimelp_attach_cbfs("dime/PHRASE.DTB");
dimelp_attach_cbfs("dime/ASSOC.DTB");
dimelp_on();                                /* starts in alphanumeric mode and draws nothing */
if (dimelp_readline("姓名：", buf, sizeof buf)) printf("%s\n", buf);
dimelp_off();                               /* restore before starting the next program */
```

- **getchar()**: ASCII and `KEY_*` are unchanged; Chinese arrives as a series of UTF-8 bytes in the range 0x80–0xFF, one at a time.
  libpayload's own `readline()` throws these bytes away, so use `dimelp_readline()`.
- **Toggle Chinese/English**: Ctrl+Space or F12; **switch input method**: F11, or Ctrl+Shift+Space (PS/2).
- **The composition line** appears only in Chinese mode while waiting for a key.  On screen, what is underneath is saved first and restored exactly when it closes; on the serial port it is drawn on the last row.
  Call `dimelp_bar_hide()` before drawing on the framebuffer yourself.
- **User phrases**: libpayload has no file system; get them out and back with `dimelp_usrsave` / `dimelp_usrload`, and the payload decides where to keep them.

## Building

```
make -C frontends/libpayload COREBOOT=<coreboot source>       # produces build/libpayload/libdime.a, dimedemo.elf
make sources-all build/GLYPH16.BIN                            # 16x16 bitmap font
cbfstool coreboot.rom add-payload -n fallback/payload -f dimedemo.elf -c lzma
cbfstool coreboot.rom add -t raw -c lzma -n dime/PHRASE.DTB -f PHRASE.DTB      # likewise ASSOC.DTB, GLYPH.BIN
```

**With DTRE**: when the payload links DTRE's `libdtre.a` and calls `dtre_lp_on()` first, DTRE draws the text, cursor and composition line, and `dime/GLYPH.BIN` need not be loaded; the composition line has a row of its own and covers nothing.  Build the demo payload with `DTRE=<dtre source>` and put the font in CBFS as `dtre/DTRE16.DFB`; the test is `lptest.py --dtre-font DTRE16.DFB`.

The coreboot submodule `3rdparty/vboot` is required.  Compressed, PHRASE.DTB is about 1 MB, ASSOC.DTB 150 KB and the font 320 KB.  If the flash is too small, include only the tables and drop the font (serial port only), or use a smaller table input method such as CANGJIE.DTB.

## Known limitations

- **USB keyboards**: libpayload's driver discards modifier combinations other than Ctrl with a letter, so Ctrl+Space does nothing; use F12 and F11.
- **QEMU's USB keyboard** does not answer the HID descriptor request, and libpayload gives up on the whole keyboard; apply `patches/0001-*.patch`.
  Physical keyboards that answer do not need the patch.
- **PgUp and PgDn**: libpayload's PS/2 table has the two swapped (`drivers/i8042/keyboard.c`, scan code 49h gives `KEY_NPAGE`).
  The input method looks at the scan code internally, so paging goes the right way; the values passed to the payload stay as libpayload gives them.
- **VGA text mode** cannot show Han characters, so the composition line appears only on the serial port; use a linear framebuffer.
- `getch()` of tinycurses and PDCurses does not go through this library and is not supported.

## Tests

`tests/lptest.py` runs on QEMU q35 + coreboot (800x600 framebuffer):

- Random keys: Bopomofo, Cangjie + Simplex, Korean + Hanja and kana + SKK, each over PS/2, USB (xHCI) and serial, 2 runs each, 24 runs in all.  The composition line and what `getchar()` receives are compared key by key and match the host version.
- Insertion, movement, deletion, wrapping and scrolling over three rows, and Esc in `dimelp_readline`; the keyboard works normally after `dimelp_off`.  The screen was checked with screenshots.

The coreboot used for testing is 7181b895 (2026-12-24), built with GCC 13 of Ubuntu 24.04 (with `-std=gnu23` changed to `gnu2x`).
**Only 32-bit x86 has been tested, and not yet on real hardware**; x86_64 and ARM libpayload have not been tried.
