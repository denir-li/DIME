<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Bopomofo keyboard layouts

**English** | [正體中文](BOPOMOFO-LAYOUTS.zh-TW.md)

The core handles Bopomofo keyboard layouts itself.  The frontend sends `DIME_EV_BPMFKEY` (c = the ASCII key),
and the core turns it into a Bopomofo symbol according to the layout chosen with `dime_set_bpmf_layout()`.  When a key has several symbols, the core decides from the syllable being composed,
so machines without a full QWERTY keyboard (the Revo, or Graffiti and external keyboards on Palm OS) can type all of Bopomofo.

| Number | Name | Keys used |
|---|---|---|
| `DIME_BPMF_DACHEN` (0) | Dachen (standard) | Number row, letters, `, . / ; -` |
| `DIME_BPMF_ETEN26` (1) | ETEN 26-key | a–z only |
| `DIME_BPMF_HSU` (2) | Hsu | a–z only (q unused) |

Space is the first tone.  Every syllable must end with a tone or Space (as in Dachen) before the next letter starts a new initial.
Keys outside the layout (digits in a 26-key layout, for example) are treated as `DIME_EV_OTHER`.  Other engines (table engines such as Cangjie) treat
`DIME_EV_BPMFKEY` as `DIME_EV_SYMBOL`, so a frontend can always send `DIME_EV_BPMFKEY`.

## Keys

| Key | ETEN 26 | Hsu |
|---|---|---|
| a | ㄚ | ㄘ / ㄟ |
| b | ㄅ | ㄅ |
| c | ㄕ / ㄒ | ㄕ / ㄒ |
| d | ㄉ / ˙ | ㄉ / ˊ |
| e | ㄧ | ㄧ / ㄝ |
| f | ㄈ / ˊ | ㄈ / ˇ |
| g | ㄓ / ㄐ | ㄍ / ㄜ |
| h | ㄏ / ㄦ | ㄏ / ㄛ |
| i | ㄞ | ㄞ |
| j | ㄖ / ˇ | ㄓ / ㄐ / ˋ |
| k | ㄎ / ˋ | ㄎ / ㄤ |
| l | ㄌ / ㄥ | ㄌ / ㄥ / ㄦ |
| m | ㄇ / ㄢ | ㄇ / ㄢ |
| n | ㄋ / ㄣ | ㄋ / ㄣ |
| o | ㄛ | ㄡ |
| p | ㄆ / ㄡ | ㄆ |
| q | ㄗ / ㄟ | (unused) |
| r | ㄜ | ㄖ |
| s | ㄙ | ㄙ / ˙ |
| t | ㄊ / ㄤ | ㄊ |
| u | ㄩ | ㄩ |
| v | ㄍ / ㄑ | ㄔ / ㄑ |
| w | ㄘ / ㄝ | ㄠ |
| x | ㄨ | ㄨ |
| y | ㄔ | ㄚ |
| z | ㄠ | ㄗ |

## Rules

1. If the syllable is empty, use the first meaning (an initial, or ㄧ for Hsu e); if it already has a part of the same kind or a later one, use the second meaning (a final or a tone).  For example ETEN `dt` = ㄉㄤ, Hsu `ee` = ㄧㄝ.
2. Keys shared by ㄐ/ㄓ, ㄑ/ㄔ (ㄍ/ㄑ on ETEN v) and ㄒ/ㄕ: with the medial ㄧ or ㄩ they are ㄐㄑㄒ, otherwise the other one.  This is decided after the initial has been typed, and it changes back when Backspace removes the medial.
3. When a tone or Space ends a syllable that has only an initial which cannot stand alone, it becomes the final on the same key: ㄇ→ㄢ, ㄋ→ㄣ, ㄊ→ㄤ (ETEN), ㄌ→ㄥ (ETEN) / ㄦ (Hsu), ㄏ→ㄦ (ETEN) / ㄛ (Hsu), ㄆ→ㄡ (ETEN), ㄍ→ㄜ (Hsu), ㄎ→ㄤ (Hsu).
4. Where both meanings can stand alone (ETEN q ㄗ/ㄟ and w ㄘ/ㄝ, Hsu a ㄘ/ㄟ), a lone key is the initial.  Later the single-character candidates could list both readings.

The rules were written from the structure of Bopomofo syllables, without consulting the code of any other input method.  The key assignments follow the Chinese Wikipedia article on Bopomofo input methods and public descriptions of the Hsu keyboard.

## Choosing a layout in each frontend

| Frontend | Setting |
|---|---|
| DOS (DOSIME.COM) | `/K0`, `/K1`, `/K2` on the command line |
| UEFI | A `/K1` line in UEFIME.CFG |
| U-Boot, GRUB 2 | `dime layout std`, `eten26`, `hsu` |
| libpayload | `dimelp_layout(0)`, `(1)`, `(2)` |
| EPOC (DIME.FEP, DIMEPOP) | A `/K1` line in DIME.CFG |
| Haiku | A `/K1` line in dime.cfg |
| Palm OS | Menu Edit → Bopomofo Layout cycles through them; the choice is kept in the preferences |
| Host tests | `dimehost --bpmf 1` |

The 26-key layouts (`/K1`, `/K2`) disable `/A` (selecting with asdfghjkl;), because all letters are used for composing; select with the digits, or with the arrow keys and Enter.
The Revo (EPOC) has no number row and needs Fn for digits; with `/K1` or `/K2` you can also page with Space, or open the candidate list with ↓ and press Enter to take the first one.

## Tests

`make test-bpmf`:

- `tests/bpmftest.c`: 53 cases, each typed once through the layout and once directly as Bopomofo symbols; the syllables and the composition must be identical;
- `tests/bpmfhost.py`: 9 cases typing letters through `dos_key` (the key layer shared by the frontends) and checking the text on row 26.
