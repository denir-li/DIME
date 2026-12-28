<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 Haiku 前端

[English](README.md) | **正體中文**

Haiku 的輸入法附加元件（input_server method）。組字直接 inline 顯示在程式裡：組字中的字串加上底線，分段由 dime 的 preedit 段落決定。候選字顯示在游標下方的小浮動視窗。

<table><tr>
<td><img src="../../docs/images/haiku-bopomofo.png" alt="注音" width="400"></td>
<td><img src="../../docs/images/haiku-japanese.png" alt="日文" width="400"></td>
<td><img src="../../docs/images/haiku-korean.png" alt="韓文" width="400"></td>
</tr><tr>
<td>注音：行內組字與候選字</td>
<td>日文，使用 Mozc 辭書</td>
<td>韓文，轉換漢字</td>
</tr></table>

QEMU 裡的 Haiku，程式是 StyledEdit（畫面有裁切）。

| 檔案 | 內容 |
|---|---|
| `DimeMethod.cpp` | `BInputServerMethod` 子類別、候選字視窗、接收游標位置回覆的 looper |
| `hkglue.c` | 純 C 的部分：把 B_KEY_DOWN 的欄位轉成按鍵，再經過 `efikey.c` 和 `doskey.c`，所以按鍵對應和 DOS、UEFI、U-Boot 版是同一份程式；並把 dime 的狀態轉成 inline 組字事件（STARTED、CHANGED、STOPPED） |
| `Makefile` | 在 Haiku 上建置與安裝 |

## 安裝（在 Haiku 上）

```
cd frontends/haiku && make && make install
```

先把字表放進 `~/config/settings/dime/`（沒有字表時輸入法不會載入），再安裝。`input_server` 會自動載入新檔，更新時再執行一次 `make install` 就好，不必重啟；更新時如果正在用 dime，會先切回 Roman，再從選單選一次即可。

不要自己用 `cp` 覆寫已安裝的 `dime`：`input_server` 正在使用那個檔案，會當掉，鍵盤和滑鼠也跟著失效。

字表目錄裡放：

- **`PHRASE.DTB`、`ASSOC.DTB`**：注音詞庫和聯想詞。Haiku 是 UTF-8，不需要 `--charset`。
- **`dime.cfg`**：可省略，格式和 UEFIME.CFG 相同：`/N`、`/A`、`/T`，其他行是表格檔名。
  最多 6 個字表（含注音詞庫和聯想詞）。轉換表要緊接在它的輸入法後面：`HIRAGANA.DTB` 之後放 `SKKDIC.DTB` 或 `MOZC.DTB`，`HANGUL.DTB` 之後放 `HANJA.DTB`。
- **`DIME.USR`**：學習表，學到新詞時會自動寫回。

裝好後，從 Deskbar 的輸入法選單選「dime」，或按 Alt+Space。重新開機後要再選一次。

**工作列圖示**：藍底是目前的輸入法（注、倉、五、拼、ひ、カ、한、漢…），灰底「英」是英數。

**按鍵**：中英切換是 Ctrl+Space 或 F12，換輸入法是 F11。Haiku 預設把 Alt 當成 Command 鍵，加詞用 Alt+2～8。

## 驗證

- **編譯檢查**：用 Haiku 原始碼裡的標頭檔（headers/os、posix 等），以 host 的 g++ 做 `-fsyntax-only` 檢查，沒有錯誤。
- **host 測試**：`tests/hktest.c` 加上 `tests/hkcheck.py`。同一串隨機按鍵分別送給 Haiku 的組字事件產生器，以及和 DOSIME 2.3 比對過的 host 版，結果要一致：
  - 送出的文字相同；
  - 每個鍵之後的 inline 組字字串，等於第 26 列顯示的組字內容；
  - 事件格式正確：STARTED、CHANGED、STOPPED 的順序對，位移都落在 UTF-8 字元邊界上。

  注音、倉頡、五筆、假名、SKK、Mozc、韓文、漢喃八種組合，各 100 組、共 48,363 個鍵，全部相同。故意改壞的版本會被測出來。

- **虛擬機實測**（2026-12-25，QEMU 裡的 Haiku R1/beta5 和 R1/beta6 x86_64）：
  - 編譯、安裝、執行中更新都正常；
  - StyledEdit：行內組字、選字、送出、聯想詞、F12 和 Ctrl+Space 切換、學習表寫回；
  - Terminal 不支援行內組字，Haiku 會在下方顯示自己的輸入框，候選窗跟著它，送出正常（只在 beta5 測）；
  - `/K1`、Alt+2 加詞、候選窗靠近螢幕右邊和下緣（只在 beta5 測）；`/M` 兩版都看過。
  - 模擬關機被取消（送出系統關機時的訊息）後，候選窗會重開，可以繼續選字（只在 beta6 測）；
  - 工作列圖示、使用中更新（兩版）；倉頡、五筆、拼音、假名、SKK、Mozc、韓文與漢字、漢喃（只在 beta6 測）。

  Haiku 內建 Noto Sans CJK，不用另外裝中文字型。QEMU 沒有硬體加速時請用 `-cpu Nehalem`：用 `-cpu max` 時 beta6 的 sshd 會當掉。

`.github/workflows/haiku.yml` 可以從 GitHub 的 Actions 頁面手動執行，做編譯、安裝和載入檢查。這個流程本身還沒有在 GitHub 上跑過。

**限制**：
- 還沒在實機和 32 位元（x86_gcc2）上測過。
- 漢喃有些喃字會顯示成方框：Haiku 內建字型沒有這些字，要另外裝喃字字型；送出的字是對的。
- 工作列圖示的即時更新和「更新時先切回 Roman」用到 input_server 的內部函式（執行時才查找）。未來的 Haiku 如果改掉這些函式，dime 仍可載入，但圖示不會即時更新，更新 dime 前也要先自己切回 Roman。
- 用 `input_server -q` 重啟後，桌面列選單可能出現兩個「dime」，其中一個是殘留的舊項目；再執行一次 `make install` 或重開機就會恢復。
