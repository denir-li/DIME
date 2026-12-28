<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 EPOC 前端（FEP）

[English](README.md) | **正體中文**

EPOC 的輸入法是 FEP（Front End Processor）。這個前端的目標是 EPOC Release 5 的機器：Psion Series 5mx、Revo，以及 Oregon Scientific OsariS。它用 [ER5 C++ SDK for Linux](https://github.com/static-void/psion_cpp_sdk_linux) 建置，產生真正的 ARM 執行檔。

<table><tr>
<td><img src="../../docs/images/epoc-composing.png" alt="組字" width="420"></td>
<td><img src="../../docs/images/epoc-candidates.png" alt="候選字" width="420"></td>
</tr><tr>
<td>DIME.FEP 在 Word 裡組字</td>
<td>文件裡的字，以及下一個詞的候選字</td>
</tr></table>

模擬的 Psion Series 5mx；文件裡的中文由 DTREON 顯示。

| 檔案 | 內容 |
|---|---|
| `DimeFep.cpp` | `CCoeFep` 子類別：收鍵的控制項、送出文字、inline 組字、底部列視窗，以及 DLL 匯出（序號 1 `NewFepL`、2 `SynchronouslyExecuteSettingsDialogL`） |
| `DimeSet.cpp` | `DIMESET.EXE`：把 dime 設成系統的 FEP，或用 `off` 取消 |
| `epglue.c/.h` | 純 C 的部分。按鍵先轉成 EFI 形式，再交給 `efikey.c` 和 `doskey.c`，所以 DOS、UEFI、U-Boot、Haiku、EPOC、PalmOS 用的是同一份按鍵對應。另外負責輸出編碼、組字事件和點陣字查詢 |
| `dimefep.mmp`、`dimeset.mmp`、`bmarm/dimefep.def` | ER5 makmake 專案檔、匯出表 |
| `DimePop.cpp`、`DimeJoin.cpp` | `DIMEPOP.EXE`（彈出式輸入窗，給沒有 FEP 的機型）、`DIMEJOIN.EXE`（把分段傳的檔案接回去） |
| `build.sh`、`dime.pkg`、`DIME.CFG` | 建置腳本、SIS 安裝檔的定義、預設設定 |

## ER5 的 FEP 怎麼運作

以下依 ER5 C++ SDK 和實際測試整理。ER5 的 FEP API 和後來的 Symbian 版差很多，不能照 Symbian 的文件寫。

- **載入**：每個程式的 `CCoeEnv` 都會自己載入一份 FEP，所以每個程式都有自己的 dime 實體。檔名存在系統設定（`CDictionaryFileStore::SystemL`）的串流 `0x10001482` 裡。DLL 要放在 `\System\Fep\`，UID 必須是 `10000079 / 10001189`（`KUidFepDll8`，窄字元版）。Cone 用 `Lookup(1)` 呼叫 `NewFepL(const CCoeFepParameters&, const TDesC&)`。
- **什麼時候載入**：程式啟動時讀一次設定，之後只有收到廣播 `0x10001566`（`CCoeFepTracker`）才會重讀。內建程式在開機後約 30 秒內就全部預先啟動了，點圖示只是切到前景；所以只寫設定而不廣播，Word 等程式不會載入 FEP（0.56 以前的 DIMESET 就是這樣）。
- **前景與焦點**：`CCoeFep` 的 `NotifyOfGainingForeground`、`NotifyOfLosingForeground` 只給不跑 active scheduler 的程式用，一般程式不會呼叫，要自己登錄 `MCoeForegroundObserver`。離開前景時要在那裡送出組字：接著 Cone 會先清掉有焦點的輸入欄，才通知 `MCoeFocusObserver`，那時只能送按鍵，UTF-8 的 81、8F 等位元組會被編輯器丟掉。
- **底部列**：每個載入 FEP 的程式各有一條，層級相同，所以只有前景程式顯示，並提到最上層。
- **收鍵**：FEP 自己在程式的 control stack 放一個優先權 `ECoeStackPriorityFep` 的控制項。給 OPL 這類程式用的 `CCoeFep::OfferKeyEventL(MCharacterQueue&, …)` 也有實作。
- **送出**：
  - 編輯器支援 FEP（`CCoeEnv::FocusedFepAwareItem()`）時，用 inline 編輯直接插入文字；
  - 有字元佇列（`CharacterQueue()`）時，用它；
  - 其他情況用 `CCoeEnv::SimulateKeyEventL`。這是同步呼叫，模擬的鍵會再回到我們的控制項，所以用旗標擋掉。

  ER5 的非字元鍵從 0x1000 開始，所以 80h～FFh 都可以當一般字元送出，雙位元組字就送兩個碼。
- **inline**：用 `MFepItemSupportingFepInlineEditing` 的 Start、Update、Commit、Cancel，格式由 `MFepGetterOfFormatOfFepInlineText` 提供。組字加底線，正在轉換的段加粗。

**為什麼預設用底部列**：ER5 是窄字元版，系統也沒有中文字型，所以組字和候選字預設畫在螢幕底部，內容和 DOS 版第 26 列逐格相同，中文用 `DIMEGLY.BIN` 的點陣字自己畫。送出的字用編碼表轉成 Big5 等雙位元組。`/I` 改成 inline 組字，適合已經裝了中文字型的系統。

## 建置

```
. /path/to/er5sdk/start_epoc_sdk.sh
make sources-all && make epoc
```

產生的檔案在 `build/epoc/dist/`：`DIME.FEP`（約 50 KB）、`DIMESET.EXE`、字表、編碼表、點陣字，以及打包好的 `dime.sis`。ER5 的 makmake 要求專案放在 `$EPOCROOT` 底下，`build.sh` 會建 `$EPOCROOT/dime`，裡面用符號連結指回這個 repo。

**注意**：在 Ubuntu 上，建 SDK 需要的 `gcc-multilib` 和 `gcc-m68k-linux-gnu`（PalmOS 的 68k 測試用）會互相移除。SDK 建好之後就不再需要 `gcc-multilib`。

## 安裝與使用

1. 安裝 `dime.sis`：字表、編碼表、點陣字和 `DIME.CFG` 都只裝一份在 `\System\Fep\`，`DIMESET.EXE`、`DIMEPOP.EXE`、`DIMEJOIN.EXE` 放在 `\Dime\`。DIME.FEP 和 DIMEPOP 共用 `\System\Fep\` 的檔案：DIMEPOP 先找自己的目錄，找不到再找同一磁碟的 `\System\Fep\`，所以不用裝兩份。
2. 執行 `DIMESET.EXE`，把 dime 設成系統的 FEP。**裝了 FEP 的機器不要再開 DIMEPOP**，兩個的輸入列會疊在一起。為了避免誤開，DIME.FEP 載入時會建立全域旗標 `DimeFepActive`（所有載入它的程式都關掉就自動消失）；DIMEPOP 啟動時開得到這個旗標就顯示「DIME.FEP in use」並結束，已經在背景的 DIMEPOP 收到 Ctrl+Space 時也會放掉熱鍵、把按鍵轉給 FEP 後結束。（5mx 模擬器上驗證過，2026-12-23。）DIMESET 會發出系統的「FEP 已更換」廣播，已經開著的程式馬上重新載入；之後重開機也會自動載入。要取消就執行 `DIMESET.EXE off`。
3. 沒有完整 QWERTY 的機器（Revo 沒有數字列）可以在 `DIME.CFG` 加一行 `/K1`（倚天 26 鍵）或 `/K2`（許氏），注音就只用 a–z，見 `docs/BOPOMOFO-LAYOUTS.md`；這時 `/A` 不能用。`/K1`、`/K2` 都在 Revo 模擬器上測過（2026-12-18、12-24），實機尚未測。
4. 按鍵：
   - 中英切換：Ctrl+Space；
   - 換輸入法：Ctrl+Shift+Space；
   - 加詞：組字中按 Fn（Psion 鍵）加 2～8。5mx 的 Fn+5、Fn+6 是 `<`、`>`，用來打「，」「。」，所以那裡不能加 5、6 個字的詞；
   - 注音和標點要用 Shift 或 Fn 才打得出的符號，直接按那個組合就好。5mx：ㄥ = Shift+,、ㄤ = Fn+L、ㄦ = Fn+O、「、」= Shift+2。前端只看得到的字元，不看按了哪個修飾鍵（`ep_symbol`）。
5. 想在組字列最右邊顯示「【祐】」當標記（缺字時「【示右】」），在 `DIME.CFG` 加一行 `/M`（半形 `[祐]` 用 `/M2`），見 `docs/BAR-MARK.md`。FEP 和 DIMEPOP 都支援；DIME.CFG 只在載入時讀，改了要重開程式。Revo 模擬器上看過 `/M`。

`DIME.CFG` 的格式同 UEFIME.CFG：`/N`、`/A`、`/T`、表格檔名，另外有 `/I`（inline）、`/Cnnn`（編碼表）、`/U`（輸出 UTF-8，見下一節）和 `/Gfile`（點陣字檔名，預設 `DIMEGLY.BIN`，檔名最多 16 個字元，例如 `/GCUBIC.BIN`）。學習表 `DIME.USR` 在程式失去前景時寫回。每個程式各有一份 dime，所以最後失去前景的那個會覆蓋前面的。

### 各機型怎麼裝

| 機型 | 能用的程式 | 檔案怎麼放進去 | 建議的點陣字 |
|---|---|---|---|
| Series 5mx、Revo（ER5） | DIME.FEP（Word 等程式內）和 DIMEPOP | 安裝 `dime.sis`；或用序列埠傳檔（見 `tests/epoc/README.zh-TW.md`），再在機器上把檔案複製到 `\System\Fep\` | 螢幕 640×240（5mx）：精品點陣體 9×9 或俐方體11號；Revo 螢幕較小，建議 9×9 |
| Series 5（ER3） | 只有 DIMEPOP（ER3 沒有 FEP 機制） | 同上；DIMEPOP 放 `\Dime\`，字表放 `\System\Fep\` | 9×9 或俐方體11號 |
| OsariS（ER4） | 只有 DIMEPOP | CF 卡，或序列埠 | 螢幕 320×200，建議 7×7 或 9×9（16×16 的 DIMEGLY 太大） |
| 裝了 UniFEP 的機器 | DIME.FEP 或 DIMEPOP，加 `/U` | 同上 | 同機型 |

- **換字型**：把轉好的字檔放進 `\System\Fep\`（例如 `CUBIC.BIN`），在 `DIME.CFG` 加一行 `/GCUBIC.BIN`；不用刪掉原本的 `DIMEGLY.BIN`。字檔要用 0.28 以上版本的 `mkglyph.py` 轉，才有比例字寬表。
- **大檔分段**：線路會掉封包時，大檔可能傳到一半停住（EPOC 連線層的錯誤，見 `tests/epoc/README.zh-TW.md`），可以用 `split` 切段傳，再用 `DIMEJOIN.EXE` 接回。
- **CF 卡（5mx、Series 5、OsariS）**：直接把檔案放進卡裡，不需要傳檔。

## 和 UniFEP 一起用：`/U` 輸出 UTF-8

裝了 enfour UniFEP 的 ER5 機器，文件裡的文字是 **UTF-8**（只支援 BMP）。

`DIME.CFG` 加一行 `/U`，DIME.FEP 和 DIMEPOP 就改送 UTF-8，不需要 `CPnnn.DTB`，候選字也不再限於 Big5 收得到的字（只限 BMP；BMP 以外的字送 `?`，因為 UniFEP 不認）。UniFEP 試用期過後只剩顯示功能，這時可以用 dime 輸入，再由 UniFEP 顯示。

- 主機測試：`tests/epcheck.py` 的 `utf8` 模式，8 種輸入法全部和參考實作相同；
- 模擬的 5mx（沒有 UniFEP）：在重新命名對話框打出「日」，顯示成 `æ—¥`，也就是 UTF-8 的 E6 97 A5；
- **在 UniFEP 上測通（2026-12-22）**：Psion 618C（ROM 內建 UniFEP）的模擬器上，DIME.FEP 加 `/U`，「台灣」在檔名欄和文件內文都直接顯示成中文，見 `tests/epoc/README.zh-TW.md`。

## 和 DTRE 的 DTREON 一起用

DTRE 的 `DTREON.EXE` 讓沒有 UniFEP 的西文 EPOC（ER3、ER4、ER5）直接顯示 UTF-8 中文，同樣用 `/U`。差別是 Eikon 的編輯器還是原版，收到按鍵 81、8D、8F、90、9D、A0 會丟掉（CP1252 的不可印字元），「可」「不」「、」等字就壞了。

DIMEPOP 的處理：送出的字含有這些位元組、而且 DTREON 正在執行（全域號誌 `DtreOn` 存在）時，改成放進剪貼簿、送一個 Ctrl+V。使用者原本的剪貼簿檔先改名收好，貼完再換回來。貼完的時機不是猜時間：DIMEPOP 把自己的優先權降到比原程式低，再輪到它執行時，原程式就已經處理完了。其他情況照舊送按鍵。

模擬器測通（2026-12-23）：5mx 的 Word 與 Agenda 輸入欄、OsariS 與 Series 5 的 Word、Agenda（輸入欄與主畫面），「含理可、不現中」全部正確；打完字再按 Ctrl+V，貼出來的仍是原本的剪貼簿內容。

DIME.FEP（ER5）對支援 FEP 的編輯器用 inline 編輯直接寫入文件（`EIKEDWIN.CPP` 的 `StartFepInlineEditL`），不經過按鍵過濾，所以不用走剪貼簿。模擬器測通（2026-12-23）：5mx 的 Word 與 Agenda 輸入欄。

**一次刪掉整個漢字**（只在 DTREON 執行、而且用 `/U` 時）：編輯器以位元組為單位刪除，一個漢字原本要按 3 次。

| | Backspace | Shift+Del（往後刪） | ←、→ | 做法 |
| --- | --- | --- | --- | --- |
| DIME.FEP | 一次 | 一次 | 一次移一個字 | 用 `MFepItemSupportingFepContextInformation` 看游標旁邊的位元組，補送不足的次數；中英文狀態都有效 |
| DIMEPOP | 一次 | 仍要 3 次 | 仍要 3 次 | 看不到原程式的文字，所以送一次後等它重畫；DTREHOOK 畫到「剛好少最後一個位元組」的字會發出全域號誌 `DtreCut2` 或 `DtreCut3`，再補送。只在輸入列開著時有效 |

有選取範圍時不補送。Shift＋方向鍵選字仍以位元組為單位。DIMEPOP 的判斷有一個理論上的誤判：同一行若有 Latin-1 文字剛好是「E0～EF 接一個 80～BF」（例如 `é»`），Backspace 會多刪；這種文字在 DTREON 下本來就顯示不正確。

FEP 裡模擬按鍵要注意：`CCoeControlStack::OfferKeyL` 的走訪位置 `iKeyIndex` 是成員變數，在 FEP 的控制項裡呼叫 `SimulateKeyEventL` 之後，外層會從錯的位置繼續，原按鍵就跳過該收到的控制項（例如對話框）。所以只要模擬過按鍵，原按鍵也要用模擬的，並回傳「已處理」。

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

## 彈出式輸入法 DIMEPOP.EXE（ER3／ER4／ER5）

`DIME.FEP` 要 ER5 才能用（它用到的 FEP API 在 SDK 裡標示「Release 005 之前沒有」）。`DimePop.cpp` 是另一個前端，不用 FEP 框架，也不用 Eikon 和資源檔，只用視窗伺服器最基本的功能：

- **熱鍵**：自己的 window group 用 `RWindowGroup::CaptureKey` 搶全系統熱鍵 **Ctrl+Space**。在 ER4 上，Ctrl+Space 的按鍵碼是 0，不是空白（模擬器實測 `code=0 mod=a1`），所以 0 和空白都搶。
- **組字**：按下熱鍵時記住目前前景的程式，彈出底部列。內容和 DOS 版第 26 列相同，用 `RBackedUpWindow`，不必處理重畫，中文用點陣字檔自己畫，建議用 9×9 或 7×7。
- **送字**：送出的字（Big5 雙位元組）和輸入法沒用掉的鍵，都用 `RWsSession::SendEventToWindowGroup` 當按鍵送給原本的程式。
- **關閉**：再按一次熱鍵，或在沒有組字時按 Esc，會先送出組字中的內容，再把焦點還給原程式。Ctrl+Esc 結束程式。

字表、`DIMEGLY.BIN`、`DIME.CFG`、`DIME.USR` 放在 `DIMEPOP.EXE` 同一個目錄，例如 `D:\Dime\`。

這個做法參考了 EpocIme（Kai-Hong Chen，OPL）的概念：搶熱鍵、送鍵給原程式。程式碼是依 ER5 SDK 另外寫的。

**模擬器實測（MAME 的 OsariS，ER4）**：
1. 從 CF 卡（D:）執行 `DIMEPOP.EXE`，出現「dime: Ctrl+Space」；
2. 開 Word，按 Ctrl+Space 出現底部列「【注音】」；
3. 打 5、j、4，組字出現「助」；
4. 再按 Ctrl+Space，Word 收到「§U」，也就是 Big5 的 `A7 55`（助），用西文字型顯示。

這也證明了用 ER5 SDK 編、只用 euser、efsrv、ws32、gdi 的程式能在 ER4 上跑。後來 MAME 補上序列埠，ER5（5mx、Revo）和 ER3（Series 5）也都測過了，見下面的「測試總覽」。

## 漢字轉碼：DIMECONV.EXE
編碼互轉、繁簡、日文新字體，用法見 [docs/CONV.md](../../docs/CONV.zh-TW.md)。把 `.DCT` 放在程式旁邊或 `\Dime\`。

## 分段傳大檔：DIMEJOIN.EXE

序列埠一次傳不完大檔時（例如 2.1 MB 的 PHRASE.DTB），在電腦上用 `split -b 32768 -d -a 3 PHRASE.DTB PHRASE.DTB.` 切成 `PHRASE.DTB.000`、`.001`……，傳到 `C:\System\Fep\`，再把 DIMEJOIN.EXE 放在 C:\ 根目錄執行（System 畫面看不到隱藏的 System 目錄）。它會處理自己所在的目錄和同一磁碟的 `\System\Fep\`，依編號把各段接回原檔，接好後刪掉分段，最後顯示「joined N」。

## 驗證

- **真的用 ER5 工具鏈編譯、連結**：`DIME.FEP` 的 E32 檔頭 UID 是 `10000079 / 10001189 / 0`。map 檔的 `.data` 和 `.bss` 都是 0，沒有可寫的靜態資料（EPOC DLL 的要求）。
- **編譯時修掉的問題**（只有真的用 SDK 編譯才抓得到）：
  - SDK 的 GCC 3.0 遇到 C++ 的 `typedef struct x x;` 會當掉，`dime.h` 改成在 C++ 只寫 `struct dime_ctx;`；
  - SDK 用 `-nostdinc` 建置，沒有 `<stddef.h>`，`offsetof` 改用核心自己的巨集；
  - ER5 的 `CCoeControl` 只有 `SetExtentL`，沒有 `SetExtent`。
- **host 測試**：`make test-epoc` 跑 `tests/eptest.c` 和 `tests/epcheck.py`，把 C 的部分和 DOSIME 2.3 比對過的 host 版逐鍵比對，分 Unicode inline、窄字元 inline、窄字元 bar 三種模式。八種引擎各 100 組、共 145,089 個鍵，全部相同；故意改壞的版本也都被抓到。

## 測試總覽（2026-12-17）

全部是在 MAME 模擬器上用英文版 ROM 測的（沒有中文字型，所以送進 Word／Sheet 的字顯示成 Big5 位元組，例如「日」是「¤é」、「助」是「§U」；輸入法自己的列用 DIMEGLY 點陣字，中文正常）。實機測試還沒做。

| 項目 | OsariS（ER4） | Series 5mx（ER5） | Revo（ER5） | Series 5（ER3） |
|---|---|---|---|---|
| 放檔案進去 | CF 卡或序列埠＋plptools（見下） | 序列埠＋plptools | 序列埠＋plptools | 序列埠＋plptools |
| DIMEPOP 倉頡（a → 1日 2曰 → ¤é） | ✓ | ✓ | ✓ | ✓ |
| DIMEPOP 注音（5j4 → 助 → §U） | ✓ | — | — | — |
| DIME.FEP 倉頡（Word） | 不支援（要 ER5） | ✓ | ✓（a → 【選字】1日 2曰 → ¤é） | 不支援（要 ER5） |
| DIME.FEP 注音＋詞庫＋聯想 | 不支援 | ✓（助 →【聯想】理、學貸款…） | — | 不支援 |
| `/U` UTF-8 輸出（UniFEP 用） | — | ✓（E6 97 A5） | — | — |
| DIMEJOIN 接分段 | — | ✓（joined 3） | ✓ | ✓（修正後；原版會 KERN-EXEC 3） |
| 小字型 9×9 | — | ✓ | ✓ | ✓ |
| DIME.CFG 的 `/G` 指定字檔 | ✓（DIMEPOP，用 7×7） | ✓（DIME.FEP 用俐方體；DIMEPOP 用 7×7） | ✓（DIME.FEP，用 7×7） | ✓（DIMEPOP，用 7×7） |
| DIMEPOP 共用 `\System\Fep\` 的字表和字檔 | ✓ | ✓ | 不適用（Revo 用 FEP） | ✓ |
| DIME.FEP 和 DIMEPOP 同時開著 | — | ✓ 自動讓位（DIMEPOP 不啟動或關閉，2026-12-23） | — | — |
| 俐方體11號＋比例字寬 | — | ✓（FEP 選字列，L3 補測） | — | ✓（L3） |
| 開機時的序列埠選項（BIST） | — | 兩種都正常開機 | 「Factory test jig」會進 BIST V1.03F | — |

OsariS 也可以用序列埠傳檔了（MAME 補上序列埠，`mame-osaris-serial.patch`）：用序列埠把 DIMEPOP、CP950、CANGJIE（分 3 段）、DIMEGLY 傳進去，DIMEJOIN 接回後，DIMEPOP 的列顯示【選字】1日 2曰，和用 CF 卡一樣。OsariS 的序列埠比較慢（約 400～1000 cps），157 KB 的 CANGJIE.DTB 單檔傳到一半會停，要分段。

「—」是還沒測，不是不能用。傳檔的限制：單一檔案超過約 190～450 KB（看機型和速度）時 Psion 會只收不送，請分段傳再用 DIMEJOIN 接回；卡住時重開 ncpd 就能恢復（見 `tests/epoc/README.zh-TW.md`）。

## 限制

**還沒上實機。** Linux 版 SDK 只能編 ARM（MARM），不能編 WINS。上實機時要確認：

- `DIMESET.EXE` 能從系統畫面執行，設定後新開的程式會載入 dime；
- 底部列的位置和反白顯示；
- `SimulateKeyEventL` 送雙位元組字到不支援 FEP 的控制項時，結果是否正確；
- Psion 鍵是否是 `EModifierFunc`。

## Big5 以外的字

`tools/extphrase.py` 產生的 `PHRASE.DTB` 和 DTRE `tools/mkfonts.py --ext` 產生的 `DIMEGLY.BIN` 直接取代原檔即可；要搭配 `/U`。
`build.sh` 把候選字上限設為 200（最忙的音節有 181 字），所以 `DIME.FEP`、`DIMEPOP.EXE` 也要換新。
字型檔缺字時，候選字會顯示成空白，所以字庫和字型要一起換。
模擬器測過：5mx（DIME.FEP、DIMEPOP）、OsariS、Series 5，Revo（DIME.FEP、DIMEPOP），打字、選「堃」都正常，前三台也測過存檔重開；實機未測。
