<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 隨附的小型資料 / small data files

| 檔案 / file | 用途 / use | 來源與授權 / source and licence | 產生工具 / made by |
|---|---|---|---|
| `hanja.txt` | 韓文漢字轉換 | Unihan 18.0.0 `kHangul`，Unicode License v3 | 只留 KS X 1001 的字 |
| `hannom.txt` | 越南漢喃的自訂編碼 | Unihan 18.0.0 `kIRG_VSource`，Unicode License v3 | `tools/mkhannom.py` |
| `hannom.cin` | 越南漢喃 Telex | Unihan 18.0.0 `kVietnamese`，Unicode License v3 | `tools/gen_hannom_cin.py` |
| `pinyin-sc.cin` | 簡體拼音 | pypinyin 0.55.0，MIT | `tools/gen_pinyin_cin.py` |
| `mozc-classes.txt` | Mozc 詞性類別與連接成本 | Mozc `dictionary_oss`，見 `third_party/LICENSE-Mozc.txt` | `tools/mozc_classes.py` |

較大的來源（小麥注音、cin-tables、SKK、Mozc、字型）不收錄，用 `tools/fetch-sources.sh` 下載固定版本。
Larger sources are not included; `tools/fetch-sources.sh` downloads pinned versions of them.
