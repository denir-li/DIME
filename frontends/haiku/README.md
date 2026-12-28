<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME's Haiku frontend

**English** | [正體中文](README.zh-TW.md)

A Haiku input method add-on (input_server method).  Composition appears inline in the application: the string being composed is underlined, with segments decided by DIME's preedit segments.  Candidates appear in a small floating window below the cursor.

<table><tr>
<td><img src="../../docs/images/haiku-bopomofo.png" alt="Bopomofo" width="400"></td>
<td><img src="../../docs/images/haiku-japanese.png" alt="Japanese" width="400"></td>
<td><img src="../../docs/images/haiku-korean.png" alt="Korean" width="400"></td>
</tr><tr>
<td>Bopomofo: inline composition and candidates</td>
<td>Japanese with the Mozc dictionary</td>
<td>Korean, converting to Hanja</td>
</tr></table>

StyledEdit on Haiku in QEMU (cropped).

| File | Contents |
|---|---|
| `DimeMethod.cpp` | The `BInputServerMethod` subclass, the candidate window, and the looper that receives cursor-location replies |
| `hkglue.c` | The pure C part: turns the fields of B_KEY_DOWN into keys that go through `efikey.c` and `doskey.c`, so the key mapping is the same code as in the DOS, UEFI and U-Boot versions; and turns DIME's state into inline composition events (STARTED, CHANGED, STOPPED) |
| `Makefile` | Builds and installs on Haiku |

## Installation (on Haiku)

```
cd frontends/haiku && make && make install
```

Put the tables in `~/config/settings/dime/` first (the input method does not load without them), then install.  `input_server` loads the new file automatically.  To update, just run `make install` again without restarting; if DIME is in use at that moment it switches back to Roman first, so select it from the menu once more.

Do not overwrite an installed `dime` with `cp`: `input_server` is using that file and will crash, taking the keyboard and mouse with it.

The table directory holds:

- **`PHRASE.DTB`, `ASSOC.DTB`**: the Bopomofo phrase dictionary and associated words.  Haiku uses UTF-8, so `--charset` is not needed.
- **`dime.cfg`**: optional, same format as UEFIME.CFG: `/N`, `/A`, `/T`, and table file names on the other lines.
  At most 6 tables (including the phrase dictionary and associated words).  A conversion table follows its input method immediately: `SKKDIC.DTB` or `MOZC.DTB` after `HIRAGANA.DTB`, `HANJA.DTB` after `HANGUL.DTB`.
- **`DIME.USR`**: the user phrase file, written back automatically when a new phrase is learned.

After installing, choose "dime" from the Deskbar's input method menu, or press Alt+Space.  It has to be selected again after a reboot.

**Deskbar icon**: on a blue background it shows the current input method (注, 倉, 五, 拼, ひ, カ, 한, 漢 …); 「英」 on grey means alphanumeric.

**Keys**: Ctrl+Space or F12 toggles Chinese and English, F11 switches input methods.  Haiku treats Alt as the Command key by default; add a phrase with Alt+2 to Alt+8.

## Verification

- **Compile check**: `-fsyntax-only` with the host's g++ against the headers in the Haiku sources (headers/os, posix and so on), with no errors.
- **Host test**: `tests/hktest.c` with `tests/hkcheck.py`.  The same random key sequences go to Haiku's composition event generator and to the host version that was compared with DOSIME 2.3, and the results must agree:
  - the text sent is identical;
  - after every key, the inline composition string equals the composition shown on row 26;
  - the events are well formed: STARTED, CHANGED and STOPPED in the right order, and all offsets on UTF-8 character boundaries.

  Eight combinations (Bopomofo, Cangjie, Wubi, kana, SKK, Mozc, Korean, Han-Nom), 100 runs each, 48,363 keys in total, all identical.  Deliberately broken versions are detected.

- **Virtual machine tests** (2026-12-25, Haiku R1/beta5 and R1/beta6 x86_64 in QEMU):
  - building, installing and updating while running work;
  - StyledEdit: inline composition, candidate selection, sending, associated words, toggling with F12 and Ctrl+Space, writing back the user phrase file;
  - Terminal does not support inline composition, so Haiku shows its own input box at the bottom; the candidate window follows it and sending works (tested on beta5 only);
  - `/K1`, adding a phrase with Alt+2, the candidate window near the right and bottom edges of the screen (beta5 only); `/M` was checked on both.
  - after a simulated cancelled shutdown (sending the message of a system shutdown), the candidate window opens again and selection can continue (beta6 only);
  - the Deskbar icon and updating while in use (both releases); Cangjie, Wubi, Pinyin, kana, SKK, Mozc, Korean and Hanja, Han-Nom (beta6 only).

  Haiku includes Noto Sans CJK, so no Chinese font has to be installed.  Without hardware acceleration in QEMU use `-cpu Nehalem`: with `-cpu max` the sshd of beta6 crashes.

`.github/workflows/haiku.yml` can be run by hand from GitHub's Actions page to build, install and check loading.  The workflow itself has not been run on GitHub yet.

**Limitations**:

- Not yet tested on real hardware or on 32-bit (x86_gcc2).
- Some Nom characters in Han-Nom show as boxes: Haiku's built-in fonts lack them and a Nom font is needed; the characters sent are correct.
- Live updating of the Deskbar icon and "switch back to Roman before updating" use internal functions of input_server (looked up at run time).  If a future Haiku changes them, DIME still loads, but the icon does not update live and you must switch back to Roman yourself before updating DIME.
- After restarting with `input_server -q`, the Deskbar menu may show two "dime" entries, one of them a stale leftover; running `make install` again or rebooting fixes it.
