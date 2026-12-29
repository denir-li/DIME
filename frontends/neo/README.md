<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME on the AlphaSmart NEO

**English** | [正體中文](README.zh-TW.md)

A SmartApplet for writing Chinese in Bopomofo under the original system of the AlphaSmart NEO and NEO 2. It has its own editor and eight files; AlphaWord is not changed. Text is drawn by the NEO frontend of [DTRE](https://github.com/denir-li/dtre).

> In use on a real NEO (System 3.2), and verified on the original firmware (System 3.15, NEO 2 model) in MAME; see [Testing](#testing).

## Screenshots

![The Bopomofo input line, with ㄖㄨ of 「入」 typed so far](../../docs/images/neo-compose.png)

*The Bopomofo input line, with ㄖㄨ of 「入」 typed so far (MAME emulator)*

![Choosing a character](../../docs/images/neo-candidates.png)

*Choosing a character (MAME emulator)*

![Associated phrases after sending the text; ↓ picks one](../../docs/images/neo-associations.png)

*Associated phrases after sending the text; ↓ picks one (MAME emulator)*

All from the MAME emulator running the original firmware (System 3.15), not a real machine.  The font is Nightgazer 12.

## Installing

| File | Size | |
|---|---|---|
| `DimeEdit.OS3KApp` | 29 KB | the editor |
| `DimeDict.OS3KApp` | 410 KB | the dictionary; or instead the 218 KB `DimeDict1.OS3KApp`, which has single characters only and needs much more choosing |
| `DimeAssoc.OS3KApp` | 245 KB | associated phrases, optional |
| `DtreFont12.OS3KApp` | 336 KB | a font, from DTRE; other sizes work too |

Together they take about 1,020 KB; `free_rom` in `neotools info` must be larger. A NEO as shipped has about 750 KB free, so either:

- **keep every original applet**: build a smaller dictionary with `LIMIT=327680` and leave the associated phrases out, about 693 KB together; or
- **give up SpellCheck and the Thesaurus**: removing an applet does not free its space, so everything has to be cleared and installed again. Back up each applet with `neotools applets fetch`, then run `neosetup.py BACKUP-DIR`, which makes sure the backup is complete and checks each applet as it goes in. Clearing deletes documents too; fetch them first with `neoget.py`.

Back up your documents, then install each file with `neotools applets install FILE`; the system ROM is not touched. Open **DIME Chinese Editor** from the Applets menu. The dictionary, associated phrases and fonts are hidden applets.

## Keys

| Key | Action |
|---|---|
| Ctrl+Space | Chinese or Latin |
| Ctrl+L | Layout: standard, ETen 26-key, Hsu |
| Ctrl+K | Choose with `asdfghjkl;` or digits; digits work either way |
| Ctrl+A | Associated phrases on or off |
| Ctrl+F | Next installed font |
| File 1 to File 8 | Change file |
| Home, End | Start and end of the line; with Ctrl, of the document |

In Chinese mode:

| Key | Action |
|---|---|
| Space | First tone; with no syllable being typed, choose |
| ↓ | Choose; when the bar shows associated phrases, choose one of them |
| Enter | Commit; a new line when nothing is being composed |
| ←, → | Move in the composition; choosing applies to the character after the caret, or the one before it at the end |
| Esc | Cancel |
| Shift+letter, Caps Lock | Latin letters |

- **While choosing**: digits (or `asdfghjkl;`) pick, Space → ↓ show the next page, ← ↑ the previous one, Enter takes the first, Esc and Backspace cancel.
- **Associated phrases** appear in the bottom row after Enter commits. Ignore them and keep typing: every other key acts as usual. Choosing one brings up the next batch.
- **Punctuation**: Shift+`,` `.` `/` `;` `1` `'` give ，。？：！、; Shift+`9` `0` give （）; `[` `]` 「」; `{` `}` 『』; `\` 、. In the ETen and Hsu layouts `,` `.` also give ，。.

Every edit goes straight into a system file, so there is nothing to save. Choices are remembered and preferred next time.

## Getting documents out

Documents are UTF-8. Connect USB and run `neoget.py`, which writes `neo1.txt` to `neo8.txt`:

```sh
pip install neotools
python3 frontends/neo/neoget.py DIRECTORY
```

## Building

Needs the [Betawise](https://github.com/betawise/betawise) SDK with its own toolchain, and the DTRE sources.

```sh
make sources
make -C frontends/neo BETAWISE=<betawise> DTRE=<dtre>
```

The output is in `build/neo/`. `LIMIT=BYTES` changes the dictionary size. The full dictionary (2.1 MB) does not fit a NEO, so all single characters are kept and then words by frequency up to the limit. Characters right without any choosing, in 40 test sentences of 661 characters:

| Dictionary | Right |
|---|---|
| Full (2.1 MB) | 97% |
| 400 KB (default) | 95% |
| 320 KB | 93% |
| Single characters (218 KB) | 73% |

## Known limits

- No selection, copy or paste.
- Associated phrases look at the last character only.
- Learned words, layout, selection keys and the other settings live only in applet RAM and are lost when applets are installed or removed. Documents are not affected.
- Files are separate from AlphaWord's.

## Testing

```sh
python3 tests/neo/check.py --mame <mame> --cab <dir> --font DtreFont12.OS3KApp
```

Runs the original firmware in MAME (the `alphasmart` branch of betawise/mame), types key by key and checks the documents in memory:

- 40 sentences in Bopomofo, compared with a separately written word picker; the text must survive switching off and on.
- Random editing, 1,500 actions a run including associated phrases and changes of selection keys, comparing text and caret with a Python model.

With 20 characters being composed the screen follows a key within about 0.15 s, normally about 0.05 s (MAME's NEO).

On real hardware, a NEO with System 3.2: cleared and installed over USB with neotools 0.3.6 and `neosetup.py`; Zhuyin input, choosing candidates, associated phrases, changing the selection keys and `neoget.py` all work, and text survives switching off and on. Every system call used exists as far back as System 3.01, so other versions should work, but none has been tried.

Not yet tested: running out of memory, and versions other than System 3.2 and 3.15.
