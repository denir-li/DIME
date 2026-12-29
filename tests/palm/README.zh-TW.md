<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# Palm OS 在 CloudpilotEmu 上的測試

[English](README.md) | **正體中文**

Handera 330（ROM 3.5.2，240x320）。`dime.prc` + CP950 / GLYPH / PHRASE / ASSOC 的 PDB 都裝好後：

| 截圖 | 內容 |
|---|---|
| palm-h330-start.png | 啟動：底部列【注音】 |
| palm-h330-bopomofo.png | 標準注音鍵 `w96j0` + 空白 → 候選「台灣」 |
| palm-h330-mark.png | 「Right Mark」選單後，底部列右端出現【祐】；「台灣」已寫進記事本 |
| palm-h330-eten26.png | 「Bopomofo Layout」選單：標準 → 倚天26鍵 |

## 螢幕鍵盤：打字

| 截圖 | 內容 |
|---|---|
| palm-h330-softkb.png | 主畫面：4×11 注音鍵盤、Space／Bksp／Enter／CH/EN、底部【注音】 |
| palm-h330-softkb-typing.png | 用 xdotool 點 ㄊ ㄞ ˊ ㄨ ㄢ 再點 Space，候選「台灣」 |
| palm-h330-softkb-eten26-mark.png | 倚天26 排列下點同樣的鍵，結果相同；左：候選，右：Enter 送出後記事本「台灣 台灣」；底部右端有【祐】 |

## 螢幕鍵盤：聯想、圖層與系統模式

| 截圖 | 內容 |
|---|---|
| palm-h330-softkb-s2-candidate.png | 點候選「台」後，底部列接著出現聯想 |
| palm-h330-softkb-s2-layers.png | 左：abc；中：ABC；右：回到 BPMF 並點 （？！（（）已改成 ：；，見下一張） |
| palm-h330-softkb-punct-colon-semicolon.png | 右側標點改為 ，。、？！：；，點 ：；！ 的結果 |
| palm-h330-sysmode-dialog.png | 系統模式：記事本裡點鍵盤鈕，跳出全螢幕 dime 對話框 |
| palm-h330-sysmode-memo-big5.png | 對話框 Done 後，備忘錄收到 Big5 A5 78（英文 ROM 顯示成「¥x」）|

當時未驗證：160×160 的實機版面、`/K2`（許氏）實際打字、[祐]（ASCII）、示右後備、TRGpro（當時模擬器還開不起來）、真機。之後已在模擬的 TRGpro 上測過（見 [docs/PALM-BUILD.zh-TW.md](../../docs/PALM-BUILD.zh-TW.md)）；TRGpro 真機仍未測。

## 這次抓到的當機

`BmpGetDimensions(bmp, 0, 0, &rowBytes)`：OS 3.5.2 不接受 NULL 指標（Fatal Exception）。
改成自己算 1 bpp 列寬 `((w+15)/16)*2`。其他 Palm API 呼叫若要傳 NULL，先在 ROM 3.5 上測過。

## Palm OS 5 的系統模式（0.87，2026-12-26）

開發時沒有 OS 5 的 ROM，所以先用 `hvch.c` 讓 3.5 在處理虛擬字元前發出 `sysNotifyVirtualCharHandlingEvent`，
搭配 `make -C frontends/palmos EXTRA=-DDIME_TEST_NOTIFY` 建出的 dime（在 3.5 上也走通知）。

| 項目 | 結果 |
|---|---|
| Vx 3.5.3：點 abc 開對話框，打「台灣」，Done 寫進通訊錄（A5 78 C6 57） | 通過 |
| Vx 3.5.3：Cancel；ABC 改開系統鍵盤；關閉系統模式後恢復系統鍵盤 | 通過 |
| Vx 3.5.3：通知內容是小端序（`-DSWAP`） | 通過 |
| HandEra 330 3.52：軟重設後自動裝回，在 Memo Pad 叫出對話框 | 通過 |
| 正式版（換系統呼叫）在 Vx 3.5.3 | 通過 |

在廣播裡直接開對話框的話，3.5 收不到觸控筆事件，所以改成廣播結束後才開。

### 正式版在 Tungsten E2（Palm OS 5.4.7，cp-uarm）

| 項目 | 結果 |
|---|---|
| DimePad：打字、聯想、繁→簡、簡→繁、Copy All、Paste | 通過 |
| Contacts、Memos：點 abc，打「台灣」，Done 寫回欄位；再開一次接著打 | 通過 |
| Cancel；ABC 改開系統鍵盤；點 123 再按 ABC 開的是數字鍵盤 | 通過 |
| 對話框開著時按 Home | 通過 |
| 軟重設後自動裝回；關閉系統模式後恢復系統鍵盤 | 通過 |
| Edit → Keyboard | 開系統鍵盤（已知限制） |

### 正式版在 Fossil Wrist PDA（Palm OS 4.1.2）

CloudpilotEmu 沒有這個機種，測試用的是另外加上的模擬（SuperVZ、晶片選擇線 B 上的 8 MB RAM、
0x04000000 的外接 LCD 控制器、D 埠按鍵）。DimePad 打字、Memo Pad 的 Edit → Keyboard 叫出 dime、寫回欄位、
ABC、軟重設後自動裝回都通過。搖桿等按鍵和電池讀數沒有核對過。
