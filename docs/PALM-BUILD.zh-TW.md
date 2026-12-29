<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Palm OS：建置 dime.prc 與參考資料筆記

[English](PALM-BUILD.md) | **正體中文**

## 工具鏈

在 Linux 上從原始碼編（2026-12-18 實測，Ubuntu 的 gcc）：

| 工具 | 來源 | 編法 |
|---|---|---|
| m68k-palmos-gcc 2.95.3、binutils、multigen、build-prc | prc-tools-remix | `configure --enable-targets=m68k-palmos --enable-languages=c`，`make -j1 MAKEINFO=true`（`-j2` 會在 libc 的 `mown-gp` 目錄卡住）；`make install` 只有文件那一步失敗，`build-prc`、`multigen` 等從 `build/tools/` 複製即可 |
| PilRC | jichu4n/pilrc | 直接 `gcc -fcommon -DSIZEOF_INT=4 -DSIZEOF_LONG=8 -DSIZEOF_CHAR_P=8 *.c`；沒有這三個定義時，64 位元主機上 `CbEmitStruct` 會斷言失敗 |
| Palm OS SDK 5r3 | jichu4n/palm-os-sdk | `palmdev-prep <palmdev 目錄>` |

之後 `make palm`（或 `make -C frontends/palmos`）產生 `dime.prc`（約 40 KB）。

## 兩個 code 資源

m68k 的相對跳躍只有 ±32 KB，dime 約 39 KB（`-Os`：前端 17 KB、核心 22 KB），所以拆兩段：

- **核心不用改原始碼**：核心的物件檔在連結前用 `objcopy --rename-section .text=dimecore` 整段搬到第二段。核心內部的呼叫都是同段的相對跳躍，所以仍然正確。
- **前端看到帶屬性的宣告**：`palmsect.h`（`tools/palmsect.py` 從 `dime.h` 產生）把每個公開函式重新宣告成 `__attribute__((section("dimecore")))`，前端每個 .c 用 `-include palmsect.h` 編譯。GCC 因此產生「從 A5 全域區取段位址＋偏移」的跨段呼叫。少了這個宣告的呼叫會跳到錯的段，所以檢查過：前端指向核心的重定位沒有任何 `DISP16`，核心的重定位全部指向核心自己。
- **memcpy**：GCC 複製結構時自動呼叫 `memcpy`，libc 那份在主程式段，核心叫不到；所以核心裡的 `memcpy` 改名成 `dime_core_memcpy`，由 `coremem.c`（也放在核心段）提供。核心沒有其他外部依賴（沒有 `__mulsi3` 之類，32 位元乘法用 `dime_mul32x16`）。
- **沒有全域變數的時候不能跨段**：系統模式的常駐小函式（`KbdStub`、`ActiveField`）、重設時的 `SysModeInstall`、`PilotMain` 都在主程式段，檢查編譯結果確認它們沒有用到 A5；核心只在一般啟動和帶新全域變數的子程序裡呼叫。
- **全域資料**：12 位元組 `.data`（選單用的排列名稱指標表）和 8 位元組 `.bss`（multigen 的兩個段指標），都只在有全域變數時使用。

核心以後長大，兩段各自還有 32 KB 的上限；再不夠可以把核心拆成更多段（每個引擎一段）。

## 三個 ROM 的意義

| 機種 | Palm OS | 螢幕 | 現況 |
|---|---|---|---|
| Handera 330 | 3.5 | 240×320（Handera 自己的 VGA 延伸） | 可以跑；目前畫面固定用 160×160 的區域 |
| TRGpro | 3.5.x（ROM 內是 3.5.0 加 3.5.2 更新；作者的真機跑 3.5.3） | 160×160 | 目標機種；已在模擬的 TRGpro 上測過（Cloudpilot 要補硬體定義，見下），真機尚未測試 |
| AlphaSmart Dana | 4.x | 560×160，全鍵盤 | 可用滿整個畫面，橫式、直式皆可：以 `'wTap' 1000` 資源（值 1）宣告支援寬螢幕，用 `WinGetDisplayExtent` 取寬度 |

## 參考專案筆記（只看概念，不用程式碼）

| 專案 | 授權 | 可借鏡的概念 |
|---|---|---|
| PocketIME（osfans、CocoaBob 兩份） | **沒有授權聲明**（只有 Palm SDK 範本的版權行），視同保留所有權利 | Palm OS 5 用的系統輸入法做法：註冊 `sysNotifyEventDequeuedEvent` 通知攔按鍵，以 DA（Desk Accessory）或彈出表單顯示組字窗，用 `FldInsert` 寫回目前的欄位；也有自造詞表單。這是我們「系統模式」在 OS 5 上的可能替代（OS 5 不能修補系統呼叫）。注意它是用 CodeWarrior（`.mcp`）建置，原始碼 9,600 行在一個檔 |
| DanCE（Dana's Chinese Editor） | **GPLv2**（衍生自 SiEd-Dana） | 不能拿程式碼進 Apache-2.0／BSD-2-Clause-Patent 的 dime。概念：`'wTap'` 資源取得 560 寬、開表單時用 `WinGetDisplayExtent` 把視窗設成整個螢幕（註解說 POSE 不一定回報 Dana 的寬度，所以它直接撐到 560）；組字列和狀態列合併在底部，最右邊顯示「中／EN」，和 dime 的【祐】標記位置相同；字型放在 PDB；Dana 的 SDK 標頭（`include/dana/`，AlphaSmart 版權）。 |

## 模擬器測試

CloudpilotEmu 原生版 + Handera 330 ROM；步驟與截圖見 [tests/palm/README.zh-TW.md](../tests/palm/README.zh-TW.md)。`stack=6144`（dime.def）。
發現並修掉的當機：`BmpGetDimensions` 傳 NULL（OS 3.5 不接受）。

## 使用條件

**只支援 Palm OS 3.5 以上。** 作者手邊唯一還能正常運作的 Palm OS 機器是用乾電池的 TRGpro（Palm OS 3.5.3），所以不考慮、也不測試 3.5 以下的環境（不降版本門檻，也不為 3.0～3.3 重寫 `BmpCreate`／`BmpGetBits`）。程式開頭會檢查 ROM 版本，低於 3.5 時顯示 RomAlert 後離開。

## TRGpro ROM（TRG-ROMtest1.ROM）

- 這個檔案跟先前上傳的 Handera-TRGpro.rom 完全相同（MD5 5c10ee39569acf0c49921aeb61d16f40，2,389,428 位元組）。
- 內容：System 資料庫 v. 3.5.0，加上 "Update 3.5.2"（v. 3.5.2）；有 TRG 的 CFPro／CFBackup／BigHAL 等資料庫。所以是 Palm OS 3.5 系，符合門檻。作者機器上的 3.5.3 版本號從這個 ROM 看不出來（可能是機器上另外裝的更新）。
- 模擬：CloudpilotEmu 把 TRGpro 的定義關掉了（原始碼 `#if 0 // CSTODO`），這個 ROM 用 `HandEra330` 開機時會在 `EmSPISlaveADS784x`（數位板）斷言失敗；本機暫時把那個斷言改成回傳 0x0FFF 後，可以不當機，但螢幕全黑；`HandEra330c` 則回報 "deviceId not supported by ROM"。所以當時 **TRGpro 沒有在模擬器上測成功**（後來補上硬體定義已可開機，見 DTRE 的 `docs/palm-emulator.md`），160×160 版面只靠 Handera 330 的 160×160 區域間接涵蓋，要在真機上確認。

## 螢幕大小與啟動器

**dime 沒出現在啟動器的 Main 分頁**：不是程式的問題。新裝的程式的類別是 Unfiled，啟動器預設顯示 Main；右上角的類別選單選 **All**（或 Unfiled）就看得到（Handera 330 / ROM 3.5.2 已確認）。也可以用選單 Category 把 dime 移到 Main。
另外補了圖示：`icon.bmp`（32x22）和 `smallicon.bmp`（15x9），由 `DimePad.rcp` 的 `ICON` / `SMALLICON` 編進 dime.prc（tAIB 1000、1001）；之前沒有圖示，啟動器會用預設圖示。

**螢幕大小**：`AppStart` 用 `WinGetDisplayExtent` 取得實際螢幕大小，主畫面的寬度和底部列的位置都跟著它走（螢幕鍵盤置中、記事本與底部列用滿寬）；螢幕比 160x160 大時，表單用 `WinSetBounds` 撐滿，系統模式的 160x160 對話框置中。160x160 的機器（TRGpro、一般 Palm）完全不走這段，行為不變（在 Handera 330 模擬器上確認過沒有退步）。
- **Dana（560x160）**：0.95 起可用，橫式、直式皆可，在 PHEM64 與 DANA-emu 上以 ROM 1.5 測過（CloudpilotEmu 沒有 Dana）。尚未在真機上測試。
- **Handera 330 的 240x320**：Handera 在相容模式下把 160x160 的畫面放大顯示，`WinGetDisplayExtent` 仍回報 160x160，所以現在還是 160x160。要用滿原生解析度得呼叫 TRG 自己的 VGA API（HandEra SDK），我手邊沒有那份 SDK，所以沒做；這不影響 TRGpro（本身就是 160x160）。

## Palm Vx 3.5.3 + GBKOS 的 ROM（vx-gbkos.rom）

使用者自己改過的 ROM：Palm Vx v3.5.3 加上 GBKOS 和 PalmIME（ROM 內建）。CloudpilotEmu 用 `--device-id PalmVx` 可以開機（要先點三下數位板校準）。
- GBKOS 程式勾選 Enable GBKOS，Char Set 選 Chinese Big5（dime 預設輸出 CP950 / Big5）。
- 在 dime 主畫面用螢幕鍵盤打 ㄊㄞˊ、點候選「台」、Enter，再選單 Copy All，貼到通訊錄的 Last name：**欄位顯示「台」**（tests/palm/palm-vx-gbkos-big5-paste.png）。也就是 dime 輸出的 Big5 位元組在 GBKOS 下能正常顯示。
- 主畫面、螢幕鍵盤在 Vx 160x160 上正常（tests/palm/palm-vx-gbkos-dime-main.png）。

### 已解決：系統模式的當機與三個相關問題
以加了呼叫堆疊回溯的 CloudpilotEmu 找到原因（2026-12-24，DTRE 對話提供的修補）：
- **`Line:4450, Invalid chunk ptr`**：子程序結束前的 `FldInsert` 把游標點亮，系統把游標底下的畫面存在子程序的記憶體；子程序一結束就收回，下次閃爍（`InsPtCheckBlink` → `WinRestoreBits`）便當機。和按鈕、有沒有打字、GBKOS 都無關。
- **`Line:4359, Free handle`**：空欄位的 `FldInsert` 會配置文字區塊，在子程序裡配置的同樣會被收回。
- 兩者的修法：子程序只交回文字，由 `KbdStub` 在原程式裡插入；開對話框前先關掉游標。
- **通訊錄、行事曆、待辦沒有出現 dime**：這些程式的焦點在表格，`ActiveField` 要用 `TblGetCurrentField`。
- **ABC 沒有反應**：對話框剛關時原表單還不是作用中視窗，系統鍵盤只嗶一聲。改成排一個鍵盤按鍵，由下一輪事件開啟。
- **HandEra 330（Palm OS 4.1）對話框偏右**：該版在放大模式仍回報寬 240，被當成大螢幕而置中。改為只在 1:1 模式置中（`OneToOne`）。
- 驗證（模擬器）：Palm Vx 3.5.3 與 4.1、m515 4.1、TRGpro、HandEra 330 3.5.2 與 4.1 的內建程式和「尋找」；連續 50 次對話後動態記憶體不變；軟重設後自動裝回；GBKOS 開啟時也正常。**實機尚未測試。**
- 這裡另外用沒改過的 CloudpilotEmu 和 vx-gbkos.rom（GBKOS 未啟用）對照：0.62 在通訊錄 Look Up 欄位空白 Done 就出現 `Line:4450`；0.63 正常。0.63 在新增聯絡人的 Last name 打兩次「台灣」，內容正確（A5 78 C6 57）；ABC 開出系統鍵盤；連續開關 20 次沒有異常；軟重設後自動裝回。檢查編譯結果確認 `KbdStub`、`ActiveField` 沒有用到 A5，也沒有跨段呼叫。

### 輸出 UTF-8
DTRE 把目前的編碼公布在 Feature `('DTRE', 3)`（0 = Big5，1 = UTF-8）。dime 每次啟動或開啟系統模式對話框時讀它（`Utf8Wanted`）：是 1 就輸出 UTF-8，標題顯示「dime (UTF-8)」；沒有 DTRE 時維持編碼表的 Big5，和 GBKOS 相容。
- 記事本改存 UTF-16，貼上或交回文字時由 `pm_pad_bytes` 轉成 UTF-8；點陣字仍以 Big5 排序，畫字時用編碼表查（`Native`）。
- 驗證（模擬器）：TRGpro、m515、HandEra 330 4.1 等；匯出 MemoDB、AddressDB 檢查，「台灣」存成 `E5 8F B0 E7 81 A3`。

### Big5 以外的字
- **字庫**：`tools/extphrase.py` 在 PHRASE.DTB 補單字（`tools/extra.txt` 5,561 字：通用規範漢字表、GB 2312、HKSCS、JIS X 0208 中 Big5 沒有的漢字），其中 5,472 字有讀音。
  `python3 tools/extphrase.py PHRASE.DTB -o PHRASEX.DTB --be --chars tools/extra.txt --map STCharacters.txt --rmap JPVariants.txt`
  （需要 pypinyin；字表取自 OpenCC）。簡體、新字體沿用正體字的讀音。
  OpenCC 要用 1.2.0 以前的版本（例如標籤 `ver.1.1.9`）：之後的版本沒有 `JPVariants.txt` 了。
- **點陣字**：DTRE 的 `tools/mkfonts.py --ext` 產生 Unicode 排序的 `DIMEGLY.BIN`，用 `dtb2pdb.py --name "DIME GLYPH"` 包成 PDB。前端看第一個碼位分辨排序方式，舊的 Big5 排序檔照常可用。
- **候選字上限**：Palm 的 Makefile 設 `DIME_MAX_CAND=200`（最忙的音節 ㄧˋ 有 181 字）；其他平台要用擴充字庫時也要調高。
- **過濾**：字庫表頭 +38 記下擴充字的分數門檻，核心只對這些字呼叫 `can_output`，原字庫沒有額外負擔。輸出 Big5 時，選字結果和原字庫完全相同（4,000 鍵 x 30 組隨機比對）。
- **速度**：字庫記錄改成用到才鎖、關閉時才解開。模擬的 TRGpro（16 MHz）開 ㄧˋ 的候選清單約 0.7 秒；每次讀取都重新鎖定的話要 2～3 秒。

### 導入驗證與另一個修正（0.67）
- **字表只載入一個**（0.64 以前就有的錯誤）：`AttachTables` 搜尋字表時指定 `onlyLatestVers = true`，系統只回傳一個資料庫。PHRASE 比 ASSOC 後安裝就出現「No dime tables found」；反過來則是聯想詞、倉頡等其他字表沒有載入。改成 `false`，安裝順序不再有影響。
- 擴充字庫重新產生後驗證：+5,472 字、最忙的音節 181 字；輸出 Big5 時和原字庫比對 30 組共 120,033 鍵，全部相同。
- 模擬器（Palm Vx 3.5.3）：Big5 候選沒有 Big5 以外的字，UTF-8 多出「国、掴、帼」等；系統模式在通訊錄存成 `A5 78 C6 57 …`（Big5）和 `E5 8F B0 E7 81 A3 …`、`E6 8E B4`（UTF-8，掴）；連續開關 12 次正常。UTF-8 是用一個只設定 Feature `('DTRE', 3)` 的小程式模擬，沒有裝 DTRE 本體。

### 點選聯想詞、搭配 DTRE 本體重測（0.67 之後）
- **點聯想詞變成打注音**：聯想詞要 Shift+選字鍵，`SoftTap` 卻送出不加 Shift 的數字，點「1流」會打成ㄅ。以前聯想字表沒有載入，所以沒有發現。現在顯示聯想詞時會加上 `EP_SHIFT`。
- 模擬器（DTRE 本體＋擴充字庫，UTF-8 和 Big5）：Palm Vx 3.5.3 與 4.1、m515 4.1、TRGpro、HandEra 330 3.5.2 與 4.1，在記事本、通訊錄打「台灣」，連點兩次聯想詞成「台灣流行」，選字、寫回和「尋找」都正常；PHRASE、ASSOC 兩種安裝順序都測過。**實機尚未測試。**

### 關掉螢幕鍵盤也能點選
- `prefs.nokb` 時 `SoftTap` 一開始就返回，底部列的候選字和聯想詞不能點。現在先處理底部列的點擊，再判斷鍵盤是否顯示。
