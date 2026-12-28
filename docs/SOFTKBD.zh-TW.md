<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 螢幕注音鍵盤（Palm OS）

[English](SOFTKBD.md) | **正體中文**

版面參考 PalmIME 的「概念」（4 列 × 11 欄注音鍵、候選一列、最下列 完成／←／A／1），沒有使用它的程式碼或圖檔。

## 鍵面來源與授權

| 部分 | 來源 | 授權 |
|---|---|---|
| 注音字形（37 個注音＋4 個聲調） | 精品點陣體 9×9（BoutiqueBitmap9x9 1.9）以 10 px、1 bit 輸出 | SIL OFL 1.1（`third_party/OFL-BoutiqueBitmap9x9.txt`），產生的 `frontends/palmos/bpmfkeys_glyph.h` 檔頭標明，維持 OFL |
| 右上角 3×5 英文字母提示 | 作者早年手工點出的點陣；`tools/bpmfkeys.py` 內的字型表與之相同（逐格比對，41 格中 34 格完全相同，其餘 7 格是 JPEG 圖裁切位置的差異） | 專案授權（Apache-2.0 OR BSD-2-Clause-Patent），`frontends/palmos/bpmfkeys_hint.h` |
| 其餘程式 | — | Apache-2.0 OR BSD-2-Clause-Patent |

- 字型檔本身**不放進**倉庫，只放轉出的 41 個小點陣（約 0.9 KB）。重新產生：
  `python3 tools/bpmfkeys.py --font BoutiqueBitmap9x9_1.9.ttf --header frontends/palmos`
- OFL 的要點：可以內嵌、修改、隨軟體散布；衍生版（這 41 個點陣）要維持 OFL 並附著作權聲明，不可單獨販售，不可用保留字型名稱。
  這份 OFL.txt 沒有列保留字型名稱。上游 README 另提到參考了 BestTen-DOT，但 OFL.txt 只寫 M+ BITMAP FONTS，
  注音字形的來源細節以上游為準；正式釋出前建議再向作者確認一次（非法律意見）。
- 二進位 `dime.prc` 內含這 41 個點陣，散布時 NOTICE 必須帶著 OFL 聲明和著作權人。

## 版面

- 每格 13×13：注音字 10×10（實際約 7×9），右上角 3×5 英文字母提示。
- 4×11 = 143 px 寬、52 px 高，160 px 寬的螢幕剩 17 px，右邊那一欄放標點。
- 點螢幕時直接送出注音符號（`BPMFKEY`），不經過鍵位對應，所以標準／倚天26／許氏三種版面共用同一張鍵盤。
- 預覽：`python3 tools/bpmfkeys.py --font <ttf> --preview out.png`。

## 狀態：主畫面

- DimePad 的主畫面有 4×11 注音鍵盤加一列 Space／Bksp／Enter／CH/EN；選單「Soft Keyboard On/Off」（預設顯示，記在偏好設定裡）。
- 點鍵時暫時把注音排列切成大千再送出對應的 ASCII 鍵，所以標準、倚天26、許氏共用同一張鍵盤。英文模式下點注音鍵不送字。
- 鍵盤固定在底部列上方（預留兩列底部列），組字列增減時不會跳動；有鍵盤時組字列最多兩列。

## 狀態：標點、英文版面與點選候選字
- 12 欄 x 4 列 + 功能列；新增 ，。、？！：；六鍵（原（）改為：；）（鍵面同樣取自 BoutiqueBitmap9x9，OFL-1.1，索引 41..47），以 Shift+符號送出，「；」直接送全形字元。
- 三層版面：BPMF → abc → ABC（右下角按鈕循環），英文層直接把 ASCII 送進輸入區。
- 點候選字：`BarPick` 找到點擊位置往回最近的標號格，等同按該選字鍵。螢幕鍵盤關掉時也可以點。
- 已在 Handera 330（ROM 3.5.2）模擬器驗證：點選候選字、abc/ABC 版面、標點。未驗證：TRGpro 實機、160x160 版面、/K2。

## 狀態：系統模式
- 系統模式的組字對話框改為全螢幕（160x160，`KbdForm` AT 0 0 160 160，內容寬 160），螢幕鍵盤、候選字點選、BPMF/abc/ABC 三層都在對話框內可用；Done / ABC / Cancel 鈕移到最下方。
- Handera 330（ROM 3.5.2）模擬器驗證：開系統模式 → 記事本新增備忘 → 點 Graffiti 區鍵盤鈕 → 出現對話框 → 螢幕鍵盤輸入 ㄊㄞˊ、點候選「台」→ Done。
- 備忘錄收到的是 Big5 雙位元組 A5 78；英文系統字型的 ROM 沒有 CJK 字形，所以顯示成「¥x」，這是預期（要靠 GBKOS 類的外掛中文系統才看得到字）。
- 當時未驗證：TRGpro 實機、ABC 鈕回到原本鍵盤、Cancel、其他程式（通訊錄等）。後來的結果見 [PALM-BUILD.md](PALM-BUILD.zh-TW.md)。
