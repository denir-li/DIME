<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# UEFIME：DIME 的 UEFI 前端

[English](README.md) | **正體中文**

UEFIME 是 UEFI 開機服務驅動程式（boot service driver）。在 UEFI Shell 用 `load` 載入後常駐，之後 Shell 和其他程式從 ConIn 讀到的就是組好的中文、日文、韓文（UCS-2），組字列和候選字畫在畫面最後一列。

<table><tr>
<td><img src="../../docs/images/uefi-candidates.png" alt="選字" width="400"></td>
<td><img src="../../docs/images/uefi-echo.png" alt="echo 的輸出" width="400"></td>
</tr><tr>
<td>選字</td>
<td>Shell 收到中文</td>
</tr></table>

QEMU＋OVMF 的 UEFI Shell，已載入 DTRE。

| 檔案 | 內容 |
|---|---|
| `uefime.c` | 驅動程式本體：掛勾 ConIn、讀字表與學習表、登錄 HII 字型、畫組字列 |
| `efikey.c` | EFI 按鍵（ScanCode、UnicodeChar、KeyShiftState）轉成 BIOS 形式，交給 `frontends/dos/doskey.c`。按鍵對應因此和 DOS 版是同一份程式，那份已經和 DOSIME 2.3 比對過 |
| `efi.h` | 最小的 UEFI 定義，依規格自行撰寫，不需要 EDK2 |
| `dtre_console.h` | DTRE 提供的協定（取自 DTRE）/ the protocol DTRE offers |
| `tk.c` | 測試程式，給 `tests/uefitest.py` 用 |

## 建置

```
make uefi                       # clang + lld-link → build/uefi/UEFIME.EFI（約 39 KB）
make sources-all uefi-font      # → build/uefi/FONT.HPK（20,451 個寬字，約 880 KB）
```

## 使用

把下面的檔案放在同一個目錄（例如 `\EFI\DIME\`），然後在 Shell 執行 `load \EFI\DIME\UEFIME.EFI`：

- **`UEFIME.EFI`**：驅動程式本體。
- **`PHRASE.DTB`、`ASSOC.DTB`**：注音詞庫和聯想詞，用 `make tables` 或 `tools/dimec.py` 產生。UEFI 不需要 `--charset`，可以用完整的 Unicode 字表。
- **`FONT.HPK`**：HII 字型。沒有這個檔，大部分韌體的主控台畫不出中日韓文字。
- **`UEFIME.CFG`**：可省略。一行一個設定：
  - `/N`：不載入注音；
  - `/A`：用 asdfghjkl; 選字；
  - `/T`：改用 Shift+Space 切換中英；
  - 其他行是表格檔名，會依序掛上，例如 `CANGJIE.DTB`，或是 `HIRAGANA.DTB` 後面接 `SKKDIC.DTB`。
- **`DIME.USR`**：學習表。學到新詞時自動寫回這個檔；卸載時（Shell 的 `unload`）也會存一次。

按鍵和 DOS 版一樣。另外，有些主控台（例如序列埠終端機）送不出 Ctrl+Space，所以加了兩個替代鍵：F12 切換中英，F11 換輸入法。

## 實作重點

- **就地掛勾 ConIn**：不替換 `gST->ConIn` 指標，而是直接改主控台 ConIn 協定裡的函式指標和 `WaitForKey`。原因是 Shell 每執行完一個指令，就會把 `gST->ConIn` 還原成它記住的值，只換指標的話，`load` 一結束就失效。
- **按鍵來源**：原始按鍵從 ConsoleInHandle 的 SimpleTextInputEx 讀，才拿得到 Ctrl／Alt 狀態；沒有 Ex 的時候，從字元推測有沒有按 Shift。
- **寬字顯示**：寬字前面要先輸出 WIDE_CHAR（FFF1h），主控台才會讓它佔兩格。

## 已知限制

第一、三點在沒有 DTRE 時才有；先 `load DTRE.EFI` 再載入 UEFIME，指令列不會重疊，組字列有獨立的一列，也不需要 `FONT.HPK`。
`python3 tests/uefidemo.py --dtre <DTRE.EFI 和 DTRE16.DFB 的目錄>` 可以在 QEMU 裡截圖確認。

- **Shell 指令列重疊**：Shell 的指令列編輯器是一個字一個字輸出的，沒有切換寬字，所以中文在指令列上會重疊。送出的指令和指令的輸出都正確，例如 `echo` 印出來的字是對的。這是 Shell 的行為，輸入法沒辦法替它處理。
- **只能送 BMP 的字**：UCS-2 送不了 BMP 以外的字，例如漢喃第 2、3 平面的字，這些字會送出 U+FFFD。
- **組字列可能被捲走**：組字列畫在最後一列，畫面捲動時會一起捲上去，下一次按鍵才會重畫。

## 驗證

- **端對端差異測試**：`tests/uefitest.py` 在 QEMU＋OVMF 裡，用 Shell 的 `load` 載入測試版驅動程式，經由 QMP 送出真正的 PS/2 按鍵。驅動程式會記下每個原始 EFI 按鍵，以及之後的組字列；host 版用同一份程式重播這些按鍵，逐鍵比對組字列和程式收到的字。注音、倉頡＋簡易（含中英切換與換輸入法）、韓文＋漢字、假名＋SKK 四種組合 16 組，全部相同。
- **截圖示範**：`tests/uefidemo.py` 在 Shell 裡打 `echo 我是台灣人臺灣` 並截圖。

以上都只在 QEMU 上測過，還沒有在實機的韌體上測試。
