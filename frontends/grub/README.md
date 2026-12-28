<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME's GRUB 2 frontend

**English** | [正體中文](README.zh-TW.md)

Type in GRUB with Bopomofo, Cangjie and other tables, kana-to-kanji and Korean.  `dime.mod` registers an input terminal named `dime` that wraps the current keyboard or serial port and delivers the converted text as keys.

<table><tr>
<td><img src="../../docs/images/grub-compose.png" alt="dime read" width="400"></td>
<td><img src="../../docs/images/grub-command-line.png" alt="Command line" width="400"></td>
</tr><tr>
<td>Composing in <code>dime read</code></td>
<td>Opening <code>/台灣.txt</code> on the patched command line</td>
</tr></table>

GRUB 2.14 in QEMU (BIOS, gfxterm).

| File | Contents |
|---|---|
| `dimegrub.c` | The `dime` command, the input terminal, the composition line, line editing for `dime read` |
| `grubkey.c` | GRUB keys -> BIOS form, after which `efikey.c` and `doskey.c` are shared with the DOS, UEFI and U-Boot versions |
| `Makefile.core.def`, `install.sh` | Build through GRUB's contrib mechanism without changing the GRUB source tree |
| `patches/` | Patches to GRUB itself (optional): make the command line and menu editor accept Chinese |

## Two ways to use it

GRUB's command line and menu editor throw away every non-ASCII key, so:

| | Stock GRUB + `dime.mod` | GRUB rebuilt with `patches/` + `dime.mod` |
|---|---|---|
| `dime read VAR [prompt]` | Chinese can be typed | Yes |
| `grub>` command line | ASCII only | Yes (including wrapping and double-width characters) |
| Menu editor (press e) | ASCII only | Yes |

To run a command containing Chinese in stock GRUB, read it into a variable first: `dime read c`, then `eval "$c"`.

## Usage

```
loadfont unicode                        # GRUB's unicode.pf2 has Han characters and Bopomofo
insmod gfxterm
terminal_output gfxterm                 # text mode (CP437) cannot show Han characters
insmod dime
dime attach /dime/PHRASE.DTB /dime/ASSOC.DTB
dime on
```

| Command | Effect |
|---|---|
| `dime attach file…` | Load tables (at most 6) |
| `dime on`, `dime off` | Start using / return to the original input terminals |
| `dime read VAR [prompt]` | Read a line into an environment variable; Esc cancels (returns failure) |
| `dime layout std\|eten26\|hsu` | Bopomofo layout: standard, ETEN 26-key, Hsu |
| `dime mark on\|ascii\|off` | Mark 【祐】 or [祐] at the right end of the composition line |
| `dime usrload file` | Load user phrases (DIME.USR, same format as on other platforms) |
| `dime status` | Status |

- Toggle Chinese/English: Ctrl+Space or F12; switch input method: F11, or Ctrl+Shift+Space (BIOS only).
  The UEFI build of GRUB does not report Shift on the space bar, so Ctrl+Shift+Space toggles the language instead; use F11.
  F11 and F12 work on SeaBIOS and OVMF; the BIOS of a real machine may not report them.
- **It starts in alphanumeric mode and draws nothing**, so menu shortcuts such as `e` and `c` work as usual.  The composition line appears only after switching to Chinese; switch back to alphanumeric before returning to the menu.
- The composition line is on the last row; if the cursor is already there it is drawn on the first row, overwriting what was on it.
- A serial terminal must be set to UTF-8: `terminfo -u serial vt100`.

## Building

The module must match the version of the GRUB in use.  You need the GRUB sources, gnulib (the version named in `bootstrap.conf`), autoconf-archive, gawk (mawk fails when generating `moddep.lst`), flex, bison, gettext and autopoint.

```
frontends/grub/install.sh /tmp/dime-contrib
cd <GRUB source>
git apply <DIME>/frontends/grub/patches/0001-normal-accept-unicode-text.patch      # optional
GRUB_CONTRIB=/tmp/dime-contrib ./bootstrap
mkdir b && cd b && ../configure --target=x86_64 --with-platform=efi && make
```

This gives `b/grub-core/dime.mod`; copy it to `/boot/grub/<platform>/` (for example `x86_64-efi` or `i386-pc`).  Adding only `dime.mod` does not require replacing the system's GRUB.

## Licence

The sources in this directory are Apache-2.0 OR BSD-2-Clause-Patent, which is compatible with GPLv3.  GRUB requires modules to be distributed under GPLv3-compatible terms, so **the built `dime.mod` is GPLv3+ as a whole**.  `patches/` modifies GRUB and is GPL-3.0-or-later.

## Known limitations

- **Secure Boot**: when it is on, GRUB usually refuses to load external modules and `insmod dime` fails; turn Secure Boot off, or sign a GRUB with dime built in yourself.
- **User phrases cannot be saved**: GRUB has no general way to write files, so learned phrases are lost on reboot.
- Whether **UEFI text mode** can show Han characters depends on the firmware's font; gfxterm is recommended.
- The `read` command and password entry still accept ASCII only.
- Big-endian platforms need tables generated with `--be`; platforms other than x86 have not been tested.

## Tests

`tests/grubtest.py` boots in QEMU (SeaBIOS, OVMF) and sends real keyboard keys through QMP.

- Random key comparison (GRUB 2.14 i386-pc and x86_64-efi): Bopomofo, Cangjie + Simplex, Korean + Hanja and kana + SKK, 2 runs each.  The composition line and the keys passed to GRUB are compared key by key and all match the host version.
- Real use: insertion, movement and deletion in `dime read`, wrapping and scrolling; typing a file name in Bopomofo on the command line to open `/台灣.txt`; editing in the menu editor and booting the result; typing and pasting UTF-8 over serial; the keyboard works after `dime off` and `rmmod dime`.

| GRUB | i386-pc | x86_64-efi |
|---|---|---|
| 2.14 patched | Pass | Pass |
| 2.12 patched | Pass | Compiled only |
| Stock 2.12 of Ubuntu 24.04 + `dime.mod` | Pass | Pass |

**Not yet tried on real hardware**, nor with the GRUB of other distributions (Debian, Fedora and so on).

```
make test-grub GRUBDIR=<GRUB build directory set up with install.sh --test>
```
