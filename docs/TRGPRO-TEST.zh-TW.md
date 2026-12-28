<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# TRGpro 實機測試清單

[English](TRGPRO-TEST.md) | **正體中文**

對象：TRGpro（Palm OS 3.5.3，160x160，乾電池）。CloudpilotEmu 補上硬體定義後可模擬 TRGpro（見 [PALM-BUILD.md](PALM-BUILD.zh-TW.md)），
所以下面每一項都是「尚未在 TRGpro 上驗證」，請在真機上逐項確認並回報結果。

## 0. 事前準備
- 先 HotSync 備份，並確認電池電量足夠（寫入 PDB 時不要斷電）。
- 檔案在 `DIME-PALM.zip`：`dime.prc`（約 44 KB）加 `pdb/` 裡四組資料庫。
- 需要的記憶體：PDB 合計約 3.0 MB（PHRASE 2.1 MB、GLYPH 0.47 MB、ASSOC 0.24 MB、CP950 0.08 MB），
  另有 dime.prc 約 44 KB；執行時動態記憶體約 23 KB（核心 18 KB + App 5 KB）。
  TRGpro 主記憶體不夠時，先把 GLYPH 換成小字型版（`make glyphs` 產生的 `GLYPH-9x9.PDB`；大小我還沒量過）。
- 不要裝 `.DTB` / `.BIN`：那是原始檔，Palm 只裝 `.PDB` 和 `.prc`。

## 1. 安裝順序
1. 先裝 `CP950.PDB`、`GLYPH.PDB`（名稱 `DIME CP950`、`DIME GLYPH`）。
2. 再裝 `PHRASE.PDB`、`ASSOC.PDB`。
3. 最後裝 `dime.prc`。
4. 預期：啟動器多一個 "dime"（新裝的程式是 Unfiled 類別，要把右上角類別選單選成 All 才看得到；可再用 Menu → Category 移到 Main）。

**更新舊版**：系統模式開著時 `dime.prc` 受保護，新版裝不上去。先在 dime 選單 System Mode On/Off 關掉，切到別的程式，再安裝；裝好後重新打開系統模式。

## 2. 單機測試（Palm OS 3.5.3 對應 ROM 3.5）
| # | 動作 | 預期 |
|---|---|---|
| 1 | 開啟 dime | 沒有 Fatal Exception；底部列顯示【注音】；上方是螢幕鍵盤（4x12 + 功能列） |
| 2 | 點 ㄊ ㄞ ˊ | 底部列出現候選，標號 1、2、3… |
| 3 | 點候選「台」 | 候選被選走，文字進記事本（上方空白區） |
| 3a | 打「台灣」、Enter，再點聯想詞「流」 | 變成「台灣流」，並列出下一批聯想詞 |
| 4 | 點 Space／Bksp／Enter | 一聲／選字、倒退、換行／確認 |
| 5 | 右下角按鈕 BPMF → abc → ABC | 鍵面換成小寫、大寫英文與符號，點了直接輸入 |
| 6 | 右側 ，。、？！：； | 輸入全形標點（；是特例，直接送字元） |
| 7 | 選單 Bopomofo Layout | 標準 → 倚天 26 → 許氏；螢幕鍵盤同一張鍵盤，三種排列都能打 |
| 8 | 選單 Right Mark | 底部列右端的【祐】標記在 關 / 【祐】/ [祐] 間循環 |
| 9 | 選單 Soft Keyboard On/Off | 鍵盤隱藏後記事本變高，再開一次回來 |
| 9a | 關掉螢幕鍵盤後，用外接鍵盤打字，點候選字或聯想詞 | 一樣可以點選（沒有外接鍵盤就略過） |
| 10 | 外接 GoType 鍵盤打字 | 實體鍵同樣可輸入，與螢幕鍵盤並存 |
| 11 | 選單 Copy All，貼到備忘錄 | 以 Big5 雙位元組貼上 |

### 160x160 版面要看的地方
- 螢幕鍵盤 156 px 寬，應該置中，左右各約 2 px。
- 預設 16x16 點陣字時，底部列固定保留 2 列（32 px）；鍵盤 65 px；記事本只剩約 2～3 列。
  如果覺得擠，換小字型 GLYPH（9x9 或 11）。
- 候選字超過 2 列時以翻頁處理（上下捲鍵或五向鍵）。

## 3. 系統模式（任何程式的欄位）— 實驗性
> 先前的當機（Invalid chunk ptr）已找到原因並修正，模擬器上的 TRGpro 已測過（見 [PALM-BUILD.md](PALM-BUILD.zh-TW.md)）；實機仍未測，請先 HotSync 備份。
1. dime 選單 System Mode On/Off → 看到 "System mode is on" 的提示（關閉時顯示 "System mode is off"）。
2. 開備忘錄，新增一則，點 Graffiti 區的鍵盤鈕（ABC 圖示）。
3. 預期：跳出全螢幕 dime 對話框（鍵盤 + 底部列 + Done / ABC / Cancel）。
4. 打 ㄊㄞˊ 點「台」，按 Done：欄位收到 2 個位元組（Big5 A5 78），在沒有中文系統的 ROM 上顯示成「¥x」是正常的。
5. 按 ABC：應該改開系統原本的鍵盤；按 Cancel：不寫入。
6. 對話框開著再點鍵盤鈕不應重入。
7. 軟重設（reset 孔）後，系統模式依偏好自動裝回；再選一次選單可關閉。
8. 到通訊錄、行事曆再試一次欄位。

> 備註：可能的疑點（推測，未確認）：TRG 的 CF／BigHAL 或其他殘留的輸入法也許換過 `SysKeyboardDialog`；若系統模式沒有出現對話框，
> 請回報有沒有裝其他鍵盤或輸入法 hack（例如 GBKOS / PalmIME 先前裝過的殘留）。

## 4. 回報格式
請回報：每個項目 OK / 異常、異常時的畫面描述或照片、是否有 Fatal Exception（含訊息）、可用記憶體（App 的 Info 畫面）。
