<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 輸入法列右端標記（/M）

[English](BAR-MARK.md) | **正體中文**

`/M` 開啟後，輸入法列（DOS 的第 26 列、EPOC／Palm 的底部列等）最右邊顯示「祐」當標記。
「祐」（U+7950）在 Big5（AFA7）、Shift_JIS（9753）、KS X 1001（E9DE）都有，GB2312 沒有（GBK 才有）；
所以前端說「祐」不能顯示時（輸出編碼或字型缺字，例如簡體 CP936／`GB_16.FNT`），改顯示「示右」——
這兩個字在四種雙位元組字集和所有附帶的字型裡都有。兩個都不能顯示就不顯示。

## 共用層（frontends/dos/doskey.c）

```c
dime_u8 dos_ime_set_mark(dos_ime *d, int on, dos_have_fn have, void *user);  /* 回傳格數 0、2、4 */
dime_u8 dos_ime_mark(const dos_ime *d, const dime_char32 **s);               /* 字數與字 */
```

- `have(user, c)`：前端判斷字能不能顯示（同時看輸出編碼與字型）；NULL 表示都可以。
- 開啟後 `dos_bar()` 最多只用 `80 − 格數 − 1` 格（多留一格當間隔），選字清單不會蓋到標記；
  標記本身由前端畫在自己列寬的最右邊，因為各前端的寬度不同（DOS 80 欄、EPOC 依像素、Revo 較窄）。
- 顏色 `DOS_A_MARK`（亮黃藍底，和注音符號同色）。
- 預設關閉：沒開時第 26 列和以前逐字相同，和 DOSIME 2.3 的差異測試不受影響。

## 測試

`make test-mark`（tests/marktest.py，經 host 前端 `dimehost --mark`）：
沒開時沒有標記；CP950 → 祐；CP936 → 示右；沒有編碼表 → 祐；開啟後選字列的格數不超過保留後的寬度。
80 欄的列放 10 個候選字通常還有空，所以「因標記而截短清單」的情形沒有實際案例可測，只檢查上限。

## 各前端的設定與畫法

| 前端 | 開啟方式 | 標記畫在哪裡 | 驗證 |
|---|---|---|---|
| DOS | `DOSIME /M`、`/M2` | 第 26 列最右（80 欄，空一格） | `tests/dosmark.py` 在模擬器檢查第 26 列的內容與屬性 |
| UEFI | 設定檔 `/M` | 組字列最右（用寬字標記） | QEMU 看過畫面 |
| U-Boot | `dime cols <n>`、`dime mark on` | 最後一列的第 `cols − 格數` 欄（UTF-8 終端機） | `test-uboot` 檢查內容與位置 |
| GRUB 2 | `dime mark on`、`ascii` | 組字列右端（空一格） | QEMU 看過畫面 |
| libpayload | `dimelp_mark(1)`、`(2)` | 組字列右端（空一格） | QEMU 看過畫面 |
| EPOC FEP／DIMEPOP | `DIME.CFG` 一行 `/M` | 第一列右端；版面寬度扣掉標記寬度 | Revo、618C 模擬器看過 `/M`；沒看過 `/M2` |
| Haiku | `dime.cfg` 一行 `/M` | 選字視窗文字尾端，空三格 | 編譯／host 測試；沒有實機 |
| Palm | 選單 Right Mark On/Off | 底部第一列右端 | Palm Vx 3.5.3 模擬器看過兩種括號 |

DOS／UEFI／EPOC／Palm 的標記寬度以各自的格寬算（EPOC、Palm 用像素，標記之前空一個窄格）。
Haiku 是浮動視窗，沒有「螢幕右端」，標記放在視窗右端。

## 括號

單獨一個「祐」放在列尾很突兀，所以預設加全形括號，和左邊的 `【注音】` 成對：

| 設定 | 顯示 | 格數 |
|---|---|---|
| `/M` | 【祐】（缺字時【示右】） | 6（8） |
| `/M2` | [祐]（缺字時 [示右]） | 4（6） |

- `/M` 要字型／編碼表有 U+3010、U+3011；缺任一個就自動改用半形 `[]`。半形括號不需要任何字表。
- 選字列因此少用 `格數 + 1` 格（`dos_bar` 會自動讓出來）。
- 各前端：DOS／UEFI／EPOC（FEP、DIMEPOP）／Haiku 用 `/M`、`/M2`（Haiku 在 `dime.cfg`）；U-Boot 是 `dime mark on|ascii|off`；Palm 的選單 Right Mark 依序切換 關 → 【祐】 → [祐]。
- 半形括號每個占 1 格，各前端畫的時候依字元分別算寬度（DOS 只寫 1 位元組，UEFI 切換寬字標記，U-Boot 輸出 ASCII）。
