<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 PalmOS 前端（DimePad）

[English](README.md) | **正體中文**

Palm OS 3.5 以上的 68k 程式（不支援 3.5 以下；作者的真機是 TRGpro，Palm OS 3.5.3）；Palm OS 5 的 ARM 機器透過 PACE 執行。

<table><tr>
<td><img src="../../docs/images/palmos-dialog.png" alt="系統模式對話框" width="260"></td>
<td><img src="../../docs/images/palmos-address.png" alt="通訊錄" width="260"></td>
<td><img src="../../docs/images/palmos-os5.png" alt="Palm OS 5" width="260"></td>
</tr><tr>
<td>系統模式的對話框，下方是聯想詞</td>
<td>送進內建通訊錄的字（由 DTRE 顯示）</td>
<td>Palm OS 5 上的同一個對話框</td>
</tr></table>

模擬的 Palm Vx（Palm OS 3.5.3）和 Tungsten E2（Palm OS 5.4.7）。

## 兩種用法

**系統模式**：在選單選 System Mode On/Off 打開，之後在任何程式的文字欄位點 Graffiti 區的鍵盤鈕，就會出現 dime 的組字對話框。打完按 Done，字會插進原本的欄位，取代選取的文字；按 ABC 改用系統原本的鍵盤；按 Cancel 放棄。輸出的編碼跟隨 DTRE 的設定（Big5 或 UTF-8）；沒有 DTRE 時是 Big5。Palm OS 3.5～4.x 的做法是換掉系統呼叫 `SysKeyboardDialog`：

- **常駐的小函式**：它在呼叫者的程式裡執行，不碰全域變數，也不用字串常數。它記下目前的欄位，再用 `SysAppLaunch`（帶 `sysAppLaunchFlagNewGlobals`）叫起 DimePad。所以 dime 的核心和畫面都在 DimePad 自己的全域變數環境裡跑，不受呼叫者影響。
- **留在記憶體**：裝上時鎖住 DimePad 的 code #1，並用 `DmDatabaseProtect` 保護資料庫，所以 DimePad 結束後這個小函式仍然可以呼叫；同時把原本的位址存在 Feature 裡。
- **防止重入**：對話框開著時，再點鍵盤鈕會直接用原本的鍵盤。
- **重設後**：軟重設會清掉系統呼叫修補，所以 DimePad 在 `sysAppLaunchCmdSystemReset` 時依偏好設定自動裝回。
- **取消**：在選單再選一次，就會還原系統呼叫、解鎖並解除保護。如果之後有別的程式又換過這個呼叫，dime 就不去動它。

**Palm OS 5 的系統模式**：OS 5 不支援修補系統呼叫，改用公開的通知 `sysNotifyVirtualCharHandlingEvent`（系統處理虛擬字元前先通知，把 `handled` 設成 true 就不再往下處理）。
- **廣播中不開對話框**：處理函式只建立一個不顯示的表單、排一個事件就返回；事件經原程式的 `FrmDispatchEvent` 回到 dime 時廣播已結束，才開對話框。其餘流程和 3.5～4.x 相同。
- **只在點鍵盤鈕（abc、123）時有作用**。程式自己呼叫 `SysKeyboardDialog`（例如 Edit 選單的 Keyboard）時，會開系統原本的鍵盤。沒有 Graffiti 區的機種（例如 Treo）沒有這個鈕，請用記事本。
- **已在模擬的 Tungsten E2（Palm OS 5.4.7）上驗證**，見 [tests/palm/README.zh-TW.md](../../tests/palm/README.zh-TW.md)。還沒有在實機上跑過。

**沒有 Graffiti 區的 4.x 機種（例如 Fossil Wrist PDA）**：點標題列開選單，選 Edit → Keyboard 就會叫出 dime。

**AlphaSmart Dana**：dime 用滿整個 560×160 畫面，橫式、直式都可以，也接受 Dana 的實體鍵盤。在文字欄位按選單鍵，選 Edit → Keyboard 叫出來。寬螢幕支援是由 `DimePad.rcp` 裡的 `wTap` 資源宣告，組字對話框由系統自己置中。AlphaWord 沒有這個選單項目。只在模擬器測過（ROM 1.5）。

![Dana 的 dime 主畫面，用實體鍵盤打字、選字（PHEM64 模擬器，ROM 1.5）](../../docs/images/palmos-dana-main.png)

*Dana 的 dime 主畫面，用實體鍵盤打字、選字（PHEM64 模擬器，ROM 1.5）*

![在 Dana 的記事本裡用組字對話框輸入；記事本裡的中文由 DTRE 顯示（PHEM64 模擬器）](../../docs/images/palmos-dana-memo.png)

*在 Dana 的記事本裡用組字對話框輸入；記事本裡的中文由 DTRE 顯示（PHEM64 模擬器）*

3.5～4.x 的做法參考了 PalmIME（PIL 討論區，2002–2003）的概念：PalmIME 換掉的也是鍵盤對話框。PalmIME 沒有明定授權，所以這裡沒有使用它的任何程式碼，是依公開的 Palm OS SDK 另外寫的。

**螢幕鍵盤**：dime 主畫面和系統模式對話框都有 4×12 的螢幕鍵盤（單格 13 px，寬 156 px），不需要 Graffiti 或外接鍵盤就能打字：
- **注音版面**：鍵面是點陣字（取自精品點陣體 9×9，OFL-1.1，見 NOTICE），右上角的小字母是對應的實體鍵（3×5 點陣）。大千、倚天 26、許氏三種排列共用這張鍵盤。
- **英文版面**：右下角按鈕依序循環 BPMF → abc → ABC，後兩者直接輸入 ASCII。
- **標點**：右側 ，。、？！：；；其中「；」是直接送全形字元。
- **候選字**：直接點底部列的候選字就能選字。
- **功能列**：Space、Bksp、Enter，加上版面切換。
- 選單 Soft Keyboard On/Off 可隱藏。細節見 `docs/SOFTKBD.md`；TRGpro 實機測試清單見 `docs/TRGPRO-TEST.md`。

**記事本**：所有版本都能用。用 Graffiti 或鍵盤組字，打好的字用選單 Copy All 以 Big5 雙位元組複製到剪貼簿，再貼到其他程式。

兩種用法的組字和候選字都畫在底部（內容和 DOS 版第 26 列相同），中文用 `DIME GLYPH` 的 16x16 點陣字自己畫，所以西文 Palm OS 也看得到。寫進其他程式的字能不能正確顯示，要看那個程式和系統的中文支援，例如 GBKOS 或 Acer 的中文 Palm OS。

| 檔案 | 內容 |
|---|---|
| `DimePad.c` | 程式本體：資料庫、畫面、事件、選單、學習表 |
| `pmcore.c/.h` | 純 C 的部分：<br>• 跨記錄讀取字表（`pm_read`）<br>• keyDownEvent 轉成按鍵碼（`pm_key`），之後經過 `epglue.c`、`efikey.c`、`doskey.c`，六個前端用同一份按鍵對應<br>• 記事本的文字，倒退鍵不會切開雙位元組字<br>• 底部列換列 |
| `DimePad.rcp`、`DimePadRsc.h` | PilRC 資源（英文介面） |
| `Makefile`、`dime.def` | prc-tools-remix 建置（兩個 code 資源）|
| `palmsect.h` | 核心 API 帶 section 屬性的宣告（`tools/palmsect.py` 產生）|
| `coremem.c` | 核心段自己的 `memcpy` |

## 資料庫

字表不能整個讀進 Palm 的記憶體，而 PDB 每筆記錄最多 64 KB。所以 `tools/dtb2pdb.py` 把每個檔案切成固定大小的記錄（預設 32 KB，2 的次方）：

- **算位置**：裝置上用「位移 >> shift」算出在第幾筆，不需要 68000 沒有的 32 位元除法。
- **跨記錄**：dime 的一次讀取可能跨過記錄邊界，由 `pm_read` 拆開讀。
- **位元組順序**：字表用大端序（`make palm-pdb`、`dimec.py --be`）。

| 資料庫 | 種類 | 說明 |
|---|---|---|
| `DIME PHRASE`、`DIME ASSOC` | `Dtbl` | 注音詞庫、聯想詞；先載入，其他 `Dtbl` 依名稱排序 |
| `DIME CP950` | `Dcpg` | 編碼表；偏好設定可改成 936、932、949 |
| `DIME GLYPH` | `Dgly` | 點陣字，以 Big5 碼排序：`mkhiifont.py --epoc --native` |
| `DIME USER` | `Dusr` | 學習表，程式結束時寫回 |

`make palm-pdb` 會在 `build/palm/pdb/` 產生 `PHRASE.PDB`、`ASSOC.PDB`、`CP950.PDB`、`GLYPH.PDB`，用 HotSync 或模擬器裝進去即可。

**操作**：
- **中英切換**：選單 Chinese/English（Graffiti 指令筆畫加 T），或點底部列左邊。
- **換輸入法**：指令筆畫加 N。
- **加詞**：Phrase 選單，或指令筆畫加 2～5。
- **選字、翻頁**：數字選字；翻頁用上下捲鍵或五向鍵。

**資源**：程式碼約 39 KB，超過 m68k 單一程式碼段的 32 KB，所以拆成兩個 code 資源：前端在 code #1，核心在 code #2（"dimecore"），做法見 `palmsect.h` 與 `docs/PALM-BUILD.md`。動態記憶體用量：
- dime context 18 KB（在 Palm 單一記憶體塊 64 KB 的上限內）；
- App 結構約 5 KB；
- 點陣字和字表都從記錄讀，不佔動態記憶體。

## 轉碼與貼上
選單 Convert 做繁簡和日文新字體轉換，Edit → Paste 貼上剪貼簿；表格與限制見 [docs/CONV.md](../../docs/CONV.zh-TW.md)。

## 小字型：精品點陣體 7×7、9×9，俐方體11號

16×16 的字在 PDA 的小螢幕上太佔空間。`tools/mkglyph.py` 可以把精品點陣體（BoutiqueBitmap，SIL OFL 1.1）、俐方體11號（Cubic 11，SIL OFL 1.1）這類「外框其實是方塊」的 TrueType 字型轉成 DIMEGLY2 點陣字檔。格子大小記在檔頭，並且含有窄字 ASCII。

| 字型 | 格子（寬字） | ASCII 寬（比例） | Big5 收字 |
|---|---|---|---|
| 7×7 | 8×8 | 2～7 | 10,009 / 13,752 |
| 9×9 | 10×11 | 4～8 | 8,102 / 13,752 |
| 俐方體11號（字身 11×11） | 13×14 | 4～10 | 7,382 / 13,752 |
| 夜照飛 16（DIMEGLY1） | 16×16 | 系統字型 | 全部 |

**轉換是無損的**：工具先找出字型的像素格（7×7 是 2048/256、9×9 是 1000/100，em 剛好 8 點和 10 點），在這個大小用 FreeType 單色點陣化，再用外框的掃描線填色獨立重算一次。兩個結果必須逐點相同，不在格點上的字會略過並列出數目。實際轉換時，三套字型的每個字都相同。格子大小跟著實際墨跡：墨跡超出格子的字會讓轉換停下來，不會默默裁掉。舊版的 9×9 格子是 10×10，會裁掉 21 個字的上緣（例如 ご 的濁音點、Й 的短音符號、框線），現在改成 10×11。ASCII 用比例字寬：字型的英數字前進寬度不一樣時，`mkglyph.py` 會在檔頭後面加一個 96 位元組的字寬表（DIMEGLY2 flags bit1，20h～7Fh 每字一個寬度），畫字和換列都照表前進（`ep_cellw`），轉檔時也檢查每個字的墨跡都在自己的寬度內。三套字型的 ASCII 其實都是比例字寬：7×7 是 2～7 點、9×9 是 4～8 點、俐方體是 4～10 點（俐方體排「【選字】1日 2曰 3Willow Mill 123」從等寬的 278 點縮成 194 點）。要等寬可以加 `--mono`。沒有字寬表的舊字檔照舊用等寬，16×16 的 DIMEGLY1 不受影響。

`make glyphs BB7=… BB9=… CUBIC11=…` 會產生下列檔案：
- EPOC 用的 `DIMEGLY-9x9.BIN`、`DIMEGLY-7x7.BIN`、`DIMEGLY-11.BIN`（以 Unicode 排序）；
- PalmOS 用的 `GLYPH-9x9.PDB`、`GLYPH-7x7.PDB`、`GLYPH-11.PDB`（以 Big5 碼排序，資料庫名稱都是 `DIME GLYPH`）。

要換字型，就用這些檔取代原本的點陣字檔。

**限制**：字型沒收的字畫成方框，例如 9×9 少了約四成的 Big5 字，候選清單裡可能會出現方框。

**授權**：字型是 OFL。DIME 只附轉換工具，不附轉好的檔案。轉出來的檔案若要散布，請附上字型的 OFL.txt，檔名和說明不要使用字型的保留名稱（BoutiqueBitmap、精品點陣體、精品点阵体）。

## 驗證

- **host 測試**：`make test-palm` 跑 `tests/pmtest.c` 和 `tests/pmcheck.py`。字表用大端序的 PDB，透過 `pm_read` 讀取；按鍵只留 Palm 上有的，再和 DOSIME 2.3 比對過的 host 版比對三件事：
  - 底部列逐格相同；
  - 送出的文字相同；
  - 記事本內容正確。

  結果：
  - 32 KB 記錄、每種引擎 100 組，共 47,552 個鍵，全部相同；
  - 1 KB 記錄（讀取常常跨好幾筆）、每種 30 組，全部相同。
- **68k 實際執行**：`make test-palm-m68k` 把同一套 C 程式碼用 `m68k-linux-gnu-gcc -m68000` 編成 68000 指令，在 qemu-m68k 上跑，也就是大端序 CPU 讀大端序字表。32 KB 和 1 KB 記錄都和 host 版逐鍵相同。
- **16 位元 int**：核心、`doskey.c`、`efikey.c`、`epglue.c`、`pmcore.c` 都用 Open Watcom 16 位元（`-wx -we`）編譯過，沒有警告。這個檢查抓到 `epglue.c` 兩個只有在 16 位元 int 時才會出現的有號、無號比較，已經修正。
- **確認測試會失敗**：故意做了兩個改壞的版本，都被測出來：
  - `pm_read` 不在記錄邊界拆開；
  - 倒退鍵以位元組刪除（會把雙位元組字切成兩半）。
- **`DimePad.c`**（含系統模式）：用 Palm OS SDK 5r3 的標頭檔做語法檢查（`m68k-linux-gnu-gcc -fsyntax-only -Wall -Wextra`），沒有錯誤也沒有警告。

## 限制

已用 prc-tools 建置，並在 CloudpilotEmu 的 Palm Vx 3.5.3 等機型上測過，結果見 `docs/PALM-BUILD.md`。**還沒上實機**，要在實機確認的項目：

- 系統模式：常駐的小函式在別的程式裡被呼叫、子程序啟動、`FldInsert` 寫回、重設後自動裝回；
- `BmpGetBits` 畫字；
- `DmResizeRecord` 寫回學習表；
- Graffiti 的指令筆畫對應到選單。

16x16 的字在 160 點寬的螢幕上一列只有 10 個字。之後可以加 12x12 字型，一列 13 個字。
