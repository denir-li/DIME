<!-- SPDX-License-Identifier: Apache-2.0 OR BSD-2-Clause-Patent -->
# DIME 的 U-Boot 前端

[English](README.md) | **正體中文**

在 U-Boot 的主控台上用注音、倉頡等表格、假名轉漢字和韓文輸入。主控台通常是序列埠，所以送出的字是 UTF-8，組字列用 ANSI 控制碼畫在終端機的最後一列，需要支援 UTF-8 的終端機。

<table><tr>
<td><img src="../../docs/images/uboot-candidates.png" alt="選字" width="400"></td>
<td><img src="../../docs/images/uboot-echo.png" alt="echo 的輸出" width="400"></td>
</tr><tr>
<td>選字</td>
<td>指令列收到 UTF-8 中文</td>
</tr></table>

在 xterm 裡執行的 U-Boot sandbox。

| 檔案 | 內容 |
|---|---|
| `cmd_dime.c` | `dime` 指令和 `dime` stdio 輸入裝置。這個裝置包住原本的輸入裝置，例如 serial |
| `termkey.c` | 把終端機送來的位元組解析成按鍵，例如 xterm 的方向鍵、功能鍵、Esc 前綴的 Alt 鍵。解析結果交給 `frontends/uefi/efikey.c` 和 `frontends/dos/doskey.c`，所以按鍵對應和 DOS、UEFI 版是同一份程式 |
| `install.sh` | 把 DIME 和這個前端複製到 U-Boot 原始碼的 `lib/dime/`，並加上 Kconfig 選項 `CMD_DIME` |

## 安裝

```
frontends/uboot/install.sh <U-Boot 原始碼目錄>
cd <U-Boot>; scripts/config --enable CMD_DIME; make olddefconfig; make
```

## 使用

```
load mmc 0:1 0x82000000 PHRASE.DTB      # 任何載入指令都可以；那塊記憶體要保留給 dime 用
dime attach 0x82000000
load mmc 0:1 0x82400000 ASSOC.DTB
dime attach 0x82400000
dime on                                 # 開始用；預設包住 serial，也可以寫 dime on usbkbd
dime off                                # 換回原本的輸入裝置
dime usrsave 0x83000000; save mmc 0:1 0x83000000 DIME.USR ${filesize}    # 存學習表
```

**按鍵**：
- 中英切換：Ctrl+Space（終端機會送出 NUL）或 F12；
- 換輸入法：F11；
- Alt+數字：終端機要設定成按 Alt 時先送 Esc。

**USB 鍵盤**（`dime on usbkbd`，要先 `usb start`）：
- 中英切換用 **F12**。U-Boot 的 USB 鍵盤驅動不送 Ctrl+Space（按下去會打出「）」）。
- F1–F12、PgUp 等需要 `CONFIG_USB_KEYBOARD_FN_KEYS`。開啟 `CMD_DIME` 時會建議啟用（`imply`）；既有的 `.config` 請確認一下。
- 驅動程式不處理 Alt，所以 Alt+數字（加詞）不能用。
- 開了之後指令只能從 USB 鍵盤打；要回序列埠請打 `dime off`。

**注音鍵盤**：`dime layout std`（大千）、`eten26`（倚天 26 鍵）或 `hsu`（許氏）；要先 `dime attach`。

**右端標記**：`dime mark on`（【祐】）、`ascii`（[祐]）、`off`；欄數不是 80 時用 `dime cols <n>` 改。

**終端機列數**：預設 24 列，可以用 `dime rows <n>` 改。

**螢幕和鍵盤**：裝了 DTRE 的 U-Boot 前端（`dtre on`）時，組字列畫在螢幕最下方獨立的一列，序列埠仍用 ANSI 控制碼。鍵盤用 `dime on i8042-kbd` 或 `dime on usbkbd`（限制見上面的「USB 鍵盤」）。`dime off` 會還原原本的 `stdin`，包括同時用好幾個裝置的情況。

## 已知限制

- **Backspace 刪不乾淨**：U-Boot 的指令列編輯以位元組為單位，在中文上按 Backspace 會刪掉 UTF-8 的一個位元組，不是一整個字。送出的指令本身沒問題。DTRE 附的 `0001-cmdline-utf8.patch` 可以解決。
- **字表放在原地**：字表直接使用載入時的那塊記憶體，不會複製一份，所以那塊記憶體不能被其他指令蓋掉。
- **畫面捲動**：沒有 DTRE 時，組字列畫在最後一列，畫面捲動時會一起捲走，下一次按鍵才會重畫。

## 驗證

**sandbox 端對端測試**：`tests/ubootest.py` 在虛擬終端機裡執行 U-Boot sandbox（用 `install.sh --test` 安裝），打入真正的終端機位元組。前端會記下每個鍵的原始位元組和之後的組字列，host 版用同一份程式重播這些位元組，逐鍵比對組字列和送給 CLI 的內容。

- 注音（大千、倚天 26、許氏）、倉頡＋簡易、韓文＋漢字、假名＋SKK 各 2 組，全部相同（U-Boot 2027.01-rc5，2026-12-25）；
- 三種排列打出的字，以及右端標記的內容和位置都正確；
- 另外確認 CLI 真的收到 UTF-8 中文：打 `echo` 加注音，輸出是「我是台灣人」。

**QEMU ARM64 端對端測試**：同一支腳本加 `--qemu-arm64`（`qemu_arm64_defconfig`＋`CMD_DIME`），序列埠的 12 組、排列與標記、`echo` 全部通過；加 `--usb` 改用 QEMU 的 USB 鍵盤，12 組全部相同（U-Boot 2027.01-rc5，2026-12-25）。

以上只在 sandbox 和 QEMU 裡跑過，還沒有在實際開發板上測試。

## 授權

本目錄的原始碼是 Apache-2.0 OR BSD-2-Clause-Patent。U-Boot 整體是 GPL-2.0，Apache-2.0 和 GPLv2 不相容，
所以連結進 U-Boot 時請選 **BSD-2-Clause-Patent**；編譯出來的 U-Boot 整體以 GPL-2.0 散布，並附上 `NOTICE`。
