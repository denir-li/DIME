<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DOSIME 3：DIME 的 DOS 前端

[English](README.md) | **正體中文**

DOSIME 2.3 的常駐程式改接 DIME：輸入法引擎全部在 `core/`，這裡只剩 DOS 才有的部分。

<table><tr>
<td><img src="../../docs/images/dos-candidates.png" alt="第 26 列的候選字" width="400"></td>
<td><img src="../../docs/images/dos-edit.png" alt="FreeDOS EDIT" width="400"></td>
</tr><tr>
<td>FreeDOS 命令列，候選字在第 26 列</td>
<td>在 FreeDOS EDIT 裡打字，下方是聯想詞</td>
</tr></table>

QEMU 裡的 FreeDOS，搭配 UTF-8 模式的 DTRE。

| 檔案 | 內容 |
|---|---|
| `start.asm` | 中斷進入點（INT 16h、Windows 模式的 INT 10h）、堆疊切換、XMS 呼叫、載入期的 DOS 呼叫與訊息 |
| `dosres.c` | 常駐的轉接層，包括 DIME 的 `read` 回呼（從 XMS 讀字表）和 `can_output` 回呼（查編碼表）、UTF-32 轉成顯示層編碼、輸出佇列、畫第 26 列、卸載 |
| `doskey.c` | BIOS 按鍵轉成 dime 事件，以及第 26 列的內容與顏色。這部分是純 C，host 測試也用同一份 |
| `dosinit.c` | 載入程式：處理參數、偵測顯示層、配置 XMS、掛上字表、讀寫學習表。常駐後這部分會丟掉 |

## 建置

```
make dos                    # 需要 OpenWatcom（wcc、wlink）與 nasm → build/dos/DOSIME.COM
make sources tables codepages
```

## 執行時需要的檔案（和 DOSIME.COM 放在同一個目錄）

- **`PHRASE.DTB`、`ASSOC.DTB`**：注音詞庫和聯想詞。加 `/N` 就不載入。
- **`CP950.DTB`**：輸出編碼表，檔名依顯示層的 code page 決定。可能的檔名有 `CP950`、`CP936`、`CP932`、`CP949`、`CP5773`。
  假名、俄文字母等照倚天的字碼，要搭配同樣排法的 `DTRE950.CP`。
  DTRE 以 `/C65001` 載入時改為輸出 UTF-8，不需要編碼表，而且可以輸入 Big5 以外的字（要換成擴充的 `PHRASE.DTB`）。
- **`DIME.USR`**：學習表。`/S`、`/U` 會寫這個檔。
- **表格**：在參數裡寫路徑，例如 `DOSIME C:\BPMF\CANGJIE.DTB C:\BPMF\SIMPCJ.DTB`。轉換表要放在它所屬的表格後面，例如 `HIRAGANA.DTB SKKDIC.DTB`。

## Windows 的 DOS 視窗

中文版 Windows 9x 的 DOS 視窗自己會顯示 Big5，所以不必載入顯示層，直接執行 `DOSIME` 就能用；組字列放在多出來的第 26 列。

- 會自動偵測 Windows 9x 和 NT／2000／XP 的 NTVDM；偵測不到時加 `/W`。
- `/T`：中英切換改用 Shift+Space，給 Ctrl+Space 被 Windows 輸入法佔用時使用。
- 需要 XMS、80×25 彩色文字模式，而且只能輸出 Big5。英文版 Windows 顯示不出中文。
- `tests/doswin.py` 在模擬器裡測過偵測、打字、切換模式後恢復和卸載。**還沒在真的 Windows 上測過**；NTVDM 的視窗模式可能看不到第 26 列。

## 整字編輯（UTF-8）

DTRE 以 `/C65001` 載入時，一個漢字佔三個位元組，DOS 的程式卻一次只刪一個、只移一格。DOSIME 會看游標旁的字有幾個位元組，把 Backspace、Delete、左右鍵送幾次，所以命令列、`COPY CON` 和一次處理一個位元組的編輯器都能以字為單位編輯，程式不用改。

- **`/E0`** 關閉。**Shift+Backspace** 只刪一個位元組，用來清掉殘缺的字。
- 只有畫面確實變了一個位元組才補送。懂 UTF-8 的程式自己會跳過整個字，選單、刪除選取的區塊則不會動到旁邊的字，DOSIME 看到就停手。
- 長行水平捲動時，左右鍵和 Delete 仍以字為單位。只有 Backspace 在視窗左緣、前一個字捲到外面時，一次只刪一個位元組，要按到整個字刪完；先按左鍵讓字露出來就沒有這個問題。
- 不包括：Ctrl+左右鍵、上下鍵、覆寫模式、不更新 BIOS 游標位置的程式。Big5 等雙位元組字碼頁維持原樣，因為許多中文程式會自己處理。
- FreeDOS EDIT 0.7d 把 AEh、AFh 當成自己的換色碼，所以 UTF-8 裡含這兩個位元組的字（例如「是」）在它裡面會顯示錯誤，同一行接著打的字也可能受影響。存檔的內容是正確的。
- 命令列超過一列時，要搭配 DTRE alpha 3 以後的版本，舊版會把跨行的字移位。

`tests/dosedit.py` 用模擬的編輯器（逐位元組或懂 UTF-8、閒置才重畫、水平捲動、刪除區塊）隨機操作，每一步和正確結果比對。
在 QEMU 的 FreeDOS 裡測過（2026-12-25，搭配 DTRE）：`COMMAND.COM`（含歷史指令、換行）；FreeDOS EDIT 0.7d 隨機編輯 8 個檔案後存檔，內容逐位元組正確，另外測過長行捲動、選取、剪下貼上、連續按鍵。EDIT 是用 Open Watcom 從原始碼編譯的。
MS-DOS、它的 EDIT 和其他編輯器還沒測。

## 和 DOSIME 2.3 的差別

- **字表格式**：一律用 DIME 格式（`.DTB`），值存 UTF-16。用 `make tables` 從原始資料編譯；舊的 `.DIC`、`.ASC`、`.TAB` 不能用。
- **拿掉兩項限制**：
  - 不再要求字表的編碼和顯示層相同，也不再要求注音一定要配 Big5 顯示層。顯示不了的字會印成 `?`；韓文音節顯示不了時會拆成字母，判斷方式和以前一樣。
  - Mozc 表可以和注音同時載入。以前兩者共用緩衝區，現在暫存區是 union，不再衝突。
- **學習表 API**：常駐 API `BX='S?'` 改成 `BX='R?'`，每次最多讀 128 位元組（CX 帶位移）。
- **常駐記憶體依載入的引擎而定**：ctx 放在常駐區最後，常駐時只保留 `dime_mem_used()` 用到的部分，沒載入的引擎不佔記憶體。

| 載入的引擎 | DOSIME 3 | DOSIME 2.3 |
|---|---|---|
| 注音（＋聯想、＋倉頡等表格） | 42,720 | 28,016 |
| 只載入表格（/N：倉頡、五筆、拼音、假名、SKK、韓文、漢喃） | 32,128 | 28,016 |
| 平假名＋Mozc | 40,448 | 28,016 |

  單位是位元組，DOSIME 2.3 不論載入什麼都是同一個大小。多出來的部分：
  - 學習表和候選字改存 UTF-32，比 Big5 多約 3 KB；
  - 程式碼從約 13 KB 增加到 21.8 KB，主要是通用化之後的 32 位元位移運算。
- **中斷用堆疊**：從 1,536 位元組改成 1,280 位元組。`tests/difftest.py --dos3` 會量測實際用量，各引擎最深是 626 位元組。

## 驗證

```
make test-dos               # 需要 pip install unicorn
```

- **差異測試**：`tests/difftest.py --dos3` 在模擬器（`tests/pcemu`）裡執行 DOSIME 3，送入 `tests/golden/` 的按鍵，每按一個鍵和錄自 DOSIME 2.3 的第 26 列比對，最後比對程式收到的文字。涵蓋注音、倉頡、五筆、拼音、假名、SKK、Mozc、韓文、漢喃九種組合。
  - 載入後，沒有保留的記憶體會先塗成 CCh，如果常駐程式用到沒保留的部分，結果就會不同。
  - 中斷用堆疊會先塗成 A5h，用來量最深用到哪裡。
- **生命週期測試**：`tests/dos3life.py` 測學習、`/S` 存檔、`/U` 卸載、重新載入，以及 `/W` Windows 模式。

以上都只在模擬器裡跑過，還沒有在實機上測試。

### 搭配 DTRE（2026-12-25）
在 QEMU 開機進 FreeDOS，用 DTRE.COM 顯示：Big5、UTF-8（含「堃」，存檔後再讀回正確）、漢喃（`/N HANNOM.DTB`）的打字、選字、聯想詞、載入高位記憶體（JEMMEX、HimemX＋JEMM386）和卸載都正常。
`tests/difftest.py --dos3 --utf8` 在模擬器裡用 10 種輸入法的固定按鍵測 UTF-8 輸出，第 26 列和送出的文字都和 host 版相同，也確認不需要編碼表。
UTF-8 時第 26 列放不下 BMP 以外的字（例如部分喃字），那一格顯示「?」，送出的字仍然正確。
UTF-8 時第 26 列的全形字佔兩格，放 UTF-16 的高、低位元組，屬性第 7 位元設 1（DTRE 的約定）。輸出佇列加大為 128 位元組。
