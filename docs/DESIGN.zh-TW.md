<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的設計決定

[English](DESIGN.md) | **正體中文**

DIME 的核心由 DOS 輸入法 DOSIME 2.3 移植而來。把它拆成「核心＋前端」時定下的原則：

## 核心與前端的分工

| 核心 | 前端 |
|---|---|
| 查表、組句、選字、學習、聯想、假名與韓文組字 | 按鍵解碼、中英切換、畫組字列、輸出編碼、檔案 |

核心只收「符號」（注音、字母、字根鍵），不認得掃描碼；只透過 `dime_env` 的兩個回呼讀字表和詢問能不能輸出。

## 可攜性規則

- **沒有可寫的全域或 static 變數**：EPOC 的 DLL 和部分 Palm OS 程式不能有。唯讀表用 `DIME_ROM`。
- **不假設對齊和位元組順序**：68000 讀奇數位址的 word 會當掉。字表一律用 `dime_rd16()`、`dime_rd32()` 逐位元組組合。
- **不假設 `int` 的寬度**：DOS 和 68k 的 `int` 可能只有 16 位元，有意義的量用 `dime_types.h` 的型別。
- **不用 32 位元乘除法**：編譯器會呼叫執行期函式，而核心不連結 C 函式庫。乘法用 `dime_mul32x16()`。
- **不把指標存進整數**：存索引或字表位移。

## 其他決定

- **內部用 UTF-32，字表存 UTF-16**：CJK 字和 Big5 一樣是 2 位元組，字表不會變大；同一份字表只差位元組順序。
  轉成 Big5 等編碼是前端的事，用 `dimec.py codepage` 產生的表。
  Big5 用 `tools/big5.py` 的 `big5eten`：cp950 加上倚天擴充（假名等在 C6A1–C8D3）。
  造字區見 [USER-CHARS.md](USER-CHARS.zh-TW.md)。
- **持久區和暫存區分開**：學習表一直保留；暫存區是 union，只給目前的引擎用，切換引擎時先送出組字再清掉。
  所以注音可以和 Mozc、韓文同時載入。
- **損壞的字表**不能讓核心讀寫超出自己的緩衝區。

## 測試資料

`tests/golden/` 的按鍵與畫面錄自 DOSIME 2.3，用來保證移植後行為不變。有意改變行為時，用
`python3 tests/difftest.py --update` 重寫，並在 commit 說明原因。
