<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 造字區

[English](USER-CHARS.md) | **正體中文**

Big5 的 FA40–FEFE（785 碼）留給使用者造字，依序對到 U+E000–E310。DTRE、DOSCJK 和 Windows 用同一種對法，
所以三邊的檔案和字型可以互通。

| Big5 | Unicode | BDF 編碼 |
|---|---|---|
| FA40 | U+E000 | 57344 |
| FAA1 | U+E03F | 57407 |
| FB40 | U+E09D | 57501 |
| FEFE | U+E310 | 58128 |

## 打出自己造的字
在 `.cin` 的 `%chardef` 加一行，字的部分直接寫 U+E000 起的字元（UTF-8），再轉成字表：

```
python3 tools/dimec.py cin my.cin --charset big5eten -o MY.DTB
```

- 要寫出 U+E000，用 `python3 -c "print('\ue000')"`。bash 的 `printf '\ue000'` 在非 UTF-8 的語系會照字面印出。
- U+E311 以後不在 Big5 裡，`--charset big5eten` 會略過。
- 隨附的字表沒有收造字。注音的詞庫也沒有；要用注音打，得自己加進 `PHRASE.DTB` 的來源再重做。
- 輸出 Big5 時要用 0.88 以後的 `CP950.DTB`；輸出 UTF-8 時不需要。

## 畫出自己造的字
字形由顯示層負責。把 16×16 字形畫在 BDF 檔（或 Unifont 的 `.hex`），編碼從 57344 起，再放進 Big5 字型，其他字不變：

```
python3 tools/cjkfont.py --patch B5_16.FNT --user my.bdf -o MY.FNT
```

還沒造的字會畫成寫著「DIY」的方框，不到 13 點的字型畫四個角加「＋」，和 DTRE 相同。用 `mkhiifont.py` 轉成 UEFI、EPOC、Palm OS 的字型時，
只收有造的字。DTRE 的字型請照 DTRE 的說明製作。

DIME 的輸入列用自己的點陣字檔（`DIMEGLY.BIN`、`GLYPH.PDB`），要顯示自己造的字，用上面的 `MY.FNT` 重做：

```
python3 tools/mkhiifont.py --epoc MY.FNT -o DIMEGLY.BIN                       # EPOC
python3 tools/mkhiifont.py --epoc --native MY.FNT -o GLYPH.BIN                # Palm OS
python3 tools/dtb2pdb.py GLYPH.BIN -o GLYPH.PDB --name "DIME GLYPH"
```

模擬器截圖：`tests/palm/palm-uda.png`、`tests/epoc/uda-5mx-word.png`、`tests/epoc/uda-osaris-agenda.png`

## 轉碼
`dimeconv` 在 Big5 和 Unicode 之間轉換時會保留造字（0.88 的 `BIG5.DCT`、`BIG5.PDB`）。只有字碼會保留，字形不會跟著檔案走。
GBK、Shift_JIS、EUC-KR 沒有對應的字碼，轉過去會算成轉不了的字。
