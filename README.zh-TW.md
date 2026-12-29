<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME（Denir Input Method Editor）

[English](README.md) | **正體中文**

跨平台的中日韓輸入法：一份可攜的 C 核心，加上各平台的前端。和顯示層 [DTRE](https://github.com/denir-li/dtre)
合稱 Denir CJK System（祐外掛中日韓系統）。

> **開發中（0.95）**：**只有 AlphaSmart NEO 在實機上用過**，其他平台目前只在模擬器和主機上測過。

## 為什麼做

目標是接觸過、但偏小眾的作業系統與開機環境（DOS、UEFI、U-Boot、GRUB、Haiku、EPOC、Palm OS 等）。
這些地方較少人關注，過往也沒有功能完整的開源輸入法，DIME 想把這一塊補起來。

## 功能

- **輸入法**
  - 注音：詞庫、聯想詞、學習、自訂加詞；大千、倚天 26 鍵、許氏排列
  - 倉頡與簡易、五筆、拼音
  - 日文假名，可轉換漢字（SKK 或 Mozc 辭書）
  - 韓文，可轉換漢字
  - 越南漢喃
- **轉碼**：`dimeconv` 在 UTF-8、UTF-16、Big5、GBK、Shift_JIS、EUC-KR 等編碼之間轉換，也能做簡體、繁體和日文新字體的
  轉換，「一簡對多繁」依詞頻判斷。見 [docs/CONV.md](docs/CONV.zh-TW.md)。
- **可攜的核心**：不呼叫平台 API、不用 `malloc`、沒有可寫的全域變數；可用 16 位元編譯器建置，大小端序的 CPU 都能跑。
- **可重現的字表**：詞庫不放在 repo 裡，由固定版本的公開來源產生。

## 畫面

<table>
<tr><td align="center"><img src="docs/images/haiku-bopomofo.png" alt="Haiku" width="400"><br>Haiku</td><td align="center"><img src="docs/images/dos-edit.png" alt="DOS（FreeDOS EDIT）" width="400"><br>DOS（FreeDOS EDIT）</td></tr>
<tr><td align="center"><img src="docs/images/uefi-candidates.png" alt="UEFI Shell" width="400"><br>UEFI Shell</td><td align="center"><img src="docs/images/epoc-candidates.png" alt="EPOC（Psion Series 5mx）" width="400"><br>EPOC（Psion Series 5mx）</td></tr>
<tr><td align="center"><img src="docs/images/palmos-dialog.png" alt="Palm OS" width="240"><br>Palm OS</td><td align="center"><img src="docs/images/palmos-address.png" alt="Palm OS，送進通訊錄的字" width="240"><br>Palm OS，送進通訊錄的字</td></tr>
<tr><td align="center"><img src="docs/images/palmos-dana-main.png" alt="AlphaSmart Dana（Palm OS 4.1）的 dime 主畫面" width="400"><br>AlphaSmart Dana（Palm OS 4.1）的 dime 主畫面</td><td align="center"><img src="docs/images/palmos-dana-memo.png" alt="AlphaSmart Dana，在記事本裡輸入" width="400"><br>AlphaSmart Dana，在記事本裡輸入</td></tr>
<tr><td align="center"><img src="docs/images/neo-candidates.png" alt="AlphaSmart NEO 選字（MAME 模擬器）" width="400"><br>AlphaSmart NEO 選字（MAME 模擬器）</td><td align="center"><img src="docs/images/neo-associations.png" alt="AlphaSmart NEO 聯想詞（MAME 模擬器）" width="400"><br>AlphaSmart NEO 聯想詞（MAME 模擬器）</td></tr>
</table>

都是在模擬器上擷取的。DOS、UEFI、EPOC、Palm OS 上，其他程式裡的中文由 DTRE 顯示。各前端的 README 有更多畫面。

## 平台狀態

| 平台 | 前端 | 測試環境 | 主要限制 |
|---|---|---|---|
| DOS（DOSIME） | [`frontends/dos`](frontends/dos/README.zh-TW.md) | 模擬器、QEMU 的 FreeDOS | 需要顯示層 DTRE；中文版 Windows 9x 的 DOS 視窗不用 |
| UEFI（UEFIME） | [`frontends/uefi`](frontends/uefi/README.zh-TW.md) | QEMU＋OVMF | Shell 指令列上中文會重疊；只送得出 BMP 的字 |
| U-Boot | [`frontends/uboot`](frontends/uboot/README.zh-TW.md) | sandbox、QEMU ARM64 | 需要 UTF-8 終端機；USB 鍵盤用 F12 切換 |
| GRUB 2 | [`frontends/grub`](frontends/grub/README.zh-TW.md) | QEMU（2.14 的 BIOS 與 UEFI、2.12） | 指令列與選單編輯器要套修補才能收中文 |
| libpayload（coreboot） | [`frontends/libpayload`](frontends/libpayload/README.zh-TW.md) | QEMU（32 位元 x86） | 漢字需要 framebuffer |
| Haiku | [`frontends/haiku`](frontends/haiku/README.zh-TW.md) | QEMU（R1/beta5、R1/beta6） | 內建字型缺部分喃字 |
| EPOC ER3、ER4、ER5 | [`frontends/epoc`](frontends/epoc/README.zh-TW.md) | MAME（Series 5mx、Revo、OsariS、Series 5） | FEP 只支援 ER5，其他用彈出視窗 |
| Palm OS 3.5～5.x | [`frontends/palmos`](frontends/palmos/README.zh-TW.md) | CloudpilotEmu、PHEM64 | 3.5 以下不支援；OS 5 的系統模式只在點鍵盤鈕時有作用 |
| AlphaSmart NEO | [`frontends/neo`](frontends/neo/README.zh-TW.md) | 實機（System 3.2）、MAME（原廠韌體 3.15） | 只在自己的編輯器裡輸入；詞庫較小 |

設定方式因平台而異，見各前端的 README。`docs/` 和 `tests/` 的文件也有中英兩種版本。

## 快速開始

需要 git、python3、make 和 C 編譯器。

```
make sources        # 下載固定版本的字表來源
make tables         # 編譯字表到 build/tables/
make test           # 在主機上跑測試
```

各平台的建置方式和額外工具見該目錄的 README。

## 在自己的程式裡使用核心

公開 API 是 [`core/include/dime.h`](core/include/dime.h)，有中英文說明。你提供記憶體和一個讀字表的回呼，核心傳回
UTF-32 文字：

```c
ctx = dime_init(mem, dime_ctx_size(), &env);
dime_attach(ctx, TABLE_ID);                        /* 你自訂的編號，例如代表 PHRASE.DTB */
r = dime_feed(ctx, DIME_EV_SYMBOL, 0x3105);        /* 使用者打了ㄅ */
if (r & DIME_R_COMMIT) n = dime_take_commit(ctx, buf, max);
if (!(r & DIME_R_CONSUMED)) { /* 把按鍵交給應用程式 */ }
```

## 目錄

| 目錄 | 內容 |
|---|---|
| `core/` | 輸入法引擎與轉碼核心 |
| `frontends/` | 各平台前端，另有測試用的 `host` 和轉碼工具 `conv` |
| `tools/` | 字表編譯器、來源下載、字型轉換工具 |
| `data/` | 少量可隨 repo 散布的原始資料 |
| `tests/`、`docs/` | 測試與文件 |

文件：[設計](docs/DESIGN.zh-TW.md)、[字表格式](docs/TABLES.zh-TW.md)、[注音排列](docs/BOPOMOFO-LAYOUTS.zh-TW.md)、[轉碼](docs/CONV.zh-TW.md)、
[造字區](docs/USER-CHARS.zh-TW.md)、[版本說明](CHANGELOG.md)。

## 相關專案

- **[DTRE](https://github.com/denir-li/dtre)**（Denir Text Rendering Engine）是顯示層，為另一個專案：
  - DOS 必須搭配它，中文版 Windows 9x 的 DOS 視窗除外。
  - UEFI、U-Boot、libpayload 有載入它時，用它畫字和組字列。
  - AlphaSmart NEO 必須安裝它的字型 applet。
  - GRUB、Haiku 可以用它的字型；EPOC（DTREON）和 Palm OS 4.x 以前靠它在其他程式裡顯示中文。
- 0.53 版以前叫 `dime-core`。
- 正式釋出位置：https://github.com/denir-li/dime

## 授權與 AI 揭露

Copyright (c) 2026 Denir Li

以 Apache-2.0 OR BSD-2-Clause-Patent 雙重授權，見 `LICENSE`；第三方素材見 `NOTICE`。
散布編譯好的程式時，請附上 `NOTICE` 和它提到的授權文字。參與方式見 [CONTRIBUTING.md](CONTRIBUTING.md)（DCO）。

### AI 輔助開發聲明

本專案的部分程式碼與文件由 AI 工具產生或協助完成（Vibe Coding），再由作者審閱、整合與修改。
