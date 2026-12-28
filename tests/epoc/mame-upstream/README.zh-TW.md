<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# 給 MAME 上游的修補（2026-12-24）

[English](README.md) | **正體中文**

這是為了送上游重寫的版本，和上一層測試用的 `mame-*.patch` 是兩套，不要混著套。CF 和序列埠以 MAME master `01736f8a`（2026-12-23）為準，觸控螢幕以 `535f79ab`（同日稍晚，上游改寫過歷史）為準。

## 送出前一定要知道

MAME 的規定（`docs/source/contributing/index.rst`，Use of AI）：

- PR 一開始的說明就要寫明用了 AI，並附型號和版本。這些 commit 由 Claude Opus 5.6（`claude-opus-5-6`）撰寫。前身的測試修補是更早的對話寫的，那時若用過別的型號也要一併列出。
- PR 說明要用英文，而且**不能由 AI 產生**；自己用中文寫再機器翻譯可以。回覆審查意見也一樣。所以這裡只列事實，不提供現成的說明文字。
- 送的人要能理解並說明這些改動。請先讀過每個修補。
- `3-touchscreen` 和前兩組無關，可以同時送。第 2 組要等第 1 組。

## 三個 PR

| 目錄 | 內容 | 相依 |
|---|---|---|
| `1-compactflash` | 0001 PC Card 介面加 I/O 空間和 IREQ；0002 CL-PS6700（OsariS）；0003 ETNA（Series 5、5mx、MC218） | 無 |
| `2-serial` | 0004 null_modem 控制線可切換；0005 UART 裝置與 CL-PS7110/7111；0006 Windermere | 接在第 1 組之後 |
| `3-touchscreen` | 0001 SDL3 版的觸控螢幕（光線槍輸入） | 無，直接接在 master 上 |

**已撤回**：原本的 `3-touch/0007`（Series 5 觸控 Y 範圍改成 245～4087）是錯的，請不要送。觸控區高 280 像素，不是面板圖的 305；原來的 250～3770 就是對的。用錯的範圍點畫面下方會沒有反應。

套用：`git am 1-compactflash/*.patch`。送出前用自己的名字和信箱：`git config user.name/user.email`，再 `git am --reset-author` 或 `git rebase --exec 'git commit --amend --no-edit --reset-author'`。修補裡的信箱 `denir-li@users.noreply.github.com` 是暫填的。新檔 `clps711x_uart.cpp/.h` 的 copyright-holders 寫 Denir Li，請確認。

## 技術事實（寫說明時的材料）

**CompactFlash**
- 之前 CF 插槽有接，但 EPOC 讀不到卡：CL-PS6700 沒有 I/O 視窗和中斷；ETNA 沒有接卡片空間，時序暫存器（0Dh）也讀不回來，EPOC 就不使用插槽。
- ETNA 沒有公開文件；實作以 EPOC R3、R5 實際讀寫 CF 卡驗證。
- CL-PS7110 對 PC 卡空間做 32 位元存取時只產生一個 16 位元週期，A1 來自 A25；這是由 EPOC R3 的存取方式推得，加上實測，沒有查到文件佐證。
- `ataflash` 只實作連續 I/O 組態（index 1）；1F0h／170h 組態沒有做。
- **限制**：MAME 在 CHD 沒有 CIS 時產生的預設 CIS 沒有 CFTABLE_ENTRY，EPOC 不接受。測試用的 CHD 帶有完整的 CIS（`mkcf.sh`、`cf-cis.bin`）。
- 影響範圍：`device_pccard_interface` 新增兩個有預設實作的虛擬函式和一個回呼，其他 PC 卡裝置行為不變。

**序列埠**
- 兩種 SoC 的 UART 相同，只是暫存器排列不同，所以做成共用裝置。
- 依據 CL-PS7110 Data Book 和 EP73xx User Manual：鮑率 = 時脈 / 16 / (除數 + 1)；接收中斷在 FIFO 半滿，或非空且超過三個字元時間沒有新資料時發出；UARTDR bit 8/9/10 是 framing、parity、overrun。
- Windermere 的 UART 時脈 7.3728 MHz 由 EPOC 寫入的除數推得（115200 寫 3、57600 寫 7）。
- Series 5 的 DSR 極性和 CTS、DCD 相反，以實際連線驗證；OsariS 沿用同樣接法。
- Revo、618C 開機時 DSR 若已接上，會進內建自我測試（BIST），而沒有 DSR 又無法連線。`null_modem` 原本固定拉著控制線（原始碼標有 TODO），所以加了 DCD/DSR/CTS 選項，預設不變；這兩台要先設 Not Asserted 開機，再切成 Asserted。
- 沒做：紅外線（SIREN）。OsariS 的 RTS、DTR 輸出腳位未知，沒有接。

**測試**（單獨編譯 Psion 驅動；完整的 MAME 沒有編過，要靠上游 CI 或自己編）

| 機器 | CF 讀寫 | 序列傳檔 |
|---|---|---|
| OsariS 209 | 內容相同、fsck 正常 | 115200，內容相同 |
| Series 5 145 | 內容相同、fsck 正常 | 115200，內容相同 |
| Series 5mx 255 | 內容相同、fsck 正常 | 57600，內容相同 |
| MC218 259 | 只測帶卡開機 | 未測 |
| Revo 390 | 沒有插槽 | 57600，內容相同 |
| 618C | 沒有插槽 | 只測開機 |

- 每個 commit 都單獨編譯通過；`-validate` 沒有錯誤；`DEBUG=1` 版在 OsariS、Series 5、5mx、MC218、618C 開機、存檔狀態存取正常，OsariS 另測了 467 KB 檔案經序列埠寫入 CF 再讀回。
- 序列測試用 plptools 的 ncpd，經 `../plpbridge` 接 `-rs232 null_modem -bitb socket.127.0.0.1:PORT`；plpbridge 處理的是 ncpd 和 EPOC 連線層的問題，和 MAME 無關。
- `srcclean` 跑過，所有改到的檔案都不需要修正。

**觸控螢幕（`3-touchscreen`）**
- 原本光線槍的位置以整個視窗換算。視窗有黑邊或面板圖案時就會偏：OsariS、2160x1080 視窗，點 WORD 按鈕會開出 Sheet。修補用 `render_target::map_point_container` 換算到模擬的螢幕；點在螢幕外時以畫面中第一個螢幕為準，並夾在邊緣。
- 影響範圍：所有用 SDL3 版的平台，不只 Android。視窗沒有黑邊或圖案時結果不變。有黑邊時位置會和以前不同，已經自己校正過光線槍的人會受影響。
- Android 專屬：`lightgun_device` 預設改成 `lightgun`；不開相對滑鼠模式，因為 SDL 在那個模式會丟掉絕對座標的移動事件（SDL 3.4.12 `SDL_PrivateSendMouseMotion`）。代價是 Android 上接實體滑鼠玩相對移動的遊戲時，指標會停在畫面邊緣。
- Linux 全螢幕或帶 `-lightgun` 時仍會開相對模式，和以前一樣，沒有改。
- **測試**：直接接在 `535f79ab` 上，Linux 和 Android（arm64）都單獨編譯通過，`-validate` 沒有錯誤。Linux：OsariS 的 WORD、MAIN MENU，Series 5 的 Word、Data，修補前後對照。Android：Gemini PDA 上的 OsariS（當時的版本另含其他修補）。
- **沒測**：Windows、macOS、多螢幕的機器、真的光線槍。
