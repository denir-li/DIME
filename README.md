<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME (Denir Input Method Editor)

**English** | [正體中文](README.zh-TW.md)

A cross-platform CJK input method: one portable C core plus a thin frontend for each platform.
Together with the [DTRE](https://github.com/denir-li/dtre) text rendering engine it makes up the Denir CJK System.

> **Work in progress (0.95).** **Only the AlphaSmart NEO frontend has been used on real hardware**;
> the other platforms have been tested in emulators and on the host only.

## Why

DIME is for operating systems and boot environments that get little attention: DOS, UEFI, U-Boot, GRUB, Haiku, EPOC,
Palm OS and others. They have lacked a full-featured open-source input method, and DIME aims to fill that gap.

## Features

- **Input methods**
  - Bopomofo with a phrase dictionary, associated phrases, learning and user-added phrases;
    standard, ETEN 26-key and Hsu keyboard layouts
  - Cangjie and Quick (simplified Cangjie), Wubi, Pinyin
  - Japanese kana with kanji conversion (SKK or Mozc dictionaries)
  - Korean Hangul with Hanja
  - Vietnamese Han-Nom
- **Text conversion:** `dimeconv` converts between UTF-8, UTF-16, Big5, GBK, Shift_JIS, EUC-KR and other encodings, and
  between simplified Chinese, traditional Chinese and Japanese shinjitai. Where one character has several counterparts,
  it chooses by word frequency. See [docs/CONV.md](docs/CONV.md).
- **Portable core:** no platform calls, no `malloc`, no writable globals. It builds with a 16-bit compiler and runs on
  little-endian and big-endian CPUs.
- **Reproducible tables:** dictionaries are not stored in the repository. They are generated from pinned versions of
  public sources.

## Screenshots

<table>
<tr><td align="center"><img src="docs/images/haiku-bopomofo.png" alt="Haiku" width="400"><br>Haiku</td><td align="center"><img src="docs/images/dos-edit.png" alt="DOS (FreeDOS EDIT)" width="400"><br>DOS (FreeDOS EDIT)</td></tr>
<tr><td align="center"><img src="docs/images/uefi-candidates.png" alt="UEFI Shell" width="400"><br>UEFI Shell</td><td align="center"><img src="docs/images/epoc-candidates.png" alt="EPOC (Psion Series 5mx)" width="400"><br>EPOC (Psion Series 5mx)</td></tr>
<tr><td align="center"><img src="docs/images/palmos-dialog.png" alt="Palm OS" width="240"><br>Palm OS</td><td align="center"><img src="docs/images/palmos-address.png" alt="Palm OS, text sent to Address Book" width="240"><br>Palm OS, text sent to Address Book</td></tr>
<tr><td align="center"><img src="docs/images/palmos-dana-main.png" alt="AlphaSmart Dana (Palm OS 4.1), main screen of dime" width="400"><br>AlphaSmart Dana (Palm OS 4.1), main screen of dime</td><td align="center"><img src="docs/images/palmos-dana-memo.png" alt="AlphaSmart Dana, typing into Memo Pad" width="400"><br>AlphaSmart Dana, typing into Memo Pad</td></tr>
<tr><td align="center"><img src="docs/images/neo-candidates.png" alt="AlphaSmart NEO, choosing a character (MAME emulator)" width="400"><br>AlphaSmart NEO, choosing a character (MAME emulator)</td><td align="center"><img src="docs/images/neo-associations.png" alt="AlphaSmart NEO, associated phrases (MAME emulator)" width="400"><br>AlphaSmart NEO, associated phrases (MAME emulator)</td></tr>
</table>

All taken in emulators. On DOS, UEFI, EPOC and Palm OS the Chinese text in other programs is displayed by DTRE.
Each frontend's README has more.

## Platform status

| Platform | Frontend | Tested on | Main limitations |
|---|---|---|---|
| DOS (DOSIME) | [`frontends/dos`](frontends/dos/README.md) | Emulator, FreeDOS in QEMU | Needs the display layer DTRE, except in a DOS window of Chinese Windows 9x |
| UEFI (UEFIME) | [`frontends/uefi`](frontends/uefi/README.md) | QEMU with OVMF | Chinese text overlaps on the Shell command line; only BMP characters can be sent |
| U-Boot | [`frontends/uboot`](frontends/uboot/README.md) | Sandbox, QEMU ARM64 | Needs a UTF-8 terminal; a USB keyboard switches with F12 |
| GRUB 2 | [`frontends/grub`](frontends/grub/README.md) | QEMU (2.14 on BIOS and UEFI, 2.12) | The command line and menu editor accept Chinese only with a patch |
| libpayload (coreboot) | [`frontends/libpayload`](frontends/libpayload/README.md) | QEMU, 32-bit x86 | Chinese characters need a framebuffer |
| Haiku | [`frontends/haiku`](frontends/haiku/README.md) | QEMU (R1/beta5, R1/beta6) | The built-in font lacks some Han-Nom characters |
| EPOC ER3, ER4, ER5 | [`frontends/epoc`](frontends/epoc/README.md) | MAME (Series 5mx, Revo, OsariS, Series 5) | The FEP works on ER5 only; other releases use a pop-up window |
| Palm OS 3.5 to 5.x | [`frontends/palmos`](frontends/palmos/README.md) | CloudpilotEmu, PHEM64 | Nothing below 3.5; on Palm OS 5, system mode reacts only to the keyboard buttons |
| AlphaSmart NEO | [`frontends/neo`](frontends/neo/README.md) | Real hardware (System 3.2), MAME (original firmware 3.15) | Types into its own editor only; smaller dictionary |

Options are set differently on each platform; see the README of its frontend, available in English and Traditional Chinese.
The documents in `docs/` and `tests/` come in both languages too.

## Quick start

You need git, python3, make and a C compiler.

```
make sources        # download the pinned sources
make tables         # build the tables into build/tables/
make test           # run the host tests
```

Each frontend's README explains how to build it and which extra tools it needs.

## Using the core in your own program

The public API is [`core/include/dime.h`](core/include/dime.h), documented in English and Chinese. You supply memory and
one callback that reads the tables; the core returns UTF-32 text:

```c
ctx = dime_init(mem, dime_ctx_size(), &env);
dime_attach(ctx, TABLE_ID);                        /* your own number for PHRASE.DTB */
r = dime_feed(ctx, DIME_EV_SYMBOL, 0x3105);        /* the user typed ㄅ */
if (r & DIME_R_COMMIT) n = dime_take_commit(ctx, buf, max);
if (!(r & DIME_R_CONSUMED)) { /* pass the key on to the application */ }
```

## Layout

| Directory | Contents |
|---|---|
| `core/` | The input engines and the text converter |
| `frontends/` | One directory for each platform, plus `host` for tests and `conv` for the conversion tool |
| `tools/` | Table compiler, source downloader, font converters |
| `data/` | A few small source files that may be redistributed |
| `tests/`, `docs/` | Tests and documentation |

Documentation: [design](docs/DESIGN.md), [table format](docs/TABLES.md),
[Bopomofo layouts](docs/BOPOMOFO-LAYOUTS.md), [text conversion](docs/CONV.md),
[user-defined characters](docs/USER-CHARS.md), [changelog](CHANGELOG.md).

## Related projects

- **[DTRE](https://github.com/denir-li/dtre)** (Denir Text Rendering Engine) is the display layer, a separate project:
  - DOS requires it, except in a DOS window of Chinese Windows 9x.
  - UEFI, U-Boot and libpayload use it for text and the composition line when it is loaded.
  - AlphaSmart NEO needs one of its font applets.
  - GRUB and Haiku can use its fonts; on EPOC (DTREON) and Palm OS 4.x and earlier it shows Chinese in other programs.
- DIME was called `dime-core` up to version 0.53.
- Home: https://github.com/denir-li/dime

## License and AI disclosure

Copyright (c) 2026 Denir Li

DIME is dual-licensed under Apache-2.0 OR BSD-2-Clause-Patent; see `LICENSE`. Third-party material is listed in `NOTICE`.
When you distribute compiled programs, include `NOTICE` and the license texts it names. To contribute, see
[CONTRIBUTING.md](CONTRIBUTING.md) (DCO).

### AI-Assisted Development Notice

Portions of the code and documentation in this project were generated or assisted by AI tools (Vibe Coding), and
subsequently reviewed, integrated, and modified by the author.
